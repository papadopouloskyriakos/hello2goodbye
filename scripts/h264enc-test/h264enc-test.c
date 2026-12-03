// SPDX-License-Identifier: Apache-2.0
/*
 * h264enc-test: encode raw NV12 frames to an H.264 Annex-B file with the RK3288's Hantro H1, through
 * the stateless encoder interface of the rk3288-mainline-media kernel patches (RFC uAPI:
 * V4L2_CID_STATELESS_H264_ENCODE_PARAMS / _ENCODE_RC, coded format V4L2_PIX_FMT_H264_SLICE, media
 * request API). The kernel encodes one slice per frame and writes no parameter sets; this program
 * writes SPS and PPS before every IDR frame and does the per-frame bookkeeping. Constant QP, no
 * rate control: it is a test of the hardware path, not an encoder for use.
 *
 * Parameter sets follow what the H1 writes into its slice headers: 16-bit frame_num
 * (log2_max_frame_num_minus4 = 12), picture order count type 2, one reference frame, I and P
 * slices only, deblocking control present.
 *
 * Usage: h264enc-test -w W -h H [-n frames] [-q qp] [-g idr-interval] [-c] [-i in.nv12] -o out.h264
 *   -c: CABAC (Main profile); default CAVLC (Constrained Baseline).
 *   -i: NV12 frames of W x H (luma rows, then interleaved chroma rows), repeated if shorter than -n;
 *       without -i a moving test pattern is generated.
 *   -d /dev/videoN, -m /dev/mediaN: devices (default: found by format and topology).
 * Run as root on the HELLO. Prints per-frame sizes and the hardware time per frame.
 */
#include <errno.h>
#include <fcntl.h>
#include <getopt.h>
#include <linux/media.h>
#include <linux/videodev2.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <time.h>
#include <unistd.h>

#define NBUF 2

static void die(const char *what)
{
	fprintf(stderr, "h264enc-test: %s: %s\n", what, strerror(errno));
	exit(1);
}

static double now_ms(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec * 1e3 + ts.tv_nsec / 1e6;
}

/* ---- bit writer for parameter sets (RBSP, then emulation prevention) ---- */

struct bits {
	uint8_t buf[256];
	int nbits;
};

static void put_bits(struct bits *b, uint32_t val, int n)
{
	while (n--) {
		if (val >> n & 1)
			b->buf[b->nbits >> 3] |= 0x80 >> (b->nbits & 7);
		b->nbits++;
	}
}

static void put_ue(struct bits *b, uint32_t v)
{
	uint32_t x = v + 1;
	int len = 0;

	while (x >> (len + 1))
		len++;
	put_bits(b, 0, len);
	put_bits(b, x, len + 1);
}

static void put_se(struct bits *b, int32_t v)
{
	put_ue(b, v > 0 ? 2 * v - 1 : -2 * v);
}

static void put_trailing(struct bits *b)
{
	put_bits(b, 1, 1);
	while (b->nbits & 7)
		put_bits(b, 0, 1);
}

/* start code, NAL header byte, payload with emulation prevention bytes */
static size_t write_nal(uint8_t *out, uint8_t header, const struct bits *b)
{
	size_t n = 0;
	int zeros = 0, i;

	out[n++] = 0; out[n++] = 0; out[n++] = 0; out[n++] = 1;
	out[n++] = header;
	for (i = 0; i < b->nbits / 8; i++) {
		if (zeros >= 2 && b->buf[i] <= 3) {
			out[n++] = 3;
			zeros = 0;
		}
		out[n++] = b->buf[i];
		zeros = b->buf[i] ? 0 : zeros + 1;
	}
	return n;
}

struct config {
	int width, height, frames, qp, gop, cabac, fps;
	int chroma_qp_offset;
};

static size_t write_sps_pps(uint8_t *out, const struct config *c)
{
	struct bits s = { 0 }, p = { 0 };
	int mbw = (c->width + 15) / 16, mbh = (c->height + 15) / 16;
	size_t n;

	/* SPS (7.3.2.1.1) */
	put_bits(&s, c->cabac ? 77 : 66, 8);	/* profile_idc: Main or Baseline */
	put_bits(&s, c->cabac ? 0 : 1, 1);	/* constraint_set0: Baseline conformance */
	put_bits(&s, 1, 1);			/* constraint_set1: Main conformance */
	put_bits(&s, 0, 6);			/* constraint_set2-5, reserved */
	put_bits(&s, 40, 8);			/* level_idc 4.0 (1080p30) */
	put_ue(&s, 0);				/* seq_parameter_set_id */
	put_ue(&s, 12);				/* log2_max_frame_num_minus4: 16-bit frame_num */
	put_ue(&s, 2);				/* pic_order_cnt_type 2: output order = decode order */
	put_ue(&s, 1);				/* max_num_ref_frames */
	put_bits(&s, 0, 1);			/* gaps_in_frame_num_value_allowed_flag */
	put_ue(&s, mbw - 1);
	put_ue(&s, mbh - 1);
	put_bits(&s, 1, 1);			/* frame_mbs_only_flag */
	put_bits(&s, 1, 1);			/* direct_8x8_inference_flag */
	if (mbw * 16 != c->width || mbh * 16 != c->height) {
		put_bits(&s, 1, 1);		/* frame_cropping_flag; units of 2 pixels in 4:2:0 */
		put_ue(&s, 0);
		put_ue(&s, (mbw * 16 - c->width) / 2);
		put_ue(&s, 0);
		put_ue(&s, (mbh * 16 - c->height) / 2);
	} else {
		put_bits(&s, 0, 1);
	}
	put_bits(&s, 1, 1);			/* vui_parameters_present_flag (E.1.1) */
	put_bits(&s, 0, 1);			/* aspect_ratio_info_present_flag */
	put_bits(&s, 0, 1);			/* overscan_info_present_flag */
	put_bits(&s, 0, 1);			/* video_signal_type_present_flag */
	put_bits(&s, 0, 1);			/* chroma_loc_info_present_flag */
	put_bits(&s, 1, 1);			/* timing_info_present_flag */
	put_bits(&s, 1, 32);			/* num_units_in_tick */
	put_bits(&s, 2 * c->fps, 32);		/* time_scale: two ticks per frame */
	put_bits(&s, 1, 1);			/* fixed_frame_rate_flag */
	put_bits(&s, 0, 1);			/* nal_hrd_parameters_present_flag */
	put_bits(&s, 0, 1);			/* vcl_hrd_parameters_present_flag */
	put_bits(&s, 0, 1);			/* pic_struct_present_flag */
	put_bits(&s, 1, 1);			/* bitstream_restriction_flag */
	put_bits(&s, 1, 1);			/* motion_vectors_over_pic_boundaries_flag */
	put_ue(&s, 2);				/* max_bytes_per_pic_denom */
	put_ue(&s, 1);				/* max_bits_per_mb_denom */
	put_ue(&s, 16);				/* log2_max_mv_length_horizontal */
	put_ue(&s, 16);				/* log2_max_mv_length_vertical */
	put_ue(&s, 0);				/* max_num_reorder_frames */
	put_ue(&s, 1);				/* max_dec_frame_buffering */
	put_trailing(&s);

	/* PPS (7.3.2.2) */
	put_ue(&p, 0);				/* pic_parameter_set_id */
	put_ue(&p, 0);				/* seq_parameter_set_id */
	put_bits(&p, c->cabac, 1);		/* entropy_coding_mode_flag */
	put_bits(&p, 0, 1);			/* bottom_field_pic_order_in_frame_present_flag */
	put_ue(&p, 0);				/* num_slice_groups_minus1 */
	put_ue(&p, 0);				/* num_ref_idx_l0_default_active_minus1 */
	put_ue(&p, 0);				/* num_ref_idx_l1_default_active_minus1 */
	put_bits(&p, 0, 1);			/* weighted_pred_flag */
	put_bits(&p, 0, 2);			/* weighted_bipred_idc */
	put_se(&p, c->qp - 26);			/* pic_init_qp_minus26 */
	put_se(&p, 0);				/* pic_init_qs_minus26 */
	put_se(&p, c->chroma_qp_offset);	/* chroma_qp_index_offset */
	put_bits(&p, 1, 1);			/* deblocking_filter_control_present_flag */
	put_bits(&p, 0, 1);			/* constrained_intra_pred_flag */
	put_bits(&p, 0, 1);			/* redundant_pic_cnt_present_flag */
	put_trailing(&p);

	n = write_nal(out, 0x67, &s);		/* nal_ref_idc 3, type 7 */
	n += write_nal(out + n, 0x68, &p);	/* nal_ref_idc 3, type 8 */
	return n;
}

/* ---- devices ---- */

static int find_encoder(char *path, size_t len)
{
	char p[32];
	int i, fd;

	for (i = 0; i < 64; i++) {
		struct v4l2_fmtdesc f = { .type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE };

		snprintf(p, sizeof(p), "/dev/video%d", i);
		fd = open(p, O_RDWR);
		if (fd < 0)
			continue;
		for (f.index = 0; ioctl(fd, VIDIOC_ENUM_FMT, &f) == 0; f.index++) {
			if (f.pixelformat == V4L2_PIX_FMT_H264_SLICE) {
				struct v4l2_fmtdesc o = { .type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE };
				int raw = 0;

				for (o.index = 0; ioctl(fd, VIDIOC_ENUM_FMT, &o) == 0; o.index++)
					raw |= o.pixelformat == V4L2_PIX_FMT_NV12;
				if (raw) {	/* encoder: raw in, H.264 out (a decoder is the reverse) */
					snprintf(path, len, "%s", p);
					return fd;
				}
			}
		}
		close(fd);
	}
	return -1;
}

static int find_media(const char *video, char *path, size_t len)
{
	struct stat st;
	char p[32];
	int i, j, fd;

	if (stat(video, &st))
		return -1;
	for (i = 0; i < 16; i++) {
		struct media_v2_topology t = { 0 };
		struct media_v2_interface *ifs;

		snprintf(p, sizeof(p), "/dev/media%d", i);
		fd = open(p, O_RDWR);
		if (fd < 0)
			continue;
		if (ioctl(fd, MEDIA_IOC_G_TOPOLOGY, &t) == 0 && t.num_interfaces) {
			ifs = calloc(t.num_interfaces, sizeof(*ifs));
			t.ptr_interfaces = (uintptr_t)ifs;
			t.ptr_entities = t.ptr_pads = t.ptr_links = 0;
			if (ioctl(fd, MEDIA_IOC_G_TOPOLOGY, &t) == 0)
				for (j = 0; j < (int)t.num_interfaces; j++)
					if (ifs[j].devnode.major == major(st.st_rdev) &&
					    ifs[j].devnode.minor == minor(st.st_rdev)) {
						free(ifs);
						snprintf(path, len, "%s", p);
						return fd;
					}
			free(ifs);
		}
		close(fd);
	}
	return -1;
}

/* ---- test pattern ---- */

static void pattern(uint8_t *y, uint8_t *uv, int stride, int w, int h, int frame)
{
	int i, j, bx = (frame * 7) % (w - 128), by = (frame * 3) % (h - 128);

	for (j = 0; j < h; j++)
		for (i = 0; i < w; i++) {
			int v = ((i + frame * 4) & 255) / 2 + ((j * 255) / h) / 2;

			if (i >= bx && i < bx + 128 && j >= by && j < by + 128)
				v = ((i / 8 + j / 8) & 1) ? 235 : 16;
			y[j * stride + i] = v;
		}
	for (j = 0; j < h / 2; j++)
		for (i = 0; i < w / 2; i++) {
			uv[j * stride + 2 * i] = 128 + ((i * 2 + frame) % 64) - 32;
			uv[j * stride + 2 * i + 1] = 128 + ((j * 2) % 64) - 32;
		}
}

int main(int argc, char **argv)
{
	struct config c = { .width = 1280, .height = 720, .frames = 300, .qp = 28, .gop = 60,
			    .fps = 30, .chroma_qp_offset = 0 };
	const char *in_path = NULL, *out_path = NULL;
	char vpath[32] = "", mpath[32] = "";
	int vfd = -1, mfd = -1, opt, i, in_fd = -1;
	void *omap[NBUF], *cmap[NBUF];
	size_t olen[NBUF], clen[NBUF];
	struct v4l2_format of = { 0 }, cf = { 0 };
	struct v4l2_requestbuffers rb;
	struct v4l2_ctrl_h264_encode_params prm = { 0 };
	struct v4l2_ctrl_h264_encode_rc rc = { 0 };
	uint8_t *frame_in = NULL, hdr[512];
	FILE *out;
	double t0, hw_total = 0, hw_max = 0;
	long long bytes_total = 0;
	int idr_id = 0, frame_num = 0, keyframes = 0, chroma_off;

	while ((opt = getopt(argc, argv, "w:h:n:q:g:ci:o:d:m:f:Q:")) != -1) {
		switch (opt) {
		case 'w': c.width = atoi(optarg); break;
		case 'h': c.height = atoi(optarg); break;
		case 'n': c.frames = atoi(optarg); break;
		case 'q': c.qp = atoi(optarg); break;
		case 'g': c.gop = atoi(optarg); break;
		case 'c': c.cabac = 1; break;
		case 'f': c.fps = atoi(optarg); break;
		case 'Q': c.chroma_qp_offset = atoi(optarg); break;
		case 'i': in_path = optarg; break;
		case 'o': out_path = optarg; break;
		case 'd': snprintf(vpath, sizeof(vpath), "%s", optarg); break;
		case 'm': snprintf(mpath, sizeof(mpath), "%s", optarg); break;
		default:
			fprintf(stderr, "usage: h264enc-test -w W -h H [-n frames] [-q qp] [-g idr-interval] [-c] "
				"[-f fps] [-Q chroma-qp-offset] [-i in.nv12] -o out.h264 [-d video] [-m media]\n");
			return 2;
		}
	}
	if (!out_path || c.width % 2 || c.height % 2 || c.width < 128 || c.height < 128) {
		fprintf(stderr, "h264enc-test: need -o, and an even size of at least 128x128\n");
		return 2;
	}

	vfd = vpath[0] ? open(vpath, O_RDWR) : find_encoder(vpath, sizeof(vpath));
	if (vfd < 0)
		die("no H.264 encoder video device");
	mfd = mpath[0] ? open(mpath, O_RDWR) : find_media(vpath, mpath, sizeof(mpath));
	if (mfd < 0)
		die("no media device for the encoder");
	printf("encoder %s, media %s, %dx%d, %d frames, qp %d, IDR every %d, %s\n", vpath, mpath,
	       c.width, c.height, c.frames, c.qp, c.gop, c.cabac ? "CABAC (Main)" : "CAVLC (Baseline)");

	/* coded format first: the raw formats offered depend on it */
	cf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
	cf.fmt.pix_mp.pixelformat = V4L2_PIX_FMT_H264_SLICE;
	cf.fmt.pix_mp.width = c.width;
	cf.fmt.pix_mp.height = c.height;
	cf.fmt.pix_mp.num_planes = 1;
	if (ioctl(vfd, VIDIOC_S_FMT, &cf))
		die("S_FMT coded");
	of.type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
	of.fmt.pix_mp.pixelformat = V4L2_PIX_FMT_NV12;
	of.fmt.pix_mp.width = c.width;
	of.fmt.pix_mp.height = c.height;
	of.fmt.pix_mp.num_planes = 1;
	if (ioctl(vfd, VIDIOC_S_FMT, &of))
		die("S_FMT raw");
	if (of.fmt.pix_mp.pixelformat != V4L2_PIX_FMT_NV12 || of.fmt.pix_mp.num_planes != 1) {
		fprintf(stderr, "h264enc-test: driver did not take single-plane NV12\n");
		return 1;
	}
	chroma_off = of.fmt.pix_mp.plane_fmt[0].bytesperline * of.fmt.pix_mp.height;
	printf("raw: %ux%u stride %u size %u; coded: %ux%u buffer %u\n", of.fmt.pix_mp.width,
	       of.fmt.pix_mp.height, of.fmt.pix_mp.plane_fmt[0].bytesperline,
	       of.fmt.pix_mp.plane_fmt[0].sizeimage, cf.fmt.pix_mp.width, cf.fmt.pix_mp.height,
	       cf.fmt.pix_mp.plane_fmt[0].sizeimage);

	for (int q = 0; q < 2; q++) {
		int type = q ? V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE : V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;

		memset(&rb, 0, sizeof(rb));
		rb.count = NBUF;
		rb.type = type;
		rb.memory = V4L2_MEMORY_MMAP;
		if (ioctl(vfd, VIDIOC_REQBUFS, &rb) || rb.count < NBUF)
			die("REQBUFS");
		for (i = 0; i < NBUF; i++) {
			struct v4l2_plane pl[1] = { 0 };
			struct v4l2_buffer b = { .type = type, .memory = V4L2_MEMORY_MMAP, .index = i,
						 .m.planes = pl, .length = 1 };

			if (ioctl(vfd, VIDIOC_QUERYBUF, &b))
				die("QUERYBUF");
			void *m = mmap(NULL, pl[0].length, PROT_READ | PROT_WRITE, MAP_SHARED, vfd,
				       pl[0].m.mem_offset);
			if (m == MAP_FAILED)
				die("mmap");
			if (q) { cmap[i] = m; clen[i] = pl[0].length; }
			else { omap[i] = m; olen[i] = pl[0].length; }
		}
		if (ioctl(vfd, VIDIOC_STREAMON, &type))
			die("STREAMON");
	}
	if (olen[0] < chroma_off + (size_t)of.fmt.pix_mp.plane_fmt[0].bytesperline * c.height / 2) {
		fprintf(stderr, "h264enc-test: raw buffer of %zu bytes is too small\n", olen[0]);
		return 1;
	}
	printf("buffers: raw %zu bytes, coded %zu bytes\n", olen[0], clen[0]);

	if (in_path) {
		in_fd = open(in_path, O_RDONLY);
		if (in_fd < 0)
			die(in_path);
		frame_in = malloc((size_t)c.width * c.height * 3 / 2);
	}
	out = fopen(out_path, "wb");
	if (!out)
		die(out_path);

	t0 = now_ms();
	for (int f = 0; f < c.frames; f++) {
		int bi = f % NBUF, idr = f % c.gop == 0, req;
		uint32_t stride = of.fmt.pix_mp.plane_fmt[0].bytesperline;
		uint8_t *y = omap[bi], *uv = y + chroma_off;
		struct v4l2_ext_control ctl[2] = { 0 };
		struct v4l2_ext_controls ctls = { 0 };
		struct v4l2_plane opl[1] = { 0 }, cpl[1] = { 0 };
		struct v4l2_buffer ob = { 0 }, cb = { 0 };
		struct pollfd pfd = { .fd = vfd, .events = POLLIN };
		double ts;

		if (in_fd >= 0) {
			size_t fs = (size_t)c.width * c.height * 3 / 2;

			if (read(in_fd, frame_in, fs) != (ssize_t)fs) {
				lseek(in_fd, 0, SEEK_SET);
				if (read(in_fd, frame_in, fs) != (ssize_t)fs)
					die("short input");
			}
			for (int j = 0; j < c.height; j++)
				memcpy(y + j * stride, frame_in + j * c.width, c.width);
			for (int j = 0; j < c.height / 2; j++)
				memcpy(uv + j * stride, frame_in + c.width * c.height + j * c.width, c.width);
		} else {
			pattern(y, uv, stride, c.width, c.height, f);
		}

		if (idr) {
			prm.slice_type = V4L2_H264_SLICE_TYPE_I;
			prm.nalu_type = 5;
			prm.nal_reference_idc = 3;
			prm.idr_pic_id = idr_id++ & 0xffff;
			frame_num = 0;
		} else {
			prm.slice_type = V4L2_H264_SLICE_TYPE_P;
			prm.nalu_type = 1;
			prm.nal_reference_idc = 2;
			prm.reference_ts = (uint64_t)(f - 1) * 1000;	/* previous frame's timestamp */
			frame_num = (frame_num + 1) & 0xffff;
		}
		prm.frame_num = frame_num;
		prm.pic_parameter_set_id = 0;
		prm.cabac_init_idc = 0;
		prm.disable_deblocking_filter_idc = 0;
		prm.pic_init_qp_minus26 = c.qp - 26;
		prm.chroma_qp_index_offset = c.chroma_qp_offset;
		prm.flags = c.cabac ? V4L2_H264_ENCODE_FLAG_ENTROPY_CABAC : 0;
		rc.qp = c.qp;
		rc.qp_min = 0;
		rc.qp_max = 51;

		if (ioctl(mfd, MEDIA_IOC_REQUEST_ALLOC, &req))
			die("REQUEST_ALLOC");
		ctl[0].id = V4L2_CID_STATELESS_H264_ENCODE_PARAMS;
		ctl[0].ptr = &prm;
		ctl[0].size = sizeof(prm);
		ctl[1].id = V4L2_CID_STATELESS_H264_ENCODE_RC;
		ctl[1].ptr = &rc;
		ctl[1].size = sizeof(rc);
		ctls.which = V4L2_CTRL_WHICH_REQUEST_VAL;
		ctls.request_fd = req;
		ctls.count = 2;
		ctls.controls = ctl;
		if (ioctl(vfd, VIDIOC_S_EXT_CTRLS, &ctls))
			die("S_EXT_CTRLS");

		ob.type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
		ob.memory = V4L2_MEMORY_MMAP;
		ob.index = bi;
		ob.m.planes = opl;
		ob.length = 1;
		opl[0].bytesused = of.fmt.pix_mp.plane_fmt[0].sizeimage;
		ob.flags = V4L2_BUF_FLAG_REQUEST_FD;
		ob.request_fd = req;
		ob.timestamp.tv_sec = 0;
		ob.timestamp.tv_usec = f;	/* = f * 1000 ns, see reference_ts */
		if (ioctl(vfd, VIDIOC_QBUF, &ob))
			die("QBUF raw");
		cb.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
		cb.memory = V4L2_MEMORY_MMAP;
		cb.index = bi;
		cb.m.planes = cpl;
		cb.length = 1;
		if (ioctl(vfd, VIDIOC_QBUF, &cb))
			die("QBUF coded");
		ts = now_ms();
		if (ioctl(req, MEDIA_REQUEST_IOC_QUEUE))
			die("REQUEST_QUEUE");
		if (poll(&pfd, 1, 2000) != 1) {
			fprintf(stderr, "h264enc-test: frame %d: no result after 2 s\n", f);
			return 1;
		}
		if (ioctl(vfd, VIDIOC_DQBUF, &cb))
			die("DQBUF coded");
		ts = now_ms() - ts;
		if (ioctl(vfd, VIDIOC_DQBUF, &ob))
			die("DQBUF raw");
		close(req);
		if (cb.flags & V4L2_BUF_FLAG_ERROR) {
			fprintf(stderr, "h264enc-test: frame %d: buffer error\n", f);
			return 1;
		}

		uint8_t *d = cmap[bi];
		uint32_t n = cpl[0].bytesused - cpl[0].data_offset;

		d += cpl[0].data_offset;
		if (idr) {
			size_t h = write_sps_pps(hdr, &c);

			fwrite(hdr, 1, h, out);
			bytes_total += h;
			keyframes++;
		}
		if (f == 0)
			printf("first coded bytes: %02x %02x %02x %02x %02x %02x (flags 0x%x)\n", d[0], d[1],
			       d[2], d[3], d[4], d[5], cb.flags);
		if (!(n >= 4 && d[0] == 0 && d[1] == 0 && (d[2] == 1 || (d[2] == 0 && d[3] == 1)))) {
			static const uint8_t sc[4] = { 0, 0, 0, 1 };

			fwrite(sc, 1, 4, out);	/* hardware output without a start code */
			bytes_total += 4;
		}
		fwrite(d, 1, n, out);
		bytes_total += n;
		hw_total += ts;
		if (ts > hw_max)
			hw_max = ts;
		if (f < 3 || f % 60 == 0)
			printf("frame %d %c %u bytes %.1f ms\n", f, idr ? 'I' : 'P', n, ts);
	}
	fclose(out);
	printf("done: %d frames (%d IDR) in %.0f ms, %.1f fps overall; hardware wait avg %.2f ms max %.2f ms;"
	       " %lld bytes = %.0f kbit/s at %d fps\n", c.frames, keyframes, now_ms() - t0,
	       c.frames * 1000.0 / (now_ms() - t0), hw_total / c.frames, hw_max, bytes_total,
	       bytes_total * 8.0 * c.fps / c.frames / 1000, c.fps);
	return 0;
}

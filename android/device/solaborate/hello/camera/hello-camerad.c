// SPDX-License-Identifier: Apache-2.0
/*
 * hello-camerad: camera pipeline setup and simple 3A for the Solaborate HELLO.
 *
 * The HELLO's IMX317 sensor feeds the RK3288 ISP (Linux rkisp1 driver). The ISP produces YUV frames
 * on its main path video node, which Android's camera service uses like a webcam. This daemon:
 *
 *  1. configures the media pipeline once: sensor -> ISP -> main path resizer at the sensor size;
 *  2. runs automatic exposure and white balance from the ISP's statistics node: exposure time and
 *     analogue gain on the sensor, colour gains and black level in the ISP (through the params node),
 *     with the ISP's defect pixel correction on (hot pixels), colour correction, lens shading and
 *     noise reduction from the camera module's calibration when /vendor/etc/hello-camera-tuning.txt
 *     exists, and the demosaicing filter's noise reduction and sharpening by sensor gain;
 *  3. tells the camera HAL how the HELLO is mounted. Standing on a TV the accelerometer's Z axis
 *     reads about -1 g, hanging upside down under it about +1 g; then vendor.hello.camera.inverted
 *     is 1 and the HAL turns the picture by 180 degrees. persist.vendor.hello.camera.mount
 *     (auto, upright, inverted) can override the accelerometer;
 *  4. lights the LED ring around the lens while the camera streams.
 *
 * It only touches the statistics and parameter nodes and the sensor controls, so it runs alongside
 * whatever opens the main path. Without a running stream it just waits.
 *
 * Usage: hello-camerad [-v] [-1] [-t <tuning file>] [-n ccm|lsc|dpf|flt]... [-F <d>:<s>]
 *   -v: log every adjustment; -1: configure the pipeline and exit; -t: another tuning file;
 *   -n: leave the colour correction (ccm), lens shading (lsc), noise reduction pre-filter (dpf) or
 *   demosaicing filter (flt) off, for comparisons; -F: fixed filter levels (denoise and
 *   sharpening, 0-10) instead of the levels by sensor gain
 */

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <poll.h>
#include <stdarg.h>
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

#include <linux/i2c-dev.h>
#include <linux/media.h>
#include <linux/rkisp1-config.h>
#include <linux/v4l2-subdev.h>
#include <linux/videodev2.h>

#ifdef __ANDROID__
#include <android/log.h>
#include <sys/system_properties.h>
#define LOG_TAG "hello-camerad"
#endif

static int verbose;

static void logmsg(const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
#ifdef __ANDROID__
	__android_log_vprint(ANDROID_LOG_INFO, LOG_TAG, fmt, ap);
#else
	vfprintf(stderr, fmt, ap);
	fputc('\n', stderr);
#endif
	va_end(ap);
}

/* ---------------------------------------------------------------- media graph */

struct entity {
	uint32_t id;
	char name[64];
	uint32_t function;
	char dev[160];
};

static struct entity ents[32];
static int n_ents;

static int dev_path(uint32_t major, uint32_t minor, char *out, size_t len)
{
	char p[64], line[128];
	FILE *f;

	snprintf(p, sizeof(p), "/sys/dev/char/%u:%u/uevent", major, minor);
	f = fopen(p, "r");
	if (!f)
		return -1;
	while (fgets(line, sizeof(line), f)) {
		if (!strncmp(line, "DEVNAME=", 8)) {
			line[strcspn(line, "\n")] = 0;
			snprintf(out, len, "/dev/%s", line + 8);
			fclose(f);
			return 0;
		}
	}
	fclose(f);
	return -1;
}

static int open_media(void)
{
	struct media_device_info info;
	char p[32];

	for (int i = 0; i < 8; i++) {
		snprintf(p, sizeof(p), "/dev/media%d", i);
		int fd = open(p, O_RDWR | O_CLOEXEC);
		if (fd < 0)
			continue;
		memset(&info, 0, sizeof(info));
		if (!ioctl(fd, MEDIA_IOC_DEVICE_INFO, &info) && !strcmp(info.driver, "rkisp1"))
			return fd;
		close(fd);
	}
	return -1;
}

static int load_entities(int mfd)
{
	struct media_entity_desc e;

	n_ents = 0;
	memset(&e, 0, sizeof(e));
	e.id = MEDIA_ENT_ID_FLAG_NEXT;
	while (n_ents < 32 && !ioctl(mfd, MEDIA_IOC_ENUM_ENTITIES, &e)) {
		struct entity *x = &ents[n_ents++];

		x->id = e.id;
		snprintf(x->name, sizeof(x->name), "%s", e.name);
		x->function = e.type;
		x->dev[0] = 0;
		if (e.dev.major || e.dev.minor)
			dev_path(e.dev.major, e.dev.minor, x->dev, sizeof(x->dev));
		e.id |= MEDIA_ENT_ID_FLAG_NEXT;
	}
	return n_ents;
}

static const struct entity *find_entity(const char *name)
{
	for (int i = 0; i < n_ents; i++)
		if (!strncmp(ents[i].name, name, strlen(name)))
			return &ents[i];
	return NULL;
}

static const struct entity *find_sensor(void)
{
	for (int i = 0; i < n_ents; i++)
		if (ents[i].function == MEDIA_ENT_F_CAM_SENSOR)
			return &ents[i];
	return find_entity("imx317");
}

static int set_fmt(int fd, uint32_t pad, uint32_t code, uint32_t w, uint32_t h)
{
	struct v4l2_subdev_format f;

	memset(&f, 0, sizeof(f));
	f.which = V4L2_SUBDEV_FORMAT_ACTIVE;
	f.pad = pad;
	f.format.code = code;
	f.format.width = w;
	f.format.height = h;
	f.format.field = V4L2_FIELD_NONE;
	return ioctl(fd, VIDIOC_SUBDEV_S_FMT, &f);
}

static int set_crop(int fd, uint32_t pad, uint32_t w, uint32_t h)
{
	struct v4l2_subdev_selection s;

	memset(&s, 0, sizeof(s));
	s.which = V4L2_SUBDEV_FORMAT_ACTIVE;
	s.pad = pad;
	s.target = V4L2_SEL_TGT_CROP;
	s.r.width = w;
	s.r.height = h;
	return ioctl(fd, VIDIOC_SUBDEV_S_SELECTION, &s);
}

/* open an optional pipeline subdevice; -1 if the kernel does not have it */
static int open_optional(const char *name)
{
	const struct entity *e = find_entity(name);

	return (e && e->dev[0]) ? open(e->dev, O_RDWR | O_CLOEXEC) : -1;
}

/*
 * sensor -> CSI receiver -> ISP -> main path resizer at the sensor's size; returns 0 on success.
 * Starting a stream validates every enabled link the media graph walk reaches, not only the
 * streaming path: the CSI receiver (rkisp1_csi, Linux 6.4 and later) and the self path resizer,
 * which the ISP output also feeds, must match the sensor too, or VIDIOC_STREAMON fails with EPIPE
 * ("link 'rkisp1_isp':2 -> 'rkisp1_resizer_selfpath':0 failed validation", 2026-12-03).
 */
static int configure_pipeline(uint32_t *w, uint32_t *h)
{
	const struct entity *sen = find_sensor(), *isp = find_entity("rkisp1_isp"),
			    *rsz = find_entity("rkisp1_resizer_mainpath");
	struct v4l2_subdev_format sf;
	int sfd, ifd, rfd, cfd = -1, spfd = -1, ret = 0;

	if (!sen || !isp || !rsz || !sen->dev[0] || !isp->dev[0] || !rsz->dev[0]) {
		logmsg("camera pipeline entities not found");
		return -1;
	}
	sfd = open(sen->dev, O_RDWR | O_CLOEXEC);
	ifd = open(isp->dev, O_RDWR | O_CLOEXEC);
	rfd = open(rsz->dev, O_RDWR | O_CLOEXEC);
	if (sfd < 0 || ifd < 0 || rfd < 0) {
		logmsg("cannot open the pipeline subdevices: %s", strerror(errno));
		ret = -1;
		goto out;
	}
	cfd = open_optional("rkisp1_csi");
	spfd = open_optional("rkisp1_resizer_selfpath");

	memset(&sf, 0, sizeof(sf));
	sf.which = V4L2_SUBDEV_FORMAT_ACTIVE;
	sf.pad = 0;
	if (ioctl(sfd, VIDIOC_SUBDEV_G_FMT, &sf)) {
		ret = -1;
		goto out;
	}
	*w = sf.format.width;
	*h = sf.format.height;

	if (cfd >= 0)
		ret |= set_fmt(cfd, 0, sf.format.code, *w, *h);	/* CSI sink; the source follows */
	ret |= set_fmt(ifd, 0, sf.format.code, *w, *h);		/* ISP sink: Bayer */
	ret |= set_crop(ifd, 0, *w, *h);
	ret |= set_fmt(ifd, 2, MEDIA_BUS_FMT_YUYV8_2X8, *w, *h);	/* ISP source: YUV */
	ret |= set_crop(ifd, 2, *w, *h);
	ret |= set_fmt(rfd, 0, MEDIA_BUS_FMT_YUYV8_2X8, *w, *h);	/* resizer sink */
	ret |= set_crop(rfd, 0, *w, *h);
	ret |= set_fmt(rfd, 1, MEDIA_BUS_FMT_YUYV8_1_5X8, *w, *h);	/* resizer source: 4:2:0 */
	if (spfd >= 0) {						/* self path resizer sink */
		ret |= set_fmt(spfd, 0, MEDIA_BUS_FMT_YUYV8_2X8, *w, *h);
		ret |= set_crop(spfd, 0, *w, *h);
	}
	logmsg("pipeline %s %ux%u -> %sISP -> main path%s: %s", sen->name, *w, *h,
	       cfd >= 0 ? "CSI -> " : "", spfd >= 0 ? " (self path matched)" : "",
	       ret ? "FAILED" : "ok");
out:
	if (sfd >= 0)
		close(sfd);
	if (ifd >= 0)
		close(ifd);
	if (rfd >= 0)
		close(rfd);
	if (cfd >= 0)
		close(cfd);
	if (spfd >= 0)
		close(spfd);
	return ret ? -1 : 0;
}

/* ---------------------------------------------------------------- video meta nodes */

struct mbuf {
	void *p;
	size_t len;
};

static int setup_meta(const char *dev, enum v4l2_buf_type type, uint32_t fourcc, struct mbuf *b,
		      int n)
{
	struct v4l2_format f;
	struct v4l2_requestbuffers rb;
	int fd = open(dev, O_RDWR | O_NONBLOCK | O_CLOEXEC);

	if (fd < 0)
		return -1;
	memset(&f, 0, sizeof(f));
	f.type = type;
	f.fmt.meta.dataformat = fourcc;
	if (ioctl(fd, VIDIOC_S_FMT, &f))
		goto fail;
	memset(&rb, 0, sizeof(rb));
	rb.count = n;
	rb.type = type;
	rb.memory = V4L2_MEMORY_MMAP;
	if (ioctl(fd, VIDIOC_REQBUFS, &rb) || rb.count < (unsigned)n)
		goto fail;
	for (int i = 0; i < n; i++) {
		struct v4l2_buffer vb;

		memset(&vb, 0, sizeof(vb));
		vb.type = type;
		vb.memory = V4L2_MEMORY_MMAP;
		vb.index = i;
		if (ioctl(fd, VIDIOC_QUERYBUF, &vb))
			goto fail;
		b[i].len = vb.length;
		b[i].p = mmap(NULL, vb.length, PROT_READ | PROT_WRITE, MAP_SHARED, fd, vb.m.offset);
		if (b[i].p == MAP_FAILED)
			goto fail;
	}
	return fd;
fail:
	logmsg("cannot set up %s: %s", dev, strerror(errno));
	close(fd);
	return -1;
}

static int qbuf(int fd, enum v4l2_buf_type type, int index, size_t bytes)
{
	struct v4l2_buffer vb;

	memset(&vb, 0, sizeof(vb));
	vb.type = type;
	vb.memory = V4L2_MEMORY_MMAP;
	vb.index = index;
	vb.bytesused = bytes;
	return ioctl(fd, VIDIOC_QBUF, &vb);
}

static int dqbuf(int fd, enum v4l2_buf_type type)
{
	struct v4l2_buffer vb;

	memset(&vb, 0, sizeof(vb));
	vb.type = type;
	vb.memory = V4L2_MEMORY_MMAP;
	if (ioctl(fd, VIDIOC_DQBUF, &vb))
		return -1;
	return vb.index;
}

/* ---------------------------------------------------------------- sensor controls */

static int get_ctrl_range(int fd, uint32_t id, int32_t *min, int32_t *max)
{
	struct v4l2_queryctrl q;

	memset(&q, 0, sizeof(q));
	q.id = id;
	if (ioctl(fd, VIDIOC_QUERYCTRL, &q))
		return -1;
	*min = q.minimum;
	*max = q.maximum;
	return 0;
}

static int set_ctrl(int fd, uint32_t id, int32_t v)
{
	struct v4l2_control c = { .id = id, .value = v };

	return ioctl(fd, VIDIOC_S_CTRL, &c);
}

/* ---------------------------------------------------------------- 3A */

#define NB_STATS 4
#define NB_PARAMS 4
#define AE_TARGET 46.0		/* mean of the linear (pre-gamma) luma, 8 bit: about 18% grey */
#define GAMMA 2.2
#define GAIN_UNIT 128.0		/* sensor analogue gain code for 1.0x */
#define BLACK_LEVEL 200		/* ISP black level subtraction, 12-bit scale (sensor: 50 @ 10 bit) */

struct state {
	double r_gain, b_gain;		/* ISP colour gains, 1.0 = unity */
	double exposure;		/* sensor exposure, lines */
	double again;			/* sensor analogue gain, code */
	int32_t exp_min, exp_max, gain_min, gain_max;
	unsigned frames;
};

/*
 * Colour correction and lens shading (see update_tuning): what the ISP was last given, and whether
 * the next parameter buffer has to carry it.
 */
static struct rkisp1_cif_isp_ctk_config ctk_cur;
static struct rkisp1_cif_isp_lsc_config lsc_cur;
static int tune_on, tune_started, ctk_dirty, lsc_dirty, no_ccm, no_lsc;
static const char *tune_light = "-";
static double tune_light_w, tune_vig;

/* Noise reduction (DPF) and filter (FLT), see update_nr: the same pattern. */
#define NLL_POINTS RKISP1_CIF_ISP_DPF_MAX_NLF_COEFFS
#define SPATIAL_POINTS RKISP1_CIF_ISP_DPF_MAX_SPATIAL_COEFFS

static struct {
	int have;			/* bit 0: dpf line, bit 1: dpf_nll line */
	int log_scale;
	double sigma_g, sigma_rb, gradient, offset;
	uint16_t nll[NLL_POINTS];
} dpf_tune;

static struct rkisp1_cif_isp_dpf_config dpf_cfg;
static struct rkisp1_cif_isp_dpf_strength_config dpf_str;
static struct rkisp1_cif_isp_flt_config flt_cur;
static int no_dpf, no_flt, dpf_on, flt_on, dpf_dirty, dpf_str_dirty, flt_dirty;
static int flt_fix_d = -1, flt_fix_s = -1, flt_d = -1, flt_s = -1;
static double dpf_gain = -1;


static uint16_t to_q8(double g)
{
	long v = lround(g * 256.0);

	if (v < 64)
		v = 64;
	if (v > 1023)
		v = 1023;
	return (uint16_t)v;
}

/*
 * Output gamma for the V10 ISP: 17 points over the 12-bit input. In logarithmic mode the hardware
 * spaces them densely near black: segment widths 64 x4, 128 x4, 256 x3, 512 x5.
 */
static void fill_gamma(uint16_t *y)
{
	static const int dx[16] = { 64, 64, 64, 64, 128, 128, 128, 128,
				    256, 256, 256, 512, 512, 512, 512, 512 };
	int x = 0;

	for (int i = 0; i < 17; i++) {
		y[i] = (uint16_t)lround(1023.0 * pow(x / 4096.0, 1.0 / GAMMA));
		if (i < 16)
			x += dx[i];
	}
	y[16] = 1023;
}

/*
 * Defect pixel cluster correction (hot and dead pixels), stage 1 with three method sets. The
 * values are the sets of libcamera's rkisp1 tuning data (src/ipa/rkisp1/data/ov5640.yaml,
 * CC0-1.0), encoded as libcamera's src/ipa/rkisp1/algorithms/dpcc.cpp does. Each pair is
 * {green, red-blue}; 0 means the method is not used in that set.
 */
struct dpcc_set {
	uint8_t line_thresh[2], line_mad_fac[2], pg_fac[2], rnd_thresh[2], rg_fac[2];
	uint8_t ro_limit[2], rnd_offs[2];
};

static const struct dpcc_set dpcc_sets[RKISP1_CIF_ISP_DPCC_METHODS_MAX] = {
	{ { 8, 8 }, { 4, 4 }, { 8, 8 }, { 10, 10 }, { 32, 32 }, { 1, 1 }, { 2, 2 } },
	{ { 24, 32 }, { 16, 24 }, { 6, 8 }, { 0, 0 }, { 0, 0 }, { 2, 2 }, { 0, 0 } },
	{ { 32, 32 }, { 4, 4 }, { 10, 10 }, { 6, 8 }, { 4, 4 }, { 1, 2 }, { 2, 2 } },
};

static void fill_dpcc(struct rkisp1_cif_isp_dpcc_config *c)
{
	c->mode = RKISP1_CIF_ISP_DPCC_MODE_STAGE1_ENABLE;
	c->output_mode = RKISP1_CIF_ISP_DPCC_OUTPUT_MODE_STAGE1_INCL_G_CENTER |
			 RKISP1_CIF_ISP_DPCC_OUTPUT_MODE_STAGE1_INCL_RB_CENTER;
	for (int i = 0; i < RKISP1_CIF_ISP_DPCC_METHODS_MAX; i++) {
		const struct dpcc_set *d = &dpcc_sets[i];
		struct rkisp1_cif_isp_dpcc_methods_config *m = &c->methods[i];

		c->set_use |= 1u << i;
		if (d->pg_fac[0]) {
			m->method |= RKISP1_CIF_ISP_DPCC_METHODS_SET_PG_GREEN_ENABLE;
			m->pg_fac |= RKISP1_CIF_ISP_DPCC_PG_FAC_G(d->pg_fac[0]);
		}
		if (d->pg_fac[1]) {
			m->method |= RKISP1_CIF_ISP_DPCC_METHODS_SET_PG_RED_BLUE_ENABLE;
			m->pg_fac |= RKISP1_CIF_ISP_DPCC_PG_FAC_RB(d->pg_fac[1]);
		}
		if (d->ro_limit[0]) {
			m->method |= RKISP1_CIF_ISP_DPCC_METHODS_SET_RO_GREEN_ENABLE;
			c->ro_limits |= RKISP1_CIF_ISP_DPCC_RO_LIMITS_n_G(i, d->ro_limit[0]);
		}
		if (d->ro_limit[1]) {
			m->method |= RKISP1_CIF_ISP_DPCC_METHODS_SET_RO_RED_BLUE_ENABLE;
			c->ro_limits |= RKISP1_CIF_ISP_DPCC_RO_LIMITS_n_RB(i, d->ro_limit[1]);
		}
		if (d->rg_fac[0]) {
			m->method |= RKISP1_CIF_ISP_DPCC_METHODS_SET_RG_GREEN_ENABLE;
			m->rg_fac |= RKISP1_CIF_ISP_DPCC_RG_FAC_G(d->rg_fac[0]);
		}
		if (d->rg_fac[1]) {
			m->method |= RKISP1_CIF_ISP_DPCC_METHODS_SET_RG_RED_BLUE_ENABLE;
			m->rg_fac |= RKISP1_CIF_ISP_DPCC_RG_FAC_RB(d->rg_fac[1]);
		}
		if (d->rnd_offs[0]) {
			m->method |= RKISP1_CIF_ISP_DPCC_METHODS_SET_RND_GREEN_ENABLE;
			c->rnd_offs |= RKISP1_CIF_ISP_DPCC_RND_OFFS_n_G(i, d->rnd_offs[0]);
		}
		if (d->rnd_offs[1]) {
			m->method |= RKISP1_CIF_ISP_DPCC_METHODS_SET_RND_RED_BLUE_ENABLE;
			c->rnd_offs |= RKISP1_CIF_ISP_DPCC_RND_OFFS_n_RB(i, d->rnd_offs[1]);
		}
		if (d->rnd_thresh[0]) {
			m->method |= RKISP1_CIF_ISP_DPCC_METHODS_SET_RND_GREEN_ENABLE;
			m->rnd_thresh |= RKISP1_CIF_ISP_DPCC_RND_THRESH_G(d->rnd_thresh[0]);
		}
		if (d->rnd_thresh[1]) {
			m->method |= RKISP1_CIF_ISP_DPCC_METHODS_SET_RND_RED_BLUE_ENABLE;
			m->rnd_thresh |= RKISP1_CIF_ISP_DPCC_RND_THRESH_RB(d->rnd_thresh[1]);
		}
		if (d->line_thresh[0] || d->line_mad_fac[0]) {
			m->method |= RKISP1_CIF_ISP_DPCC_METHODS_SET_LC_GREEN_ENABLE;
			m->line_thresh |= RKISP1_CIF_ISP_DPCC_LINE_THRESH_G(d->line_thresh[0]);
			m->line_mad_fac |= RKISP1_CIF_ISP_DPCC_LINE_MAD_FAC_G(d->line_mad_fac[0]);
		}
		if (d->line_thresh[1] || d->line_mad_fac[1]) {
			m->method |= RKISP1_CIF_ISP_DPCC_METHODS_SET_LC_RED_BLUE_ENABLE;
			m->line_thresh |= RKISP1_CIF_ISP_DPCC_LINE_THRESH_RB(d->line_thresh[1]);
			m->line_mad_fac |= RKISP1_CIF_ISP_DPCC_LINE_MAD_FAC_RB(d->line_mad_fac[1]);
		}
	}
}

static void fill_params(struct rkisp1_params_cfg *p, const struct state *s, uint32_t w, uint32_t h)
{
	memset(p, 0, sizeof(*p));

	/* measurements: AWB in YCbCr mode over the whole frame, AE means over the whole frame */
	p->meas.awb_meas_config.awb_wnd.h_size = w;
	p->meas.awb_meas_config.awb_wnd.v_size = h;
	p->meas.awb_meas_config.awb_mode = RKISP1_CIF_ISP_AWB_MODE_YCBCR;
	p->meas.awb_meas_config.min_y = 16;
	p->meas.awb_meas_config.max_y = 250;
	p->meas.awb_meas_config.min_c = 16;
	p->meas.awb_meas_config.max_csum = 250;
	p->meas.awb_meas_config.awb_ref_cr = 128;
	p->meas.awb_meas_config.awb_ref_cb = 128;
	p->meas.awb_meas_config.frames = 0;

	p->meas.aec_config.mode = RKISP1_CIF_ISP_EXP_MEASURING_MODE_1;
	p->meas.aec_config.autostop = RKISP1_CIF_ISP_EXP_CTRL_AUTOSTOP_0;
	p->meas.aec_config.meas_window.h_size = w;
	p->meas.aec_config.meas_window.v_size = h;

	/* black level and colour gains */
	p->others.bls_config.enable_auto = 0;
	p->others.bls_config.fixed_val.r = BLACK_LEVEL;
	p->others.bls_config.fixed_val.gr = BLACK_LEVEL;
	p->others.bls_config.fixed_val.gb = BLACK_LEVEL;
	p->others.bls_config.fixed_val.b = BLACK_LEVEL;

	p->others.awb_gain_config.gain_red = to_q8(s->r_gain);
	p->others.awb_gain_config.gain_green_r = 256;
	p->others.awb_gain_config.gain_blue = to_q8(s->b_gain);
	p->others.awb_gain_config.gain_green_b = 256;

	p->others.goc_config.mode = RKISP1_CIF_ISP_GOC_MODE_LOGARITHMIC;
	fill_gamma(p->others.goc_config.gamma_y);

	fill_dpcc(&p->others.dpcc_config);

	p->module_en_update = RKISP1_CIF_ISP_MODULE_AWB | RKISP1_CIF_ISP_MODULE_AEC |
			      RKISP1_CIF_ISP_MODULE_AWB_GAIN | RKISP1_CIF_ISP_MODULE_BLS |
			      RKISP1_CIF_ISP_MODULE_GOC | RKISP1_CIF_ISP_MODULE_DPCC;
	p->module_ens = p->module_en_update;
	p->module_cfg_update = p->module_en_update;

	/*
	 * Colour correction and lens shading: on with a tuning file, their tables only when they
	 * changed; otherwise explicitly off (the ISP keeps both until told, also across streams).
	 */
	p->module_en_update |= RKISP1_CIF_ISP_MODULE_CTK | RKISP1_CIF_ISP_MODULE_LSC;
	if (tune_on && !no_ccm) {
		p->module_ens |= RKISP1_CIF_ISP_MODULE_CTK;
		if (ctk_dirty) {
			p->others.ctk_config = ctk_cur;
			p->module_cfg_update |= RKISP1_CIF_ISP_MODULE_CTK;
		}
	}
	if (tune_on && !no_lsc) {
		p->module_ens |= RKISP1_CIF_ISP_MODULE_LSC;
		if (lsc_dirty) {
			p->others.lsc_config = lsc_cur;
			p->module_cfg_update |= RKISP1_CIF_ISP_MODULE_LSC;
		}
	}

	/*
	 * Noise reduction pre-filter and demosaicing filter: the same scheme. The filter's settings
	 * and its enable are separate in the driver (rkisp1_flt_config keeps the enable bit); the
	 * DPF strength has no enable and is written whenever it is flagged.
	 */
	p->module_en_update |= RKISP1_CIF_ISP_MODULE_DPF | RKISP1_CIF_ISP_MODULE_FLT;
	if (dpf_on) {
		p->module_ens |= RKISP1_CIF_ISP_MODULE_DPF;
		if (dpf_dirty) {
			p->others.dpf_config = dpf_cfg;
			p->module_cfg_update |= RKISP1_CIF_ISP_MODULE_DPF;
		}
		if (dpf_str_dirty) {
			p->others.dpf_strength_config = dpf_str;
			p->module_cfg_update |= RKISP1_CIF_ISP_MODULE_DPF_STRENGTH;
		}
	}
	if (flt_on) {
		p->module_ens |= RKISP1_CIF_ISP_MODULE_FLT;
		if (flt_dirty) {
			p->others.flt_config = flt_cur;
			p->module_cfg_update |= RKISP1_CIF_ISP_MODULE_FLT;
		}
	}
}

/* AWB in YCbCr mode measures after the colour gains; undo them to get the sensor's ratios */
static void run_awb(struct state *s, const struct rkisp1_cif_isp_awb_meas *m)
{
	double y = m->mean_y_or_g, cb = m->mean_cb_or_b - 128.0, cr = m->mean_cr_or_r - 128.0;
	double r = y + 1.402 * cr, g = y - 0.344 * cb - 0.714 * cr, b = y + 1.772 * cb;

	if (m->cnt < 1000 || r <= 1 || g <= 1 || b <= 1)
		return;
	r /= s->r_gain;
	b /= s->b_gain;
	/* gray world, moved a third of the way per update */
	s->r_gain += (g / r - s->r_gain) / 3.0;
	s->b_gain += (g / b - s->b_gain) / 3.0;
	if (s->r_gain < 0.5)
		s->r_gain = 0.5;
	if (s->r_gain > 3.9)
		s->r_gain = 3.9;
	if (s->b_gain < 0.5)
		s->b_gain = 0.5;
	if (s->b_gain > 3.9)
		s->b_gain = 3.9;
}

/* AE: total exposure = lines * gain; spend exposure time first, then gain */
static int run_ae(struct state *s, const struct rkisp1_cif_isp_ae_stat *ae)
{
	double sum = 0, mean, ratio, total, lines, gain;

	for (int i = 0; i < RKISP1_CIF_ISP_AE_MEAN_MAX_V10; i++)
		sum += ae->exp_mean[i];
	mean = sum / RKISP1_CIF_ISP_AE_MEAN_MAX_V10;
	if (mean < 1)
		mean = 1;
	ratio = AE_TARGET / mean;
	if (fabs(ratio - 1.0) < 0.06)
		return 0;
	ratio = sqrt(ratio);		/* damping: half the step in log space */
	if (ratio > 2.0)
		ratio = 2.0;
	if (ratio < 0.5)
		ratio = 0.5;

	total = s->exposure * s->again * ratio;
	lines = total / GAIN_UNIT;
	if (lines > s->exp_max)
		lines = s->exp_max;
	if (lines < s->exp_min)
		lines = s->exp_min;
	gain = total / lines;
	if (gain > s->gain_max)
		gain = s->gain_max;
	if (gain < s->gain_min)
		gain = s->gain_min;
	s->exposure = lines;
	s->again = gain;
	return 1;
}

/* ---------------------------------------------------------------- colour and lens shading */

/*
 * Colour correction and lens shading from the camera module's calibration: the stock system's
 * IMX317.xml, converted by make-camera-tuning.py (android/extract-files.sh; not distributed). Per
 * illuminant the file gives the white balance gains under that light, a colour correction matrix,
 * and lens shading tables at two levels of vignetting correction. The daemon blends the
 * illuminants by how close the current white balance gains are to theirs, and lowers the
 * vignetting correction as the sensor gain rises (less noise in the corners), as the stock camera
 * engine did. Without the file the picture has neither.
 *
 * The white balance itself does not change: the matrices map grey to grey, so grey world settles
 * on the same gains with or without them.
 */
#define TUNING_FILE "/vendor/etc/hello-camera-tuning.txt"
#define MAX_ILLUMINANTS 8
#define MAX_VIG_POINTS 8
#define LSC_SAMPLES (RKISP1_CIF_ISP_LSC_SAMPLES_MAX * RKISP1_CIF_ISP_LSC_SAMPLES_MAX)
#define LSC_SECTORS RKISP1_CIF_ISP_LSC_SECTORS_TBL_SIZE
#define LIGHT_SIGMA 0.15	/* width of an illuminant's weight, in log white balance gain */
#define CTK_MIN_STEP 2		/* resend the matrix when a coefficient moves this much (1/128) */
#define LSC_MIN_STEP 4		/* resend the tables when a sample moves this much (1/1024) */

struct illuminant {
	char name[16];
	double r, b;				/* white balance gains under this light, green 1 */
	double ccm[9];
	uint16_t lsc[2][4][LSC_SAMPLES];	/* [level][R, Gr, Gb, B], 1024 = 1.0 */
	unsigned have;				/* bit 0: matrix, bits 1-8: tables */
};

static struct {
	int n, n_vig;
	unsigned w, h;
	double levels[2];			/* vignetting correction of the two table sets, % */
	double vig_gain[MAX_VIG_POINTS], vig_pct[MAX_VIG_POINTS];
	uint16_t sx[LSC_SECTORS], sy[LSC_SECTORS];
	struct illuminant ill[MAX_ILLUMINANTS];
} tuning;

/* the numbers after the keyword; -1 when there are more than max */
static int rest_numbers(char **save, double *v, int max)
{
	char *tok;
	int n = 0;

	while ((tok = strtok_r(NULL, " \t\r\n", save))) {
		if (n == max)
			return -1;
		v[n++] = strtod(tok, NULL);
	}
	return n;
}

static int load_tuning(const char *path, unsigned w, unsigned h)
{
	static const char *const channels[4] = { "r", "gr", "gb", "b" };
	static double v[LSC_SAMPLES];
	struct illuminant *cur = NULL;
	FILE *f = fopen(path, "re");
	char *line = NULL, *save, *key, *tok;
	size_t cap = 0;
	int lineno = 0, n, ok = 0;
	unsigned sum_x = 0, sum_y = 0;

	if (!f) {
		logmsg("no camera tuning (%s: %s): colour correction and lens shading off", path,
		       strerror(errno));
		return -1;
	}
	memset(&tuning, 0, sizeof(tuning));
	memset(&dpf_tune, 0, sizeof(dpf_tune));
	while (getline(&line, &cap, f) > 0) {
		lineno++;
		key = strtok_r(line, " \t\r\n", &save);
		if (!key || key[0] == '#')
			continue;
		if (!strcmp(key, "resolution")) {
			tok = strtok_r(NULL, " \t\r\n", &save);
			if (!tok || sscanf(tok, "%ux%u", &tuning.w, &tuning.h) != 2)
				goto bad;
		} else if (!strcmp(key, "lsc_sectors_x") || !strcmp(key, "lsc_sectors_y")) {
			uint16_t *s = key[12] == 'x' ? tuning.sx : tuning.sy;

			if (rest_numbers(&save, v, LSC_SECTORS) != LSC_SECTORS)
				goto bad;
			for (int i = 0; i < LSC_SECTORS; i++) {
				if (v[i] < 1 || v[i] > 1000)
					goto bad;
				s[i] = (uint16_t)v[i];
			}
		} else if (!strcmp(key, "lsc_levels")) {
			if (rest_numbers(&save, tuning.levels, 2) != 2 ||
			    tuning.levels[0] <= tuning.levels[1])
				goto bad;
		} else if (!strcmp(key, "vignetting")) {
			n = rest_numbers(&save, v, 2 * MAX_VIG_POINTS);
			if (n < 2 || n % 2)
				goto bad;
			tuning.n_vig = n / 2;
			for (int i = 0; i < tuning.n_vig; i++) {
				tuning.vig_gain[i] = v[2 * i];
				tuning.vig_pct[i] = v[2 * i + 1];
				if (i && tuning.vig_gain[i] <= tuning.vig_gain[i - 1])
					goto bad;
			}
		} else if (!strcmp(key, "illuminant")) {
			if (tuning.n == MAX_ILLUMINANTS || !(tok = strtok_r(NULL, " \t\r\n", &save)))
				goto bad;
			cur = &tuning.ill[tuning.n++];
			snprintf(cur->name, sizeof(cur->name), "%s", tok);
			if (rest_numbers(&save, v, 2) != 2 || v[0] <= 0 || v[1] <= 0)
				goto bad;
			cur->r = v[0];
			cur->b = v[1];
		} else if (!strcmp(key, "ccm")) {
			if (!cur || rest_numbers(&save, cur->ccm, 9) != 9)
				goto bad;
			cur->have |= 1;
		} else if (!strcmp(key, "lsc")) {
			int level = -1, ch = -1;

			if (!cur || !(tok = strtok_r(NULL, " \t\r\n", &save)))
				goto bad;
			for (int i = 0; i < 2; i++)
				if (atoi(tok) == (int)tuning.levels[i])
					level = i;
			if (level < 0 || !(tok = strtok_r(NULL, " \t\r\n", &save)))
				goto bad;
			for (int i = 0; i < 4; i++)
				if (!strcmp(tok, channels[i]))
					ch = i;
			if (ch < 0 || rest_numbers(&save, v, LSC_SAMPLES) != LSC_SAMPLES)
				goto bad;
			for (int i = 0; i < LSC_SAMPLES; i++) {
				if (v[i] < 0 || v[i] > 4095)
					goto bad;
				cur->lsc[level][ch][i] = (uint16_t)v[i];
			}
			cur->have |= 1u << (1 + level * 4 + ch);
		} else if (!strcmp(key, "dpf")) {
			/* nll scale (1 logarithmic), sigma green, sigma red/blue, gradient, offset */
			if (rest_numbers(&save, v, 5) != 5 || (v[0] != 0 && v[0] != 1) || v[1] < 1 ||
			    v[2] < 1 || v[3] < 0)
				goto bad;
			dpf_tune.log_scale = (int)v[0];
			dpf_tune.sigma_g = v[1];
			dpf_tune.sigma_rb = v[2];
			dpf_tune.gradient = v[3];
			dpf_tune.offset = v[4];
			dpf_tune.have |= 1;
		} else if (!strcmp(key, "dpf_nll")) {
			if (rest_numbers(&save, v, NLL_POINTS) != NLL_POINTS)
				goto bad;
			for (int i = 0; i < NLL_POINTS; i++) {
				if (v[i] < 0 || v[i] > 4095)
					goto bad;
				dpf_tune.nll[i] = (uint16_t)v[i];
			}
			dpf_tune.have |= 2;
		}
	}
	for (int i = 0; i < LSC_SECTORS; i++) {
		sum_x += tuning.sx[i];
		sum_y += tuning.sy[i];
	}
	if (!tuning.n || !tuning.n_vig) {
		logmsg("camera tuning %s: incomplete", path);
	} else if (tuning.w != w || tuning.h != h || 2 * sum_x != w || 2 * sum_y != h) {
		logmsg("camera tuning %s is for %ux%u, the sensor runs %ux%u: not used", path, tuning.w,
		       tuning.h, w, h);
	} else {
		ok = 1;
		for (int i = 0; i < tuning.n; i++)
			if (tuning.ill[i].have != 0x1ff) {
				logmsg("camera tuning %s: %s incomplete", path, tuning.ill[i].name);
				ok = 0;
			}
	}
	free(line);
	fclose(f);
	if (!ok)
		return -1;
	logmsg("camera tuning %s: %d illuminants, colour correction and lens shading on", path,
	       tuning.n);
	return 0;
bad:
	logmsg("camera tuning %s: line %d not understood", path, lineno);
	free(line);
	fclose(f);
	return -1;
}

/* vignetting correction in % for a sensor gain, linear between the file's points */
static double vignetting(double gain)
{
	if (gain <= tuning.vig_gain[0])
		return tuning.vig_pct[0];
	for (int i = 1; i < tuning.n_vig; i++)
		if (gain <= tuning.vig_gain[i])
			return tuning.vig_pct[i - 1] + (tuning.vig_pct[i] - tuning.vig_pct[i - 1]) *
				(gain - tuning.vig_gain[i - 1]) / (tuning.vig_gain[i] - tuning.vig_gain[i - 1]);
	return tuning.vig_pct[tuning.n_vig - 1];
}

/* 11-bit two's complement, 4 integer and 7 fraction bits */
static uint16_t ctk_coeff(double c)
{
	long v = lround(c * 128.0);

	if (v < -1024)
		v = -1024;
	if (v > 1023)
		v = 1023;
	return (uint16_t)(v & 0x7ff);
}

static int ctk_value(uint16_t c)
{
	return c & 0x400 ? (int)c - 0x800 : (int)c;
}

static void update_tuning(const struct state *s)
{
	static struct rkisp1_cif_isp_lsc_config lsc;
	struct rkisp1_cif_isp_ctk_config ctk;
	uint16_t (*tbl[4])[RKISP1_CIF_ISP_LSC_SAMPLES_MAX] = {
		lsc.r_data_tbl, lsc.gr_data_tbl, lsc.gb_data_tbl, lsc.b_data_tbl
	};
	double w[MAX_ILLUMINANTS], d2[MAX_ILLUMINANTS], sum = 0, ccm[9] = { 0 }, frac;
	double lr = log(s->r_gain), lb = log(s->b_gain);
	int best = 0, step = 0;

	if (!tune_on)
		return;

	/* illuminant weights: a Gaussian around each light's white balance gains */
	for (int i = 0; i < tuning.n; i++) {
		double dr = lr - log(tuning.ill[i].r), db = lb - log(tuning.ill[i].b);

		d2[i] = dr * dr + db * db;
		if (d2[i] < d2[best])
			best = i;
		w[i] = exp(-d2[i] / (2 * LIGHT_SIGMA * LIGHT_SIGMA));
		sum += w[i];
	}
	if (sum < 1e-9) {		/* far from every light: the nearest one */
		for (int i = 0; i < tuning.n; i++)
			w[i] = i == best;
		sum = 1;
	}

	tune_vig = vignetting(s->again / GAIN_UNIT);
	frac = (tune_vig - tuning.levels[1]) / (tuning.levels[0] - tuning.levels[1]);
	if (frac < 0)
		frac = 0;
	if (frac > 1)
		frac = 1;

	memset(&ctk, 0, sizeof(ctk));
	for (int i = 0; i < tuning.n; i++)
		for (int k = 0; k < 9; k++)
			ccm[k] += w[i] / sum * tuning.ill[i].ccm[k];
	for (int k = 0; k < 9; k++)
		ctk.coeff[k / 3][k % 3] = ctk_coeff(ccm[k]);

	memset(&lsc, 0, sizeof(lsc));
	for (int c = 0; c < 4; c++)
		for (int k = 0; k < LSC_SAMPLES; k++) {
			double v = 0;

			for (int i = 0; i < tuning.n; i++)
				v += w[i] / sum * (frac * tuning.ill[i].lsc[0][c][k] +
						   (1 - frac) * tuning.ill[i].lsc[1][c][k]);
			tbl[c][k / RKISP1_CIF_ISP_LSC_SAMPLES_MAX][k % RKISP1_CIF_ISP_LSC_SAMPLES_MAX] =
				(uint16_t)lround(v);
		}
	for (int i = 0; i < LSC_SECTORS; i++) {
		lsc.x_size_tbl[i] = tuning.sx[i];
		lsc.y_size_tbl[i] = tuning.sy[i];
		lsc.x_grad_tbl[i] = (uint16_t)lround(32768.0 / tuning.sx[i]);
		lsc.y_grad_tbl[i] = (uint16_t)lround(32768.0 / tuning.sy[i]);
	}
	lsc.config_width = tuning.w;
	lsc.config_height = tuning.h;

	/* only send what moved noticeably: the tables are rewritten in the ISP's interrupt */
	for (int k = 0; k < 9; k++) {
		int d = abs(ctk_value(ctk.coeff[k / 3][k % 3]) -
			    ctk_value(ctk_cur.coeff[k / 3][k % 3]));

		if (d > step)
			step = d;
	}
	if (!tune_started || step >= CTK_MIN_STEP) {
		ctk_cur = ctk;
		ctk_dirty = 1;
	}
	step = 0;
	for (int c = 0; c < 4 && step < LSC_MIN_STEP; c++) {
		uint16_t (*a)[RKISP1_CIF_ISP_LSC_SAMPLES_MAX] = tbl[c];
		uint16_t (*b)[RKISP1_CIF_ISP_LSC_SAMPLES_MAX] =
			c == 0 ? lsc_cur.r_data_tbl : c == 1 ? lsc_cur.gr_data_tbl :
			c == 2 ? lsc_cur.gb_data_tbl : lsc_cur.b_data_tbl;

		for (int k = 0; k < LSC_SAMPLES; k++) {
			int d = abs((int)a[k / RKISP1_CIF_ISP_LSC_SAMPLES_MAX][k % RKISP1_CIF_ISP_LSC_SAMPLES_MAX] -
				    (int)b[k / RKISP1_CIF_ISP_LSC_SAMPLES_MAX][k % RKISP1_CIF_ISP_LSC_SAMPLES_MAX]);

			if (d > step)
				step = d;
		}
	}
	if (!tune_started || step >= LSC_MIN_STEP) {
		lsc_cur = lsc;
		lsc_dirty = 1;
	}
	tune_started = 1;
	tune_light = tuning.ill[best].name;
	tune_light_w = w[best] / sum;
}

/* ---------------------------------------------------------------- noise reduction and sharpening */

/*
 * Two ISP blocks. DPF, the denoising pre-filter, is a bilateral filter on the raw Bayer data
 * after the colour gains and the lens shading; FLT works inside the demosaicing and reduces noise
 * (where the local gradient is small) or sharpens (where it is large).
 *
 * DPF settings come from the camera module's calibration (the dpf lines of the tuning file) and
 * are converted as Rockchip's camera engine does (camera_engine_rkisp,
 * rkisp/ia-engine/aaa/adpf/source/adpf.c): noise level curve = calibration value >> 2; spatial
 * weights 16 * exp(-r^2 / (2 sigma^2)), rounded; strength min(2, sqrt(gradient * gain) + offset),
 * programmed as its inverse 64 / strength and recomputed when the gain moves by more than 0.15;
 * colour gain and lens shading compensation, 13x9 red/blue kernel, all four colour channels.
 * Without the calibration the DPF stays off.
 *
 * FLT levels 0-10 index Rockchip's register tables (cam_ia10_isp_flt_config in
 * rkisp/ia-engine/cam_ia_api/cam_ia10_engine_isp_modules.cpp; libcamera's
 * src/ipa/rkisp1/algorithms/filter.cpp carries the same values with two small differences). The
 * levels follow the sensor gain like Rockchip's calibration for the IMX317 sensor
 * (iqfiles/imx317-preisp_HJM5040A31700A_HJM5040A31700A.xml, FilterSetting "normal": gains
 * 1 2 4 6 8, the nearest point counts). That file gives the levels one-based and the engine
 * subtracts one; its denoise entry for gains 1 and 2 is 0, which the engine turns into an invalid
 * level, so level 0 is used there.
 */
/* r^2 of the six spatial weight positions (adpf.c fSpatialRadiusSqrG / fSpatialRadiusSqrRB) */
static const double dpf_r2_g[SPATIAL_POINTS] = { 2, 4, 9, 16, 19, 32 };
static const double dpf_r2_rb[SPATIAL_POINTS] = { 4, 8, 16, 20, 38, 52 };

/* Rockchip's FLT tables by denoise level (thresholds, chroma modes, green stage 1) ... */
static const uint16_t flt_th_sh0[11] = { 0, 18, 26, 36, 41, 75, 90, 120, 170, 250, 1023 };
static const uint16_t flt_th_sh1[11] = { 0, 33, 44, 51, 67, 100, 120, 150, 200, 300, 1023 };
static const uint16_t flt_th_bl0[11] = { 0, 8, 13, 23, 26, 50, 60, 80, 140, 180, 1023 };
static const uint16_t flt_th_bl1[11] = { 0, 2, 5, 10, 15, 20, 26, 51, 100, 150, 1023 };
static const uint8_t flt_stage1[11] = { 6, 6, 4, 2, 3, 3, 2, 2, 2, 2, 2 };
/* ... and by sharpening level (factors) */
static const uint8_t flt_fac_sh0[11] = { 4, 7, 10, 12, 16, 20, 26, 30, 36, 42, 48 };
static const uint8_t flt_fac_sh1[11] = { 4, 8, 12, 16, 22, 27, 32, 38, 44, 48, 63 };
static const uint8_t flt_fac_mid[11] = { 4, 6, 8, 10, 12, 16, 19, 23, 29, 34, 40 };
static const uint8_t flt_fac_bl0[11] = { 2, 2, 4, 6, 8, 10, 12, 16, 21, 26, 36 };
static const uint8_t flt_fac_bl1[11] = { 0, 0, 0, 2, 4, 4, 6, 8, 13, 20, 32 };

/* levels against sensor gain (zero-based, see above) */
static const double flt_curve_gain[] = { 1, 2, 4, 6, 8 };
static const int flt_curve_d[] = { 0, 0, 0, 1, 1 };
static const int flt_curve_s[] = { 7, 7, 5, 4, 4 };
#define FLT_CURVE_POINTS (int)(sizeof(flt_curve_gain) / sizeof(flt_curve_gain[0]))

static void build_flt(struct rkisp1_cif_isp_flt_config *f, int d, int s)
{
	memset(f, 0, sizeof(*f));
	f->mode = 1;					/* dynamic noise reduction and sharpening */
	f->lum_weight = 0x00032040;
	f->thresh_sh0 = flt_th_sh0[d];
	f->thresh_sh1 = flt_th_sh1[d];
	f->thresh_bl0 = flt_th_bl0[d];
	f->thresh_bl1 = flt_th_bl1[d];
	f->chr_h_mode = d ? 3 : 0;
	f->chr_v_mode = d ? 3 : 1;
	f->grn_stage1 = flt_stage1[d];
	if (d == 9)
		f->grn_stage1 = s > 3 ? 2 : 1;
	if (d == 10)
		f->grn_stage1 = s > 5 ? 2 : s > 3 ? 1 : 0;
	f->fac_sh0 = flt_fac_sh0[s];
	f->fac_sh1 = flt_fac_sh1[s];
	f->fac_mid = flt_fac_mid[s];
	f->fac_bl0 = flt_fac_bl0[s];
	f->fac_bl1 = flt_fac_bl1[s];
	if (s == 8 || s == 9) {
		f->thresh_sh0 = 0x13;
		if (f->thresh_sh1 > 0x8a)
			f->thresh_sh1 = 0x8a;
	}
	if (d > 7) {
		if (s > 7) {
			f->fac_bl0 >>= 1;
			f->fac_bl1 >>= 2;
		} else if (s > 4) {
			f->fac_bl0 = (f->fac_bl0 * 3) >> 2;
			f->fac_bl1 >>= 2;
		}
	}
}

/* Rockchip's UtlFloatToFix_U0800: round to an 8-bit integer */
static uint8_t to_u8(double v)
{
	return v <= 0 ? 0 : v >= 255 ? 255 : (uint8_t)(v + 0.5);
}

static void setup_nr(void)
{
	flt_on = !no_flt;
	dpf_on = tune_on && dpf_tune.have == 3 && !no_dpf;
	if (tune_on && dpf_tune.have != 3)
		logmsg("camera tuning has no noise reduction profile: DPF off");
	if (!dpf_on)
		return;
	memset(&dpf_cfg, 0, sizeof(dpf_cfg));
	dpf_cfg.gain.mode = no_lsc ? RKISP1_CIF_ISP_DPF_GAIN_USAGE_AWB_GAINS :
				     RKISP1_CIF_ISP_DPF_GAIN_USAGE_AWB_LSC_GAINS;
	dpf_cfg.gain.nf_r_gain = dpf_cfg.gain.nf_b_gain = 256;
	dpf_cfg.gain.nf_gr_gain = dpf_cfg.gain.nf_gb_gain = 256;
	for (int i = 0; i < SPATIAL_POINTS; i++) {
		double sg = dpf_tune.sigma_g * dpf_tune.sigma_g;
		double srb = dpf_tune.sigma_rb * dpf_tune.sigma_rb;

		dpf_cfg.g_flt.spatial_coeff[i] = to_u8(fmin(16.0, 16.0 * exp(-dpf_r2_g[i] / (2 * sg))));
		dpf_cfg.rb_flt.spatial_coeff[i] = to_u8(fmin(16.0, 16.0 * exp(-dpf_r2_rb[i] / (2 * srb))));
	}
	dpf_cfg.g_flt.gr_enable = dpf_cfg.g_flt.gb_enable = 1;
	dpf_cfg.rb_flt.fltsize = RKISP1_CIF_ISP_DPF_RB_FILTERSIZE_13x9;
	dpf_cfg.rb_flt.r_enable = dpf_cfg.rb_flt.b_enable = 1;
	for (int i = 0; i < NLL_POINTS; i++)
		dpf_cfg.nll.coeff[i] = dpf_tune.nll[i] >> 2;
	dpf_cfg.nll.scale_mode = dpf_tune.log_scale ? RKISP1_CIF_ISP_NLL_SCALE_LOGARITHMIC :
						      RKISP1_CIF_ISP_NLL_SCALE_LINEAR;
	logmsg("noise reduction pre-filter on: spatial weights green %u %u %u %u %u %u, red/blue %u %u %u %u %u %u",
	       dpf_cfg.g_flt.spatial_coeff[0], dpf_cfg.g_flt.spatial_coeff[1],
	       dpf_cfg.g_flt.spatial_coeff[2], dpf_cfg.g_flt.spatial_coeff[3],
	       dpf_cfg.g_flt.spatial_coeff[4], dpf_cfg.g_flt.spatial_coeff[5],
	       dpf_cfg.rb_flt.spatial_coeff[0], dpf_cfg.rb_flt.spatial_coeff[1],
	       dpf_cfg.rb_flt.spatial_coeff[2], dpf_cfg.rb_flt.spatial_coeff[3],
	       dpf_cfg.rb_flt.spatial_coeff[4], dpf_cfg.rb_flt.spatial_coeff[5]);
}

/* the curve point nearest to the gain, as adpf.c AdpfCalculateDenoiseLevel picks it */
static int flt_point(double gain)
{
	int n = 0;

	if (gain < flt_curve_gain[0])
		gain = flt_curve_gain[0];
	if (gain > flt_curve_gain[FLT_CURVE_POINTS - 1])
		gain = flt_curve_gain[FLT_CURVE_POINTS - 1];
	while (n < FLT_CURVE_POINTS && gain >= flt_curve_gain[n])
		n++;
	n--;
	if (n == FLT_CURVE_POINTS - 1)
		n--;
	return fabs(flt_curve_gain[n] - gain) < fabs(flt_curve_gain[n + 1] - gain) ? n : n + 1;
}

static void update_nr(const struct state *s)
{
	double gain = s->again / GAIN_UNIT;

	if (dpf_on && (dpf_gain < 0 || fabs(gain - dpf_gain) > 0.15)) {
		double st = fmin(2.0, sqrt(dpf_tune.gradient * gain) + dpf_tune.offset);
		struct rkisp1_cif_isp_dpf_strength_config n;

		if (st <= 0.251) {
			n.r = n.b = 0x7f;
			n.g = 0xff;
		} else {
			n.r = n.g = n.b = to_u8(64.0 / st);
		}
		if (dpf_gain < 0 || memcmp(&n, &dpf_str, sizeof(n)))
			dpf_str_dirty = 1;
		dpf_str = n;
		dpf_gain = gain;
	}
	if (flt_on) {
		int p = flt_point(gain);
		int d = flt_fix_d >= 0 ? flt_fix_d : flt_curve_d[p];
		int sh = flt_fix_s >= 0 ? flt_fix_s : flt_curve_s[p];

		if (d != flt_d || sh != flt_s) {
			build_flt(&flt_cur, d, sh);
			flt_d = d;
			flt_s = sh;
			flt_dirty = 1;
		}
	}
}

/* the next parameter buffer carries every table again (a new stream) */
static void mark_dirty(void)
{
	ctk_dirty = lsc_dirty = tune_on;
	dpf_dirty = dpf_str_dirty = dpf_on;
	flt_dirty = flt_on;
}

/* a parameter buffer with the tables was queued */
static void clear_dirty(void)
{
	ctk_dirty = lsc_dirty = dpf_dirty = dpf_str_dirty = flt_dirty = 0;
}

static int now_ms(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (int)(t.tv_sec * 1000 + t.tv_nsec / 1000000);
}

/* MMA8452 accelerometer on I2C4, address 0x1d (device tree) */
#define ACCEL_DIR "/sys/devices/platform/ff160000.i2c/i2c-4/4-001d"
#define MOUNT_LIMIT_G 0.5	/* |Z| needed before the mounting counts as known */
#define MOUNT_SAMPLES 3		/* consecutive readings, 0.5 s apart */

static char accel_z_path[320];
static double accel_scale;

static int read_number(const char *path, double *v)
{
	FILE *f = fopen(path, "re");
	int ok;

	if (!f)
		return -1;
	ok = fscanf(f, "%lf", v) == 1;
	fclose(f);
	return ok ? 0 : -1;
}

static int find_accel(void)
{
	DIR *d = opendir(ACCEL_DIR);
	struct dirent *e;
	char path[320];
	int ret = -1;

	if (!d)
		return -1;
	while ((e = readdir(d))) {
		if (strncmp(e->d_name, "iio:device", 10))
			continue;
		snprintf(accel_z_path, sizeof(accel_z_path), ACCEL_DIR "/%s/in_accel_z_raw", e->d_name);
		snprintf(path, sizeof(path), ACCEL_DIR "/%s/in_accel_scale", e->d_name);
		ret = read_number(path, &accel_scale);
		break;
	}
	closedir(d);
	if (ret)
		accel_z_path[0] = 0;
	return ret;
}

static void get_prop(const char *name, char *v, size_t len)
{
	v[0] = 0;
#ifdef __ANDROID__
	{
		char buf[PROP_VALUE_MAX] = "";

		__system_property_get(name, buf);
		snprintf(v, len, "%s", buf);
	}
#endif
}

static void set_prop(const char *name, const char *v)
{
#ifdef __ANDROID__
	__system_property_set(name, v);
#endif
}

/*
 * LED ring: SN3731 (the IS31FL3731's register map) on I2C1 at 0x74, powered through GPIO7_B1
 * (device tree). The ring has 24 RGB LEDs on 72 of the chip's 144 channels. LED_CHANNELS lists
 * the PWM register of each LED's red, green and blue channel, in ring order; it is the table the
 * stock kernel's driver (led_sn3731, /dev/leds_3731) used to place the stock app's RGB bytes
 * (decoded 2026-12-03 from the stock kernel image). Frame 0 holds the colour; lighting and
 * darkening the ring is then only the shutdown register.
 *
 * LED_WHITE: neutral white as seen by eye on this unit (with equal levels the ring looks green,
 * at 255/150/210 orange-pink). The current per LED is fixed on the board and the chip lights its
 * nine rows in turn, so this is close to the brightest the ring gets.
 */
#define LED_I2C "/dev/i2c-1"
#define LED_ADDR 0x74
#define LED_OFF_MS 1500		/* dark this long after the last frame */

static const uint8_t LED_CHANNELS[24][3] = {
	{ 0x26, 0x36, 0x46 }, { 0x27, 0x37, 0x47 }, { 0x28, 0x38, 0x48 }, { 0x29, 0x39, 0x49 },
	{ 0x2a, 0x3a, 0x4a }, { 0x2b, 0x3b, 0x4b }, { 0xa4, 0x94, 0x84 }, { 0xa5, 0x95, 0x85 },
	{ 0xa6, 0x96, 0x86 }, { 0xa7, 0x97, 0x87 }, { 0xa8, 0x98, 0x88 }, { 0xa9, 0x99, 0x89 },
	{ 0x2e, 0x3e, 0x4e }, { 0x2f, 0x3f, 0x4f }, { 0x30, 0x40, 0x50 }, { 0x31, 0x41, 0x51 },
	{ 0x32, 0x42, 0x52 }, { 0x33, 0x43, 0x53 }, { 0xac, 0x9c, 0x8c }, { 0xad, 0x9d, 0x8d },
	{ 0xae, 0x9e, 0x8e }, { 0xaf, 0x9f, 0x8f }, { 0xb0, 0xa0, 0x90 }, { 0xb1, 0xa1, 0x91 },
};
static const uint8_t LED_WHITE[3] = { 230, 200, 255 };

/*
 * Frames (the chip's pages 0-7 hold frames 1-8): frame 1 is the camera light, frames 3 and 4
 * (white, dark) are the boot pulse. Modes, from the IS31FL3731 datasheet (Lumissil, Rev. G,
 * function registers 00h-0Ah):
 *   camera: picture mode (00h = 0) showing frame 1 (01h = 0), no breathing (09h = 0).
 *   boot:   auto frame play (00h MODE 01) from frame 3 (FS 010) over 2 frames (02h FNS 010),
 *           endless (CNS 000), with breathing at each frame change (09h B_EN): the ring fades
 *           in over 26 ms x 2^4 = 416 ms (08h FIT 4), stays for 11 ms x 45 = 495 ms (03h), fades
 *           out over 416 ms (FOT 4) and stays dark as long. The chip runs this by itself.
 *   dark:   software shutdown (0Ah = 0).
 */
enum { LED_DARK, LED_CAMERA, LED_BOOT };

static int led_fd = -1, led_mode = -1;

static int led_write(const uint8_t *buf, size_t n)
{
	return write(led_fd, buf, n) == (ssize_t)n ? 0 : -1;
}

static int led_reg(uint8_t reg, uint8_t val)
{
	uint8_t b[2] = { reg, val };

	return led_write(b, 2);
}

/* one frame: every LED enabled, no blinking, the ring in one colour (NULL: dark) */
static int led_frame(uint8_t page, const uint8_t *rgb)
{
	uint8_t buf[1 + 144];
	int i, c;

	if (led_reg(0xfd, page))
		return -1;
	/* register address increments with each byte: LED enable, blink, PWM */
	buf[0] = 0x00;
	memset(buf + 1, 0xff, 18);
	if (led_write(buf, 19))
		return -1;
	buf[0] = 0x12;
	memset(buf + 1, 0x00, 18);
	if (led_write(buf, 19))
		return -1;
	buf[0] = 0x24;
	memset(buf + 1, 0, 144);
	for (i = 0; rgb && i < 24; i++)
		for (c = 0; c < 3; c++)
			buf[1 + LED_CHANNELS[i][c] - 0x24] = rgb[c];
	return led_write(buf, 145);
}

/* the function page stays selected after led_init */
static void led_set(int mode)
{
	int r;

	if (led_fd < 0 || mode == led_mode)
		return;
	r = led_reg(0x0a, 0);
	if (mode == LED_CAMERA)
		r |= led_reg(0x09, 0x00) | led_reg(0x05, 0x00) | led_reg(0x00, 0x00) |
		     led_reg(0x01, 0x00) | led_reg(0x0a, 1);
	else if (mode == LED_BOOT)
		r |= led_reg(0x02, 0x02) | led_reg(0x03, 45) | led_reg(0x08, 0x44) |
		     led_reg(0x09, 0x10) | led_reg(0x05, 0x00) | led_reg(0x00, 0x0a) | led_reg(0x0a, 1);
	if (!r)
		led_mode = mode;
}

static int boot_completed(void)
{
	static int done;
	char v[16];

	if (!done) {
		get_prop("sys.boot_completed", v, sizeof(v));
		done = !strcmp(v, "1");
	}
	return done;
}

static void led_init(void)
{
	led_fd = open(LED_I2C, O_RDWR | O_CLOEXEC);
	if (led_fd < 0 || ioctl(led_fd, I2C_SLAVE, LED_ADDR) < 0)
		goto fail;
	/* function page: software shutdown while the frames are written, no audio modulation */
	if (led_reg(0xfd, 0x0b) || led_reg(0x0a, 0) || led_reg(0x06, 0))
		goto fail;
	if (led_frame(0, LED_WHITE) || led_frame(2, LED_WHITE) || led_frame(3, NULL) ||
	    led_reg(0xfd, 0x0b))
		goto fail;
	led_set(boot_completed() ? LED_DARK : LED_BOOT);
	logmsg("LED ring ready (%s; lit while the camera streams)",
	       led_mode == LED_BOOT ? "pulsing until the boot completes" : "dark");
	return;
fail:
	logmsg("no LED ring at " LED_I2C " 0x%02x: %s", LED_ADDR, strerror(errno));
	if (led_fd >= 0)
		close(led_fd);
	led_fd = -1;
}

/* called every 0.5 s or so; publishes vendor.hello.camera.inverted when the mounting changes */
static void update_mount(void)
{
	static int inverted = -1, n_up, n_inv;
	char mode[32];
	int want = inverted;
	double raw, g;

	get_prop("persist.vendor.hello.camera.mount", mode, sizeof(mode));
	if (!strcmp(mode, "upright")) {
		want = 0;
	} else if (!strcmp(mode, "inverted")) {
		want = 1;
	} else if (accel_z_path[0] && !read_number(accel_z_path, &raw)) {
		g = raw * accel_scale / 9.80665;
		n_inv = g > MOUNT_LIMIT_G ? n_inv + 1 : 0;
		n_up = g < -MOUNT_LIMIT_G ? n_up + 1 : 0;
		if (n_inv >= MOUNT_SAMPLES)
			want = 1;
		else if (n_up >= MOUNT_SAMPLES)
			want = 0;
	}
	if (want < 0 || want == inverted)
		return;
	inverted = want;
	set_prop("vendor.hello.camera.inverted", inverted ? "1" : "0");
	logmsg("camera mounted %s (%s)", inverted ? "upside down: picture turned by 180 degrees" :
		"upright", mode[0] && strcmp(mode, "auto") ? "persist.vendor.hello.camera.mount" :
		"accelerometer");
}

int main(int argc, char **argv)
{
	struct mbuf sb[NB_STATS], pb[NB_PARAMS];
	const struct entity *stats, *params, *sen;
	struct state s = { .r_gain = 1.8, .b_gain = 1.6, .exposure = 1000, .again = 4 * GAIN_UNIT };
	int once = 0, mfd, sfd, pfd, cfd, next_param = 0, last_log = 0, last_mount = 0;
	int last_frame = -LED_OFF_MS;
	uint32_t w = 1920, h = 1080;
	const char *tuning_file = TUNING_FILE;

	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "-v"))
			verbose = 1;
		else if (!strcmp(argv[i], "-1"))
			once = 1;
		else if (!strcmp(argv[i], "-t") && i + 1 < argc)
			tuning_file = argv[++i];
		else if (!strcmp(argv[i], "-n") && i + 1 < argc && !strcmp(argv[i + 1], "ccm"))
			no_ccm = ++i;
		else if (!strcmp(argv[i], "-n") && i + 1 < argc && !strcmp(argv[i + 1], "lsc"))
			no_lsc = ++i;
		else if (!strcmp(argv[i], "-n") && i + 1 < argc && !strcmp(argv[i + 1], "dpf"))
			no_dpf = ++i;
		else if (!strcmp(argv[i], "-n") && i + 1 < argc && !strcmp(argv[i + 1], "flt"))
			no_flt = ++i;
		else if (!strcmp(argv[i], "-F") && i + 1 < argc &&
			 sscanf(argv[i + 1], "%d:%d", &flt_fix_d, &flt_fix_s) == 2 &&
			 flt_fix_d >= 0 && flt_fix_d <= 10 && flt_fix_s >= 0 && flt_fix_s <= 10)
			i++;
		else {
			fprintf(stderr, "Usage: hello-camerad [-v] [-1] [-t <tuning file>] [-n ccm|lsc|dpf|flt]... [-F <denoise>:<sharpening>]\n");
			return 2;
		}
	}

	/* first, so the ring pulses while Android boots */
	if (!once)
		led_init();

	/* the ISP driver may still be probing at boot */
	for (int i = 0; (mfd = open_media()) < 0; i++) {
		if (i == 60) {
			logmsg("no rkisp1 media device");
			return 1;
		}
		sleep(1);
	}
	load_entities(mfd);
	if (configure_pipeline(&w, &h))
		return 1;
	if (once)
		return 0;

	stats = find_entity("rkisp1_stats");
	params = find_entity("rkisp1_params");
	sen = find_sensor();
	if (!stats || !params || !sen)
		return 1;
	sfd = setup_meta(stats->dev, V4L2_BUF_TYPE_META_CAPTURE, V4L2_META_FMT_RK_ISP1_STAT_3A, sb,
			 NB_STATS);
	pfd = setup_meta(params->dev, V4L2_BUF_TYPE_META_OUTPUT, V4L2_META_FMT_RK_ISP1_PARAMS, pb,
			 NB_PARAMS);
	cfd = open(sen->dev, O_RDWR | O_CLOEXEC);
	if (sfd < 0 || pfd < 0 || cfd < 0)
		return 1;
	if (get_ctrl_range(cfd, V4L2_CID_EXPOSURE, &s.exp_min, &s.exp_max) ||
	    get_ctrl_range(cfd, V4L2_CID_ANALOGUE_GAIN, &s.gain_min, &s.gain_max))
		return 1;

	tune_on = !load_tuning(tuning_file, w, h);
	update_tuning(&s);
	setup_nr();
	update_nr(&s);

	for (int i = 0; i < NB_STATS; i++)
		qbuf(sfd, V4L2_BUF_TYPE_META_CAPTURE, i, 0);
	/* one parameter buffer waits in the queue, so a new stream starts from the last settings */
	fill_params(pb[0].p, &s, w, h);
	if (!qbuf(pfd, V4L2_BUF_TYPE_META_OUTPUT, 0, sizeof(struct rkisp1_params_cfg)))
		clear_dirty();
	next_param = 1;
	{
		enum v4l2_buf_type t = V4L2_BUF_TYPE_META_CAPTURE;

		ioctl(sfd, VIDIOC_STREAMON, &t);
		t = V4L2_BUF_TYPE_META_OUTPUT;
		ioctl(pfd, VIDIOC_STREAMON, &t);
	}
	set_ctrl(cfd, V4L2_CID_EXPOSURE, (int32_t)s.exposure);
	set_ctrl(cfd, V4L2_CID_ANALOGUE_GAIN, (int32_t)s.again);
	logmsg("running: %ux%u, exposure %d-%d lines, gain %d-%d", w, h, s.exp_min, s.exp_max,
	       s.gain_min, s.gain_max);
	if (find_accel())
		logmsg("no accelerometer at " ACCEL_DIR "; mounting only from persist.vendor.hello.camera.mount");
	for (;;) {
		struct pollfd pf = { .fd = sfd, .events = POLLIN };
		const struct rkisp1_stat_buffer *st;
		int idx, ae_changed;

		if (now_ms() - last_mount >= 500) {
			update_mount();
			last_mount = now_ms();
		}
		led_set(now_ms() - last_frame < LED_OFF_MS ? LED_CAMERA :
			boot_completed() ? LED_DARK : LED_BOOT);
		if (poll(&pf, 1, 1000) <= 0)
			continue;
		idx = dqbuf(sfd, V4L2_BUF_TYPE_META_CAPTURE);
		if (idx < 0)
			continue;
		st = sb[idx].p;
		s.frames++;
		/* a new stream: send every table again with the next settings */
		if (now_ms() - last_frame > 1000)
			mark_dirty();
		last_frame = now_ms();

		/* act on every second frame: sensor settings take a frame or two to show */
		if (s.frames % 2 == 0) {
			if (st->meas_type & RKISP1_CIF_ISP_STAT_AWB)
				run_awb(&s, &st->params.awb.awb_mean[0]);
			ae_changed = (st->meas_type & RKISP1_CIF_ISP_STAT_AUTOEXP) ?
					     run_ae(&s, &st->params.ae) : 0;
			if (ae_changed) {
				set_ctrl(cfd, V4L2_CID_EXPOSURE, (int32_t)s.exposure);
				set_ctrl(cfd, V4L2_CID_ANALOGUE_GAIN, (int32_t)s.again);
			}
			update_tuning(&s);
			update_nr(&s);

			/* reclaim finished parameter buffers, then queue the new settings */
			while (dqbuf(pfd, V4L2_BUF_TYPE_META_OUTPUT) >= 0)
				;
			fill_params(pb[next_param].p, &s, w, h);
			if (!qbuf(pfd, V4L2_BUF_TYPE_META_OUTPUT, next_param,
				  sizeof(struct rkisp1_params_cfg))) {
				next_param = (next_param + 1) % NB_PARAMS;
				clear_dirty();
			}

			if (verbose || now_ms() - last_log > 10000) {
				const struct rkisp1_cif_isp_awb_meas *m = &st->params.awb.awb_mean[0];

				unsigned ae = 0;

				for (int i = 0; i < RKISP1_CIF_ISP_AE_MEAN_MAX_V10; i++)
					ae += st->params.ae.exp_mean[i];
				logmsg("frame %u: AE %u, AWB Y %u Cb %u Cr %u (n %u) -> gains R %.2f B %.2f, exposure %.0f gain %.2fx, light %s %.0f%% shading %.0f%%, DPF %u, filter %d/%d",
				       s.frames, ae / RKISP1_CIF_ISP_AE_MEAN_MAX_V10, m->mean_y_or_g,
				       m->mean_cb_or_b, m->mean_cr_or_r, m->cnt,
				       s.r_gain, s.b_gain, s.exposure, s.again / GAIN_UNIT,
				       tune_light, 100 * tune_light_w, tune_on ? tune_vig : 0,
				       dpf_on ? dpf_str.g : 0, flt_on ? flt_d : -1, flt_on ? flt_s : -1);
				last_log = now_ms();
			}
		}
		qbuf(sfd, V4L2_BUF_TYPE_META_CAPTURE, idx, 0);
	}
}

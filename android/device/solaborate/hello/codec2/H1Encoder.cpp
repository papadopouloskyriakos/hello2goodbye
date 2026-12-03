// SPDX-License-Identifier: Apache-2.0
//
// The V4L2 sequence is the one scripts/h264enc-test verified on the HELLO (2026-12-03): coded
// format first, then NV12 input, MMAP buffers on both queues, and per frame a media request that
// carries the encode parameters and the QP.
//
// DMA-BUF input (zero copy) follows AOSP's external/v4l2_codec2 (V4L2Encoder::enqueueInputBuffer):
// two-plane NV12M, the same DMA-BUF on both planes, each plane's position in it as data_offset,
// bytesused = data_offset + plane size. The kernel driver (hantro_h1_h264_enc.c,
// hantro_h1_h264_enc_set_buffers) adds data_offset to each plane's address; the row length it
// programs is the macroblock-aligned width, whatever the buffer's stride.

#define LOG_TAG "HelloH1Encoder"

#include "H1Encoder.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/media.h>
#include <poll.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <time.h>
#include <unistd.h>

#include <log/log.h>

#include <fstream>
#include <vector>

#include "h1_h264_uapi.h"

namespace hello {

namespace {

constexpr int kFrameTimeoutMs = 1000;

double nowMs() {
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

int xioctl(int fd, unsigned long request, void* arg) {
    int r;
    do {
        r = ioctl(fd, request, arg);
    } while (r < 0 && errno == EINTR);
    return r;
}

bool offersFormat(int fd, uint32_t type, uint32_t pixelformat) {
    v4l2_fmtdesc f = {};
    f.type = type;
    for (f.index = 0; xioctl(fd, VIDIOC_ENUM_FMT, &f) == 0; f.index++) {
        if (f.pixelformat == pixelformat) return true;
    }
    return false;
}

}  // namespace

H1Encoder::~H1Encoder() {
    close();
}

bool H1Encoder::fail(const std::string& what) {
    mError = what + (errno ? std::string(": ") + strerror(errno) : std::string());
    ALOGE("%s", mError.c_str());
    return false;
}

// The encoder's video node is the one whose sysfs name ends in "vpu-enc" (on the HELLO
// "rockchip,rk3288-vpu-enc", /dev/video4) and that turns NV12 into H.264 slices. Looking at the
// name first avoids opening the camera's nodes. The media device is the one whose topology lists
// that node.
bool H1Encoder::findDevices() {
    std::vector<std::string> candidates;
    if (DIR* d = opendir("/sys/class/video4linux")) {
        while (dirent* e = readdir(d)) {
            if (strncmp(e->d_name, "video", 5) != 0) continue;
            std::ifstream f(std::string("/sys/class/video4linux/") + e->d_name + "/name");
            std::string name;
            std::getline(f, name);
            if (name.size() >= 7 && name.compare(name.size() - 7, 7, "vpu-enc") == 0) {
                candidates.push_back(std::string("/dev/") + e->d_name);
            }
        }
        closedir(d);
    }
    for (const std::string& path : candidates) {
        int fd = ::open(path.c_str(), O_RDWR | O_CLOEXEC);
        if (fd < 0) continue;
        if (offersFormat(fd, V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE, V4L2_PIX_FMT_H264_SLICE) &&
            offersFormat(fd, V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE, V4L2_PIX_FMT_NV12)) {
            mVideoFd = fd;
            mVideoPath = path;
            break;
        }
        ::close(fd);
    }
    if (mVideoFd < 0) {
        errno = 0;
        return fail("no H.264 encoder video node (kernel without the H1 H.264 patches?)");
    }

    struct stat st;
    if (fstat(mVideoFd, &st)) return fail("fstat " + mVideoPath);
    for (int i = 0; i < 16 && mMediaFd < 0; i++) {
        std::string path = "/dev/media" + std::to_string(i);
        int fd = ::open(path.c_str(), O_RDWR | O_CLOEXEC);
        if (fd < 0) continue;
        media_v2_topology t = {};
        if (xioctl(fd, MEDIA_IOC_G_TOPOLOGY, &t) == 0 && t.num_interfaces) {
            std::vector<media_v2_interface> ifs(t.num_interfaces);
            t.ptr_interfaces = reinterpret_cast<uintptr_t>(ifs.data());
            t.ptr_entities = t.ptr_pads = t.ptr_links = 0;
            if (xioctl(fd, MEDIA_IOC_G_TOPOLOGY, &t) == 0) {
                for (uint32_t j = 0; j < t.num_interfaces && j < ifs.size(); j++) {
                    if (ifs[j].devnode.major == major(st.st_rdev) &&
                        ifs[j].devnode.minor == minor(st.st_rdev)) {
                        mMediaFd = fd;
                        mMediaPath = path;
                        break;
                    }
                }
            }
        }
        if (mMediaFd < 0) ::close(fd);
    }
    if (mMediaFd < 0) {
        errno = 0;
        return fail("no media device for " + mVideoPath);
    }
    return true;
}

bool H1Encoder::open(const Params& params) {
    close();
    mError.clear();
    mParams = params;
    if (!findDevices()) {
        close();
        return false;
    }

    // coded format first: the raw formats on offer depend on it
    v4l2_format cf = {};
    cf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    cf.fmt.pix_mp.pixelformat = V4L2_PIX_FMT_H264_SLICE;
    cf.fmt.pix_mp.width = params.width;
    cf.fmt.pix_mp.height = params.height;
    cf.fmt.pix_mp.num_planes = 1;
    if (xioctl(mVideoFd, VIDIOC_S_FMT, &cf)) return fail("S_FMT coded"), close(), false;

    const uint32_t rawFormat = params.dmabufInput ? V4L2_PIX_FMT_NV12M : V4L2_PIX_FMT_NV12;
    const uint32_t rawPlanes = params.dmabufInput ? 2 : 1;
    v4l2_format of = {};
    of.type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
    of.fmt.pix_mp.pixelformat = rawFormat;
    of.fmt.pix_mp.width = params.width;
    of.fmt.pix_mp.height = params.height;
    of.fmt.pix_mp.num_planes = rawPlanes;
    if (xioctl(mVideoFd, VIDIOC_S_FMT, &of)) return fail("S_FMT raw"), close(), false;
    if (of.fmt.pix_mp.pixelformat != rawFormat || of.fmt.pix_mp.num_planes != rawPlanes ||
        of.fmt.pix_mp.width < params.width || of.fmt.pix_mp.height < params.height) {
        errno = 0;
        fail("driver changed the raw format to " + std::to_string(of.fmt.pix_mp.width) + "x" +
             std::to_string(of.fmt.pix_mp.height));
        close();
        return false;
    }
    mStride = of.fmt.pix_mp.plane_fmt[0].bytesperline;
    mAlignedHeight = of.fmt.pix_mp.height;
    // The hardware's row length is the format width; a different bytesperline would mean this
    // class and the hardware disagree about where rows start.
    if (mStride != of.fmt.pix_mp.width ||
        (params.dmabufInput && of.fmt.pix_mp.plane_fmt[1].bytesperline != mStride)) {
        errno = 0;
        fail("raw rows of " + std::to_string(mStride) + " bytes for a width of " +
             std::to_string(of.fmt.pix_mp.width));
        close();
        return false;
    }
    mChromaOffset = size_t(mStride) * mAlignedHeight;
    mRawSize = of.fmt.pix_mp.plane_fmt[0].sizeimage;
    mChromaPlaneSize = params.dmabufInput ? of.fmt.pix_mp.plane_fmt[1].sizeimage : 0;

    for (int q = 0; q < 2; q++) {
        uint32_t type = q ? V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE : V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
        const bool imported = !q && params.dmabufInput;
        const uint32_t count = imported ? kInputSlots : kBuffers;
        v4l2_requestbuffers rb = {};
        rb.count = count;
        rb.type = type;
        rb.memory = imported ? V4L2_MEMORY_DMABUF : V4L2_MEMORY_MMAP;
        if (xioctl(mVideoFd, VIDIOC_REQBUFS, &rb) || rb.count < count) {
            fail("REQBUFS");
            close();
            return false;
        }
        for (int i = 0; i < kBuffers && !imported; i++) {
            v4l2_plane pl[1] = {};
            v4l2_buffer b = {};
            b.type = type;
            b.memory = V4L2_MEMORY_MMAP;
            b.index = i;
            b.m.planes = pl;
            b.length = 1;
            if (xioctl(mVideoFd, VIDIOC_QUERYBUF, &b)) return fail("QUERYBUF"), close(), false;
            void* m = mmap(nullptr, pl[0].length, PROT_READ | PROT_WRITE, MAP_SHARED, mVideoFd,
                           pl[0].m.mem_offset);
            if (m == MAP_FAILED) return fail("mmap"), close(), false;
            if (q) {
                mCoded[i] = m;
                mCodedLength[i] = pl[0].length;
            } else {
                mRaw[i] = m;
                mRawLength[i] = pl[0].length;
            }
        }
        if (xioctl(mVideoFd, VIDIOC_STREAMON, &type)) return fail("STREAMON"), close(), false;
    }
    if (!params.dmabufInput && mRawLength[0] < mChromaOffset + size_t(mStride) * mAlignedHeight / 2) {
        errno = 0;
        fail("raw buffer too small");
        close();
        return false;
    }
    mCodedCapacity = mCodedLength[0] < mCodedLength[1] ? mCodedLength[0] : mCodedLength[1];
    mIndex = 0;
    mFrameCount = 0;
    for (int i = 0; i < kInputSlots; i++) mSlotId[i] = mSlotUse[i] = 0;
    ALOGI("%s (%s): %ux%u, raw stride %u, %u rows, %s, coded buffer %zu bytes, %s",
          mVideoPath.c_str(), mMediaPath.c_str(), params.width, params.height, mStride,
          mAlignedHeight, params.dmabufInput ? "DMA-BUF input" : "copied input", mCodedCapacity,
          params.cabac ? "CABAC" : "CAVLC");
    return true;
}

void H1Encoder::close() {
    if (mVideoFd >= 0) {
        for (uint32_t type : {V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE, V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE}) {
            xioctl(mVideoFd, VIDIOC_STREAMOFF, &type);
        }
    }
    for (int i = 0; i < kBuffers; i++) {
        if (mRaw[i]) munmap(mRaw[i], mRawLength[i]);
        if (mCoded[i]) munmap(mCoded[i], mCodedLength[i]);
        mRaw[i] = mCoded[i] = nullptr;
        mRawLength[i] = mCodedLength[i] = 0;
    }
    if (mVideoFd >= 0) {
        // free the buffers before closing, so a reopen in the same process finds none
        for (uint32_t type : {V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE, V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE}) {
            v4l2_requestbuffers rb = {};
            rb.type = type;
            rb.memory = type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE && mParams.dmabufInput
                                ? V4L2_MEMORY_DMABUF
                                : V4L2_MEMORY_MMAP;
            xioctl(mVideoFd, VIDIOC_REQBUFS, &rb);
        }
        ::close(mVideoFd);
    }
    if (mMediaFd >= 0) ::close(mMediaFd);
    mVideoFd = mMediaFd = -1;
    mCodedCapacity = 0;
}

uint8_t* H1Encoder::luma() const {
    return static_cast<uint8_t*>(mRaw[mIndex]);
}

uint8_t* H1Encoder::chroma() const {
    return static_cast<uint8_t*>(mRaw[mIndex]) + mChromaOffset;
}

bool H1Encoder::fits(const DmabufFrame& in) const {
    return in.fd >= 0 && in.id && size_t(in.lumaOffset) + mRawSize <= in.size &&
           size_t(in.chromaOffset) + mChromaPlaneSize <= in.size;
}

// The slot that held this DMA-BUF before, else a free one, else the least recently used.
int H1Encoder::slotFor(uint64_t id) {
    int best = 0;
    for (int s = 0; s < kInputSlots; s++) {
        if (mSlotId[s] == id) return s;
        if (mSlotId[best] && (!mSlotId[s] || mSlotUse[s] < mSlotUse[best])) best = s;
    }
    mSlotId[best] = id;
    return best;
}

bool H1Encoder::encode(bool idr, int qp, uint16_t frameNum, uint16_t idrPicId,
                       const DmabufFrame* in, Frame* out) {
    if (mVideoFd < 0) {
        errno = 0;
        return fail("encoder not open");
    }
    if (mParams.dmabufInput != (in != nullptr) || (in && !fits(*in))) {
        errno = 0;
        return fail(in ? "DMA-BUF frame does not fit" : "no DMA-BUF frame");
    }
    const int i = mIndex;
    const int rawIndex = in ? slotFor(in->id) : i;
    if (in) mSlotUse[rawIndex] = mFrameCount + 1;
    const uint64_t ts = mFrameCount;  // microseconds; the kernel stores ts * 1000 ns
    mFrameCount++;
    mIndex = (mIndex + 1) % kBuffers;

    v4l2_ctrl_h264_encode_params prm = {};
    prm.pic_parameter_set_id = 0;
    prm.frame_num = idr ? 0 : frameNum;
    prm.cabac_init_idc = 0;
    prm.disable_deblocking_filter_idc = 0;
    prm.pic_init_qp_minus26 = mParams.picInitQp - 26;
    prm.chroma_qp_index_offset = mParams.chromaQpOffset;
    prm.flags = mParams.cabac ? V4L2_H264_ENCODE_FLAG_ENTROPY_CABAC : 0;
    if (idr) {
        prm.slice_type = V4L2_H264_SLICE_TYPE_I;
        prm.nalu_type = V4L2_H264_NAL_CODED_SLICE_IDR_PIC;
        prm.nal_reference_idc = 3;
        prm.idr_pic_id = idrPicId;
    } else {
        prm.slice_type = V4L2_H264_SLICE_TYPE_P;
        prm.nalu_type = V4L2_H264_NAL_CODED_SLICE_NON_IDR_PIC;
        prm.nal_reference_idc = 2;
        prm.reference_ts = (ts - 1) * 1000;  // the previous frame
    }
    v4l2_ctrl_h264_encode_rc rc = {};
    rc.qp = qp < 0 ? 0 : qp > 51 ? 51 : qp;
    rc.qp_min = 0;
    rc.qp_max = 51;

    int req = -1;
    if (xioctl(mMediaFd, MEDIA_IOC_REQUEST_ALLOC, &req)) return fail("REQUEST_ALLOC");

    v4l2_ext_control ctl[2] = {};
    ctl[0].id = V4L2_CID_STATELESS_H264_ENCODE_PARAMS;
    ctl[0].ptr = &prm;
    ctl[0].size = sizeof(prm);
    ctl[1].id = V4L2_CID_STATELESS_H264_ENCODE_RC;
    ctl[1].ptr = &rc;
    ctl[1].size = sizeof(rc);
    v4l2_ext_controls ctls = {};
    ctls.which = V4L2_CTRL_WHICH_REQUEST_VAL;
    ctls.request_fd = req;
    ctls.count = 2;
    ctls.controls = ctl;

    v4l2_plane opl[2] = {}, cpl[1] = {};
    v4l2_buffer ob = {}, cb = {};
    ob.type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
    ob.m.planes = opl;
    if (in) {
        ob.memory = V4L2_MEMORY_DMABUF;
        ob.index = rawIndex;
        ob.length = 2;
        opl[0].m.fd = in->fd;
        opl[0].length = in->size;
        opl[0].data_offset = in->lumaOffset;
        opl[0].bytesused = in->lumaOffset + mRawSize;
        opl[1].m.fd = in->fd;
        opl[1].length = in->size;
        opl[1].data_offset = in->chromaOffset;
        opl[1].bytesused = in->chromaOffset + mChromaPlaneSize;
    } else {
        ob.memory = V4L2_MEMORY_MMAP;
        ob.index = i;
        ob.length = 1;
        opl[0].bytesused = mRawSize;
    }
    ob.flags = V4L2_BUF_FLAG_REQUEST_FD;
    ob.request_fd = req;
    ob.timestamp.tv_sec = ts / 1000000;
    ob.timestamp.tv_usec = ts % 1000000;
    cb.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    cb.memory = V4L2_MEMORY_MMAP;
    cb.index = i;
    cb.m.planes = cpl;
    cb.length = 1;

    bool queued = false;
    bool ok = false;
    double t0 = 0;
    if (xioctl(mVideoFd, VIDIOC_S_EXT_CTRLS, &ctls)) {
        fail("S_EXT_CTRLS");
    } else if (xioctl(mVideoFd, VIDIOC_QBUF, &ob)) {
        fail("QBUF raw");
    } else if (queued = true, xioctl(mVideoFd, VIDIOC_QBUF, &cb)) {
        fail("QBUF coded");
    } else if (t0 = nowMs(), xioctl(req, MEDIA_REQUEST_IOC_QUEUE, nullptr)) {
        fail("REQUEST_QUEUE");
    } else {
        pollfd pfd = {mVideoFd, POLLIN, 0};
        int r;
        do {
            r = poll(&pfd, 1, kFrameTimeoutMs);
        } while (r < 0 && errno == EINTR);
        if (r != 1) {
            if (r == 0) errno = ETIMEDOUT;
            fail("no coded frame");
        } else if (xioctl(mVideoFd, VIDIOC_DQBUF, &cb)) {
            fail("DQBUF coded");
        } else if (xioctl(mVideoFd, VIDIOC_DQBUF, &ob)) {
            fail("DQBUF raw");
        } else {
            queued = false;
            ok = true;
        }
    }
    ::close(req);

    if (queued) {
        // Take back whatever is still queued, so both buffers can be used again.
        for (uint32_t type : {V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE, V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE}) {
            xioctl(mVideoFd, VIDIOC_STREAMOFF, &type);
            xioctl(mVideoFd, VIDIOC_STREAMON, &type);
        }
    }
    if (!ok) return false;
    if (cb.flags & V4L2_BUF_FLAG_ERROR) {
        errno = 0;
        return fail("hardware error (coded buffer full or timeout) at QP " + std::to_string(rc.qp));
    }
    if (cpl[0].bytesused <= cpl[0].data_offset || cpl[0].bytesused > mCodedLength[i]) {
        errno = 0;
        return fail("bad coded size " + std::to_string(cpl[0].bytesused));
    }
    out->data = static_cast<const uint8_t*>(mCoded[i]) + cpl[0].data_offset;
    out->size = cpl[0].bytesused - cpl[0].data_offset;
    out->idr = idr;
    out->hardwareMs = nowMs() - t0;
    return true;
}

}  // namespace hello

// SPDX-License-Identifier: Apache-2.0
//
// The RK3288's hardware H.264 encoder (Hantro H1) through the stateless V4L2 encoder interface
// (h1_h264_uapi.h): one frame at a time. The caller either writes a raw NV12 frame into the
// buffer this class owns, or hands over a DMA-BUF that holds one (Params::dmabufInput), asks for
// an IDR or P frame at a QP, and gets the coded slice back. SPS and PPS are the caller's
// (H264Headers.h); they must agree with what is passed here (see Params).

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <string>

namespace hello {

class H1Encoder {
public:
    struct Params {
        uint32_t width = 0;   // even, 96-1920
        uint32_t height = 0;  // even, 96-1088
        bool cabac = false;   // Main profile (CABAC) or Constrained Baseline (CAVLC)
        int picInitQp = 26;   // the PPS's pic_init_qp
        int chromaQpOffset = 0;  // the PPS's chroma_qp_index_offset
        // Frames come in someone else's DMA-BUF (encode() with a DmabufFrame) and the hardware
        // reads them in place: two-plane NV12 (V4L2 NV12M) with both planes in the same buffer.
        // Otherwise they are written into luma()/chroma().
        bool dmabufInput = false;
    };

    // An NV12 frame in a DMA-BUF (a gralloc buffer). The hardware ignores bytesperline and reads
    // rows of lumaStride() bytes, alignedHeight() luma rows from lumaOffset and alignedHeight()/2
    // chroma rows from chromaOffset; all of that must lie inside the buffer.
    struct DmabufFrame {
        int fd = -1;
        uint64_t id = 0;  // the same for every frame in the same buffer (its inode number)
        size_t size = 0;  // of the whole DMA-BUF
        uint32_t lumaOffset = 0;
        uint32_t chromaOffset = 0;
    };

    struct Frame {
        const uint8_t* data = nullptr;  // Annex B: start code, then the slice NAL unit
        size_t size = 0;
        bool idr = false;
        double hardwareMs = 0;
    };

    H1Encoder() = default;
    ~H1Encoder();
    H1Encoder(const H1Encoder&) = delete;
    H1Encoder& operator=(const H1Encoder&) = delete;

    // Finds the encoder, sets the formats, allocates buffers and starts streaming. On failure
    // error() says why.
    bool open(const Params& params);
    void close();
    bool isOpen() const { return mVideoFd >= 0; }
    const std::string& error() const { return mError; }

    // Without dmabufInput, the raw frame buffer for the next encode(): NV12, luma rows at
    // lumaStride(), chroma rows (interleaved Cb Cr) at chroma(). The picture area is width x
    // height; the rows below it, up to the macroblock-aligned alignedHeight(), are encoded too and
    // cropped by the SPS.
    uint8_t* luma() const;
    uint8_t* chroma() const;
    uint32_t lumaStride() const { return mStride; }
    uint32_t alignedHeight() const { return mAlignedHeight; }
    bool dmabufInput() const { return mParams.dmabufInput; }
    // Whether a DMA-BUF frame fits what the hardware reads (see DmabufFrame).
    bool fits(const DmabufFrame& in) const;
    // Largest coded frame the hardware can write.
    size_t codedCapacity() const { return mCodedCapacity; }

    // Encodes the frame in luma()/chroma(). frameNum is the slice's frame_num (0 for an IDR),
    // idrPicId the idr_pic_id. A P frame refers to the previous frame, which must have been
    // encoded without an error since the last IDR. With dmabufInput, `in` is the frame (it must
    // fit()); otherwise it is null and the frame is in luma()/chroma(). The returned data stays
    // valid until the next call. False on an error (error() says which); the next frame must then
    // be an IDR.
    bool encode(bool idr, int qp, uint16_t frameNum, uint16_t idrPicId, const DmabufFrame* in,
                Frame* out);

private:
    static constexpr int kBuffers = 2;
    // V4L2 buffer slots for DMA-BUF input. A buffer keeps its slot, so the kernel keeps its
    // mapping; camera and surface producers cycle through fewer buffers than this.
    static constexpr int kInputSlots = 16;

    bool fail(const std::string& what);
    bool findDevices();
    int slotFor(uint64_t id);

    std::string mError;
    std::string mVideoPath, mMediaPath;
    int mVideoFd = -1;
    int mMediaFd = -1;
    Params mParams;
    uint32_t mStride = 0;
    uint32_t mAlignedHeight = 0;
    size_t mChromaOffset = 0;
    size_t mRawSize = 0;  // sizeimage of the raw format (luma plane with dmabufInput)
    size_t mChromaPlaneSize = 0;  // sizeimage of the chroma plane with dmabufInput
    size_t mCodedCapacity = 0;
    void* mRaw[kBuffers] = {};
    size_t mRawLength[kBuffers] = {};
    void* mCoded[kBuffers] = {};
    size_t mCodedLength[kBuffers] = {};
    int mIndex = 0;          // buffer pair for the next frame
    uint64_t mSlotId[kInputSlots] = {};    // DMA-BUF in each input slot (0: none)
    uint64_t mSlotUse[kInputSlots] = {};   // frame count when last used
    uint64_t mFrameCount = 0;  // source timestamps: frame n has n microseconds
};

}  // namespace hello

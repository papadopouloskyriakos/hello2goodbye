// SPDX-License-Identifier: Apache-2.0
//
// Codec2 component c2.hello.h264.encoder: H.264 encoding on the RK3288's hardware encoder.
// Frames are encoded one at a time, synchronously, in process(): the hardware reads the input
// frame in place when its layout allows (NV12 with rows of the 16-aligned width, as gralloc
// allocates camera and decoder frames for widths that are multiples of 64), otherwise the frame
// is converted into the encoder's own buffer; then encode (about 9 ms at 720p, 19 ms at 1080p)
// and return the slice. I and P frames only, Constrained Baseline (CAVLC) or Main (CABAC).
//
// Debug properties, read when encoding starts:
//   debug.hello.c2enc.zerocopy  false: always copy (default true)
//   debug.hello.c2enc.trace     true: one log line per frame (type, QP, size, rate control)

#pragma once

#include <SimpleC2Component.h>

#include <memory>
#include <vector>

#include "H1Encoder.h"
#include "H264Headers.h"
#include "RateControl.h"

namespace android {

class HelloAvcEncoder : public SimpleC2Component {
public:
    class IntfImpl;

    static constexpr char kName[] = "c2.hello.h264.encoder";

    HelloAvcEncoder(c2_node_id_t id, const std::shared_ptr<IntfImpl>& intfImpl);
    ~HelloAvcEncoder() override;

protected:
    c2_status_t onInit() override;
    c2_status_t onStop() override;
    void onReset() override;
    void onRelease() override;
    c2_status_t onFlush_sm() override;
    void process(const std::unique_ptr<C2Work>& work,
                 const std::shared_ptr<C2BlockPool>& pool) override;
    c2_status_t drain(uint32_t drainMode, const std::shared_ptr<C2BlockPool>& pool) override;

private:
    bool startEncoder();
    bool openHardware(bool dmabufInput);
    void stopEncoder();
    bool dmabufFrame(const C2ConstGraphicBlock& block, hello::H1Encoder::DmabufFrame* out);
    bool copyInput(const C2GraphicView& view);
    void configureRateControl();
    void fail(const std::unique_ptr<C2Work>& work, c2_status_t status);

    std::shared_ptr<IntfImpl> mIntf;
    hello::H1Encoder mEncoder;
    hello::RateControl mRc;
    hello::H264HeaderParams mHeader;
    hello::H1Encoder::Params mHwParams;

    // Layout of each input buffer seen, by DMA-BUF inode: whether the hardware can read it in
    // place, and where its chroma plane starts.
    struct InputLayout {
        uint64_t id = 0;
        size_t size = 0;
        uint32_t chromaOffset = 0;
        bool usable = false;
    };
    std::vector<InputLayout> mLayouts;
    bool mZeroCopy = true;
    bool mTrace = false;
    bool mLoggedLayout = false;  // why a frame could not be read in place, once per session

    // parameters in use; the interface replaces these objects when they are configured
    std::shared_ptr<C2StreamBitrateInfo::output> mBitrate;
    std::shared_ptr<C2StreamFrameRateInfo::output> mFrameRate;
    std::shared_ptr<C2StreamRequestSyncFrameTuning::output> mRequestSync;
    std::shared_ptr<C2StreamSyncFrameIntervalTuning::output> mSyncInterval;

    uint32_t mWidth = 0, mHeight = 0;
    bool mSignalledError = false;
    bool mStarted = false;  // session set up (startEncoder); the hardware opens with a frame
    bool mCsdSent = false;
    bool mForceIdr = true;
    uint16_t mFrameNum = 0;   // frame_num of the last frame
    uint16_t mIdrPicId = 0;   // idr_pic_id of the next IDR frame
    bool mHaveTimestamp = false;
    uint64_t mLastTimestampUs = 0;
    uint64_t mLastIdrTimestampUs = 0;

    // statistics, logged when the encoder stops; QP per frame type ([0] IDR, [1] P)
    uint64_t mFrames = 0, mIdrFrames = 0, mBytes = 0, mErrors = 0, mCopiedFrames = 0;
    double mHardwareMs = 0, mHardwareMaxMs = 0, mCopyMs = 0;
    uint64_t mFirstTimestampUs = 0;
    uint64_t mQpSum[2] = {}, mQpFrames[2] = {}, mAtMinQp = 0, mAtMaxQp = 0;
    int mQpMin[2] = {52, 52}, mQpMax[2] = {-1, -1};
};

}  // namespace android

// SPDX-License-Identifier: Apache-2.0
//
// Parameter set and work handling follow AOSP's software H.264 encoder,
// frameworks/av/media/codec2/components/avc/C2SoftAvcEnc.cpp (Copyright 2018 The Android Open
// Source Project, Apache-2.0), so that apps and the framework see the same parameters; the
// encoding itself is H1Encoder, the rate control RateControl.

#define LOG_TAG "HelloAvcEncoder"

#include "HelloAvcEncoder.h"

#include <inttypes.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <optional>

#include <android-base/properties.h>
#include <C2Config.h>
#include <Codec2Mapper.h>
#include <SimpleC2Interface.h>
#include <libyuv.h>
#include <log/log.h>
#include <media/stagefright/foundation/ColorUtils.h>
#include <media/stagefright/foundation/MediaDefs.h>
#include <util/C2InterfaceHelper.h>

namespace android {

namespace {

constexpr int kDefaultQpMin = 10;
constexpr int kDefaultQpMax = 51;
constexpr int kConstantQualityQp = 26;
// A producer's fence (camera, GPU) normally signals within a frame time.
constexpr c2_nsecs_t kFenceTimeoutNs = 1000000000;

struct LevelMap {
    C2Config::level_t level;
    int idc;
};
constexpr LevelMap kLevels[] = {
        {LEVEL_AVC_1, 10},   {LEVEL_AVC_1_1, 11}, {LEVEL_AVC_1_2, 12}, {LEVEL_AVC_1_3, 13},
        {LEVEL_AVC_2, 20},   {LEVEL_AVC_2_1, 21}, {LEVEL_AVC_2_2, 22}, {LEVEL_AVC_3, 30},
        {LEVEL_AVC_3_1, 31}, {LEVEL_AVC_3_2, 32}, {LEVEL_AVC_4, 40},   {LEVEL_AVC_4_1, 41},
        {LEVEL_AVC_4_2, 42}, {LEVEL_AVC_5, 50},   {LEVEL_AVC_5_1, 51},
};

C2Config::level_t LevelFromIdc(int idc) {
    for (const LevelMap& l : kLevels) {
        if (l.idc >= idc) return l.level;
    }
    return LEVEL_AVC_5_1;
}

int IdcFromLevel(C2Config::level_t level) {
    for (const LevelMap& l : kLevels) {
        if (l.level == level) return l.idc;
    }
    return 41;
}

const char* ModeName(hello::RateControl::Mode mode) {
    switch (mode) {
        case hello::RateControl::Mode::kConstant: return "CBR";
        case hello::RateControl::Mode::kConstantQp: return "constant QP";
        default: return "VBR";
    }
}

double NowMs() {
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

}  // namespace

class HelloAvcEncoder::IntfImpl : public SimpleInterface<void>::BaseParams {
public:
    explicit IntfImpl(const std::shared_ptr<C2ReflectorHelper>& helper)
        : SimpleInterface<void>::BaseParams(helper, kName, C2Component::KIND_ENCODER,
                                            C2Component::DOMAIN_VIDEO, MEDIA_MIMETYPE_VIDEO_AVC) {
        noPrivateBuffers();
        noInputReferences();
        noOutputReferences();
        noTimeStretch();
        setDerivedInstance(this);

        // Frames are read by the encoder hardware, or by the CPU when they have to be converted
        // (AOSP's v4l2_codec2 asks for the video-encoder usage alone; the CPU read is for the
        // conversion path).
        addParameter(DefineParam(mUsage, C2_PARAMKEY_INPUT_STREAM_USAGE)
                             .withConstValue(new C2StreamUsageTuning::input(
                                     0u, (uint64_t)(C2MemoryUsage::CPU_READ |
                                                    C2AndroidMemoryUsage::HW_CODEC_READ)))
                             .build());

        addParameter(DefineParam(mAttrib, C2_PARAMKEY_COMPONENT_ATTRIBUTES)
                             .withConstValue(new C2ComponentAttributesSetting(
                                     C2Component::ATTRIB_IS_TEMPORAL))
                             .build());

        // Limits of the RK3288 H1 driver: 96x96 to 1920x1088.
        addParameter(DefineParam(mSize, C2_PARAMKEY_PICTURE_SIZE)
                             .withDefault(new C2StreamPictureSizeInfo::input(0u, 320, 240))
                             .withFields({
                                     C2F(mSize, width).inRange(96, 1920, 2),
                                     C2F(mSize, height).inRange(96, 1088, 2),
                             })
                             .withSetter(SizeSetter)
                             .build());

        addParameter(DefineParam(mFrameRate, C2_PARAMKEY_FRAME_RATE)
                             .withDefault(new C2StreamFrameRateInfo::output(0u, 30.))
                             .withFields({C2F(mFrameRate, value).greaterThan(0.)})
                             .withSetter(Setter<decltype(*mFrameRate)>::StrictValueWithNoDeps)
                             .build());

        addParameter(DefineParam(mBitrateMode, C2_PARAMKEY_BITRATE_MODE)
                             .withDefault(new C2StreamBitrateModeTuning::output(
                                     0u, C2Config::BITRATE_VARIABLE))
                             .withFields({C2F(mBitrateMode, value)
                                                  .oneOf({C2Config::BITRATE_CONST,
                                                          C2Config::BITRATE_VARIABLE,
                                                          C2Config::BITRATE_IGNORE})})
                             .withSetter(Setter<decltype(*mBitrateMode)>::StrictValueWithNoDeps)
                             .build());

        addParameter(DefineParam(mBitrate, C2_PARAMKEY_BITRATE)
                             .withDefault(new C2StreamBitrateInfo::output(0u, 2000000))
                             .withFields({C2F(mBitrate, value).inRange(16000, 40000000)})
                             .withSetter(BitrateSetter)
                             .build());

        addParameter(
                DefineParam(mProfileLevel, C2_PARAMKEY_PROFILE_LEVEL)
                        .withDefault(new C2StreamProfileLevelInfo::output(
                                0u, PROFILE_AVC_CONSTRAINED_BASELINE, LEVEL_AVC_3_1))
                        .withFields({
                                C2F(mProfileLevel, profile)
                                        .oneOf({PROFILE_AVC_BASELINE,
                                                PROFILE_AVC_CONSTRAINED_BASELINE,
                                                PROFILE_AVC_MAIN}),
                                C2F(mProfileLevel, level)
                                        .oneOf({LEVEL_AVC_1, LEVEL_AVC_1_1, LEVEL_AVC_1_2,
                                                LEVEL_AVC_1_3, LEVEL_AVC_2, LEVEL_AVC_2_1,
                                                LEVEL_AVC_2_2, LEVEL_AVC_3, LEVEL_AVC_3_1,
                                                LEVEL_AVC_3_2, LEVEL_AVC_4, LEVEL_AVC_4_1,
                                                LEVEL_AVC_4_2, LEVEL_AVC_5, LEVEL_AVC_5_1}),
                        })
                        .withSetter(ProfileLevelSetter, mSize, mFrameRate, mBitrate)
                        .build());

        addParameter(DefineParam(mRequestSync, C2_PARAMKEY_REQUEST_SYNC_FRAME)
                             .withDefault(new C2StreamRequestSyncFrameTuning::output(0u, C2_FALSE))
                             .withFields({C2F(mRequestSync, value).oneOf({C2_FALSE, C2_TRUE})})
                             .withSetter(Setter<decltype(*mRequestSync)>::NonStrictValueWithNoDeps)
                             .build());

        // microseconds between sync (IDR) frames; 0: every frame, negative: only the first
        addParameter(DefineParam(mSyncFramePeriod, C2_PARAMKEY_SYNC_FRAME_INTERVAL)
                             .withDefault(new C2StreamSyncFrameIntervalTuning::output(0u, 1000000))
                             .withFields({C2F(mSyncFramePeriod, value).any()})
                             .withSetter(Setter<decltype(*mSyncFramePeriod)>::StrictValueWithNoDeps)
                             .build());

        addParameter(
                DefineParam(mPictureQuantization, C2_PARAMKEY_PICTURE_QUANTIZATION)
                        .withDefault(C2StreamPictureQuantizationTuning::output::AllocShared(
                                0 /* flexCount */, 0u /* stream */))
                        .withFields({C2F(mPictureQuantization, m.values[0].type_)
                                             .oneOf({C2Config::picture_type_t(I_FRAME),
                                                     C2Config::picture_type_t(P_FRAME)}),
                                     C2F(mPictureQuantization, m.values[0].min).any(),
                                     C2F(mPictureQuantization, m.values[0].max).any()})
                        .withSetter(PictureQuantizationSetter)
                        .build());

        addParameter(
                DefineParam(mColorAspects, C2_PARAMKEY_COLOR_ASPECTS)
                        .withDefault(new C2StreamColorAspectsInfo::input(
                                0u, C2Color::RANGE_UNSPECIFIED, C2Color::PRIMARIES_UNSPECIFIED,
                                C2Color::TRANSFER_UNSPECIFIED, C2Color::MATRIX_UNSPECIFIED))
                        .withFields({C2F(mColorAspects, range)
                                             .inRange(C2Color::RANGE_UNSPECIFIED,
                                                      C2Color::RANGE_OTHER),
                                     C2F(mColorAspects, primaries)
                                             .inRange(C2Color::PRIMARIES_UNSPECIFIED,
                                                      C2Color::PRIMARIES_OTHER),
                                     C2F(mColorAspects, transfer)
                                             .inRange(C2Color::TRANSFER_UNSPECIFIED,
                                                      C2Color::TRANSFER_OTHER),
                                     C2F(mColorAspects, matrix)
                                             .inRange(C2Color::MATRIX_UNSPECIFIED,
                                                      C2Color::MATRIX_OTHER)})
                        .withSetter(ColorAspectsSetter)
                        .build());

        addParameter(
                DefineParam(mCodedColorAspects, C2_PARAMKEY_VUI_COLOR_ASPECTS)
                        .withDefault(new C2StreamColorAspectsInfo::output(
                                0u, C2Color::RANGE_LIMITED, C2Color::PRIMARIES_UNSPECIFIED,
                                C2Color::TRANSFER_UNSPECIFIED, C2Color::MATRIX_UNSPECIFIED))
                        .withFields({C2F(mCodedColorAspects, range)
                                             .inRange(C2Color::RANGE_UNSPECIFIED,
                                                      C2Color::RANGE_OTHER),
                                     C2F(mCodedColorAspects, primaries)
                                             .inRange(C2Color::PRIMARIES_UNSPECIFIED,
                                                      C2Color::PRIMARIES_OTHER),
                                     C2F(mCodedColorAspects, transfer)
                                             .inRange(C2Color::TRANSFER_UNSPECIFIED,
                                                      C2Color::TRANSFER_OTHER),
                                     C2F(mCodedColorAspects, matrix)
                                             .inRange(C2Color::MATRIX_UNSPECIFIED,
                                                      C2Color::MATRIX_OTHER)})
                        .withSetter(CodedColorAspectsSetter, mColorAspects)
                        .build());
    }

    static C2R SizeSetter(bool mayBlock, const C2P<C2StreamPictureSizeInfo::input>& oldMe,
                          C2P<C2StreamPictureSizeInfo::input>& me) {
        (void)mayBlock;
        C2R res = C2R::Ok();
        if (!me.F(me.v.width).supportsAtAll(me.v.width)) {
            res = res.plus(C2SettingResultBuilder::BadValue(me.F(me.v.width)));
            me.set().width = oldMe.v.width;
        }
        if (!me.F(me.v.height).supportsAtAll(me.v.height)) {
            res = res.plus(C2SettingResultBuilder::BadValue(me.F(me.v.height)));
            me.set().height = oldMe.v.height;
        }
        return res;
    }

    static C2R BitrateSetter(bool mayBlock, C2P<C2StreamBitrateInfo::output>& me) {
        (void)mayBlock;
        if (me.v.value < 16000) me.set().value = 16000;
        if (me.v.value > 40000000) me.set().value = 40000000;
        return C2R::Ok();
    }

    // The lowest level that covers size, frame rate and bitrate, unless a higher one was asked for.
    static C2R ProfileLevelSetter(bool mayBlock, C2P<C2StreamProfileLevelInfo::output>& me,
                                  const C2P<C2StreamPictureSizeInfo::input>& size,
                                  const C2P<C2StreamFrameRateInfo::output>& frameRate,
                                  const C2P<C2StreamBitrateInfo::output>& bitrate) {
        (void)mayBlock;
        if (!me.F(me.v.profile).supportsAtAll(me.v.profile)) {
            me.set().profile = PROFILE_AVC_CONSTRAINED_BASELINE;
        }
        const C2Config::level_t needed = LevelFromIdc(hello::H264LevelIdc(
                size.v.width, size.v.height, frameRate.v.value, bitrate.v.value));
        if (!me.F(me.v.level).supportsAtAll(me.v.level) || me.v.level < needed) {
            me.set().level = needed;
        }
        return C2R::Ok();
    }

    static C2R PictureQuantizationSetter(bool mayBlock,
                                         C2P<C2StreamPictureQuantizationTuning::output>& me) {
        (void)mayBlock;
        for (size_t i = 0; i < me.v.flexCount(); ++i) {
            int32_t max = std::clamp(me.v.m.values[i].max, 0, 51);
            int32_t min = std::clamp(me.v.m.values[i].min, 0, max);
            me.set().m.values[i].max = max;
            me.set().m.values[i].min = min;
        }
        return C2R::Ok();
    }

    static C2R ColorAspectsSetter(bool mayBlock, C2P<C2StreamColorAspectsInfo::input>& me) {
        (void)mayBlock;
        if (me.v.range > C2Color::RANGE_OTHER) me.set().range = C2Color::RANGE_OTHER;
        if (me.v.primaries > C2Color::PRIMARIES_OTHER) me.set().primaries = C2Color::PRIMARIES_OTHER;
        if (me.v.transfer > C2Color::TRANSFER_OTHER) me.set().transfer = C2Color::TRANSFER_OTHER;
        if (me.v.matrix > C2Color::MATRIX_OTHER) me.set().matrix = C2Color::MATRIX_OTHER;
        return C2R::Ok();
    }

    // What goes into the VUI is what the input says it is.
    static C2R CodedColorAspectsSetter(bool mayBlock, C2P<C2StreamColorAspectsInfo::output>& me,
                                       const C2P<C2StreamColorAspectsInfo::input>& coded) {
        (void)mayBlock;
        me.set().range = coded.v.range;
        me.set().primaries = coded.v.primaries;
        me.set().transfer = coded.v.transfer;
        me.set().matrix = coded.v.matrix;
        return C2R::Ok();
    }

    // unsafe getters: call with the interface locked
    std::shared_ptr<C2StreamPictureSizeInfo::input> getSize_l() const { return mSize; }
    std::shared_ptr<C2StreamFrameRateInfo::output> getFrameRate_l() const { return mFrameRate; }
    std::shared_ptr<C2StreamBitrateModeTuning::output> getBitrateMode_l() const {
        return mBitrateMode;
    }
    std::shared_ptr<C2StreamBitrateInfo::output> getBitrate_l() const { return mBitrate; }
    std::shared_ptr<C2StreamProfileLevelInfo::output> getProfileLevel_l() const {
        return mProfileLevel;
    }
    std::shared_ptr<C2StreamRequestSyncFrameTuning::output> getRequestSync_l() const {
        return mRequestSync;
    }
    std::shared_ptr<C2StreamSyncFrameIntervalTuning::output> getSyncFramePeriod_l() const {
        return mSyncFramePeriod;
    }
    std::shared_ptr<C2StreamPictureQuantizationTuning::output> getPictureQuantization_l() const {
        return mPictureQuantization;
    }
    std::shared_ptr<C2StreamColorAspectsInfo::output> getCodedColorAspects_l() const {
        return mCodedColorAspects;
    }

private:
    std::shared_ptr<C2StreamUsageTuning::input> mUsage;
    std::shared_ptr<C2ComponentAttributesSetting> mAttrib;
    std::shared_ptr<C2StreamPictureSizeInfo::input> mSize;
    std::shared_ptr<C2StreamFrameRateInfo::output> mFrameRate;
    std::shared_ptr<C2StreamBitrateModeTuning::output> mBitrateMode;
    std::shared_ptr<C2StreamBitrateInfo::output> mBitrate;
    std::shared_ptr<C2StreamProfileLevelInfo::output> mProfileLevel;
    std::shared_ptr<C2StreamRequestSyncFrameTuning::output> mRequestSync;
    std::shared_ptr<C2StreamSyncFrameIntervalTuning::output> mSyncFramePeriod;
    std::shared_ptr<C2StreamPictureQuantizationTuning::output> mPictureQuantization;
    std::shared_ptr<C2StreamColorAspectsInfo::input> mColorAspects;
    std::shared_ptr<C2StreamColorAspectsInfo::output> mCodedColorAspects;
};

HelloAvcEncoder::HelloAvcEncoder(c2_node_id_t id, const std::shared_ptr<IntfImpl>& intfImpl)
    : SimpleC2Component(std::make_shared<SimpleInterface<IntfImpl>>(kName, id, intfImpl)),
      mIntf(intfImpl) {}

HelloAvcEncoder::~HelloAvcEncoder() {
    onRelease();
}

c2_status_t HelloAvcEncoder::onInit() {
    return C2_OK;  // the hardware is set up with the first frame, when the size is final
}

c2_status_t HelloAvcEncoder::onStop() {
    stopEncoder();
    return C2_OK;
}

void HelloAvcEncoder::onReset() {
    stopEncoder();
}

void HelloAvcEncoder::onRelease() {
    stopEncoder();
}

c2_status_t HelloAvcEncoder::onFlush_sm() {
    mForceIdr = true;  // nothing is pending; start again with a key frame
    mHaveTimestamp = false;
    return C2_OK;
}

c2_status_t HelloAvcEncoder::drain(uint32_t drainMode, const std::shared_ptr<C2BlockPool>& pool) {
    (void)pool;
    if (drainMode == DRAIN_CHAIN) return C2_OMITTED;
    return C2_OK;  // every frame is finished within process()
}

void HelloAvcEncoder::configureRateControl() {
    IntfImpl::Lock lock = mIntf->lock();
    std::shared_ptr<C2StreamBitrateModeTuning::output> mode = mIntf->getBitrateMode_l();
    std::shared_ptr<C2StreamPictureQuantizationTuning::output> qps =
            mIntf->getPictureQuantization_l();
    lock.unlock();

    hello::RateControl::Config c;
    c.mode = mode->value == C2Config::BITRATE_CONST      ? hello::RateControl::Mode::kConstant
             : mode->value == C2Config::BITRATE_IGNORE   ? hello::RateControl::Mode::kConstantQp
                                                         : hello::RateControl::Mode::kVariable;
    c.bitrate = mBitrate->value;
    c.fps = mFrameRate->value;
    c.width = mWidth;
    c.height = mHeight;
    c.fixedQp = kConstantQualityQp;
    c.minQpI = c.minQpP = kDefaultQpMin;
    c.maxQpI = c.maxQpP = kDefaultQpMax;
    for (size_t i = 0; i < qps->flexCount(); ++i) {
        const C2PictureQuantizationStruct& l = qps->m.values[i];
        if (l.type_ == C2Config::picture_type_t(I_FRAME)) {
            c.minQpI = l.min;
            c.maxQpI = l.max;
        } else if (l.type_ == C2Config::picture_type_t(P_FRAME)) {
            c.minQpP = l.min;
            c.maxQpP = l.max;
        }
    }
    c.maxFrameBytes = mEncoder.codedCapacity();
    mRc.configure(c);
}

bool HelloAvcEncoder::openHardware(bool dmabufInput) {
    mHwParams.dmabufInput = dmabufInput;
    if (!mEncoder.open(mHwParams)) {
        ALOGE("cannot start the hardware encoder: %s", mEncoder.error().c_str());
        return false;
    }
    configureRateControl();  // the largest frame depends on the hardware's coded buffer
    return true;
}

// Session state from the configured parameters. The hardware is opened with the first frame
// (openHardware), when it is known whether frames can be read in place: a work item without a
// frame may come first.
bool HelloAvcEncoder::startEncoder() {
    IntfImpl::Lock lock = mIntf->lock();
    std::shared_ptr<C2StreamPictureSizeInfo::input> size = mIntf->getSize_l();
    std::shared_ptr<C2StreamProfileLevelInfo::output> profileLevel = mIntf->getProfileLevel_l();
    std::shared_ptr<C2StreamColorAspectsInfo::output> coded = mIntf->getCodedColorAspects_l();
    mBitrate = mIntf->getBitrate_l();
    mFrameRate = mIntf->getFrameRate_l();
    mRequestSync = mIntf->getRequestSync_l();
    mSyncInterval = mIntf->getSyncFramePeriod_l();
    lock.unlock();

    mWidth = size->width;
    mHeight = size->height;
    mHwParams = hello::H1Encoder::Params();
    hello::H1Encoder::Params& p = mHwParams;
    p.width = mWidth;
    p.height = mHeight;
    p.cabac = profileLevel->profile == PROFILE_AVC_MAIN;
    p.picInitQp = 26;
    p.chromaQpOffset = 0;

    mZeroCopy = android::base::GetBoolProperty("debug.hello.c2enc.zerocopy", true);
    mTrace = android::base::GetBoolProperty("debug.hello.c2enc.trace", false);
    mLayouts.clear();
    mLoggedLayout = false;

    mHeader = hello::H264HeaderParams();
    mHeader.width = mWidth;
    mHeader.height = mHeight;
    mHeader.cabac = p.cabac;
    mHeader.levelIdc = IdcFromLevel(profileLevel->level);
    mHeader.picInitQp = p.picInitQp;
    mHeader.chromaQpOffset = p.chromaQpOffset;
    // VUI colour description as AOSP's software encoder writes it (setVuiParams)
    if (coded->range != C2Color::RANGE_UNSPECIFIED ||
        coded->primaries != C2Color::PRIMARIES_UNSPECIFIED ||
        coded->transfer != C2Color::TRANSFER_UNSPECIFIED ||
        coded->matrix != C2Color::MATRIX_UNSPECIFIED) {
        ColorAspects sf;
        if (!C2Mapper::map(coded->primaries, &sf.mPrimaries)) {
            sf.mPrimaries = ColorAspects::PrimariesUnspecified;
        }
        if (!C2Mapper::map(coded->range, &sf.mRange)) sf.mRange = ColorAspects::RangeUnspecified;
        if (!C2Mapper::map(coded->matrix, &sf.mMatrixCoeffs)) {
            sf.mMatrixCoeffs = ColorAspects::MatrixUnspecified;
        }
        if (!C2Mapper::map(coded->transfer, &sf.mTransfer)) {
            sf.mTransfer = ColorAspects::TransferUnspecified;
        }
        int32_t primaries, transfer, matrix;
        bool fullRange;
        ColorUtils::convertCodecColorAspectsToIsoAspects(sf, &primaries, &transfer, &matrix,
                                                          &fullRange);
        mHeader.signalType = true;
        mHeader.fullRange = fullRange;
        mHeader.primaries = primaries;
        mHeader.transfer = transfer;
        mHeader.matrix = matrix;
    }

    mCsdSent = false;
    mForceIdr = true;
    mFrameNum = 0;
    mIdrPicId = 0;
    mHaveTimestamp = false;
    mFrames = mIdrFrames = mBytes = mErrors = mCopiedFrames = 0;
    mHardwareMs = mHardwareMaxMs = mCopyMs = 0;
    for (int t = 0; t < 2; t++) {
        mQpSum[t] = mQpFrames[t] = 0;
        mQpMin[t] = 52;
        mQpMax[t] = -1;
    }
    mAtMinQp = mAtMaxQp = 0;
    configureRateControl();
    mStarted = true;
    ALOGI("%ux%u %s level %d, %s %u bit/s, %.1f fps, sync every %" PRId64 " us", mWidth, mHeight,
          p.cabac ? "Main" : "Constrained Baseline", mHeader.levelIdc, ModeName(mRc.mode()),
          mBitrate->value, mFrameRate->value, mSyncInterval->value);
    return true;
}

void HelloAvcEncoder::stopEncoder() {
    mStarted = false;
    if (!mEncoder.isOpen()) return;
    if (mFrames) {
        const double seconds = mHaveTimestamp ? (mLastTimestampUs - mFirstTimestampUs) / 1e6 : 0;
        ALOGI("stopped after %" PRIu64 " frames (%" PRIu64 " IDR, %" PRIu64 " errors, %" PRIu64
              " copied): hardware %.2f ms average, %.2f ms max; copy %.2f ms average; %.0f kbit/s "
              "over %.1f s",
              mFrames, mIdrFrames, mErrors, mCopiedFrames, mHardwareMs / mFrames, mHardwareMaxMs,
              mCopiedFrames ? mCopyMs / mCopiedFrames : 0.0,
              seconds > 0 ? mBytes * 8 / seconds / 1000 : 0.0, seconds);
        ALOGI("QP: IDR %d-%d average %.1f, P %d-%d average %.1f; %" PRIu64 " frames at the "
              "lowest allowed QP, %" PRIu64 " at the highest",
              mQpFrames[0] ? mQpMin[0] : 0, mQpFrames[0] ? mQpMax[0] : 0,
              mQpFrames[0] ? double(mQpSum[0]) / mQpFrames[0] : 0.0, mQpFrames[1] ? mQpMin[1] : 0,
              mQpFrames[1] ? mQpMax[1] : 0, mQpFrames[1] ? double(mQpSum[1]) / mQpFrames[1] : 0.0,
              mAtMinQp, mAtMaxQp);
    }
    mEncoder.close();
}

// Whether the hardware can read this frame in place, and where. Following AOSP's
// external/v4l2_codec2 (EncodeComponent: the gralloc handle's first fd; plane offsets from the
// locked layout, looked up once per buffer, DmabufHelpers: buffers told apart by inode): the
// first file descriptor of the gralloc handle is the DMA-BUF, the luma plane starts at its
// beginning (minigbm), and the chroma plane's offset is its distance from the luma plane in the
// mapped view.
bool HelloAvcEncoder::dmabufFrame(const C2ConstGraphicBlock& block,
                                  hello::H1Encoder::DmabufFrame* out) {
    const C2Handle* handle = block.handle();
    if (!handle || handle->numFds < 1 || block.crop().left || block.crop().top ||
        block.width() < mWidth || block.height() < mHeight) {
        if (!mLoggedLayout) {
            mLoggedLayout = true;
            ALOGI("not in place: handle with %d fds, block %ux%u crop at %u,%u",
                  handle ? handle->numFds : -1, block.width(), block.height(), block.crop().left,
                  block.crop().top);
        }
        return false;
    }
    const int fd = handle->data[0];
    struct stat st;
    if (fstat(fd, &st)) return false;
    const uint64_t id = st.st_ino;

    const InputLayout* known = nullptr;
    for (const InputLayout& l : mLayouts) {
        if (l.id == id) known = &l;
    }
    if (!known) {
        InputLayout l;
        l.id = id;
        const off_t size = lseek(fd, 0, SEEK_END);
        C2GraphicView view = block.map().get();
        if (size > 0 && view.error() == C2_OK) {
            const C2PlanarLayout& layout = view.layout();
            const C2PlaneInfo& py = layout.planes[C2PlanarLayout::PLANE_Y];
            const C2PlaneInfo& pu = layout.planes[C2PlanarLayout::PLANE_U];
            const C2PlaneInfo& pv = layout.planes[C2PlanarLayout::PLANE_V];
            const uint8_t* y = view.data()[C2PlanarLayout::PLANE_Y];
            const uint8_t* u = view.data()[C2PlanarLayout::PLANE_U];
            const uint8_t* v = view.data()[C2PlanarLayout::PLANE_V];
            // the hardware reads rows of the 16-aligned width
            const int32_t stride = int32_t((mWidth + 15) & ~15u);
            l.size = size_t(size);
            l.usable = layout.type == C2PlanarLayout::TYPE_YUV && layout.numPlanes >= 3 &&
                       py.allocatedDepth == 8 && py.colInc == 1 && py.rowInc == stride &&
                       pu.colInc == 2 && pv.colInc == 2 && pu.rowInc == stride &&
                       pv.rowInc == stride && pu.colSampling == 2 && pu.rowSampling == 2 &&
                       v == u + 1 && u > y;
            if (l.usable) l.chromaOffset = uint32_t(u - y);
            if (!l.usable && !mLoggedLayout) {
                mLoggedLayout = true;
                ALOGI("not in place: layout type %d, %u planes, Y step %d row %d depth %u, U step "
                      "%d row %d sampling %ux%u, V step %d row %d, U-Y %td, V-U %td, %jd bytes; "
                      "needs rows of %d",
                      layout.type, layout.numPlanes, py.colInc, py.rowInc, py.allocatedDepth,
                      pu.colInc, pu.rowInc, pu.colSampling, pu.rowSampling, pv.colInc, pv.rowInc,
                      u - y, v - u, intmax_t(size), stride);
            }
        } else if (!mLoggedLayout) {
            mLoggedLayout = true;
            ALOGI("not in place: size %jd, map error %d", intmax_t(size), view.error());
        }
        if (mLayouts.size() >= 64) mLayouts.clear();  // producers cycle through a few buffers
        mLayouts.push_back(l);
        known = &mLayouts.back();
    }
    if (!known->usable) return false;
    out->fd = fd;
    out->id = id;
    out->size = known->size;
    out->lumaOffset = 0;
    out->chromaOffset = known->chromaOffset;
    return true;
}

// Copies the input picture into the encoder's NV12 buffer. Camera and decoder frames on this
// device are NV12 already; planar YUV and RGB (screen capture) are converted with libyuv.
bool HelloAvcEncoder::copyInput(const C2GraphicView& view) {
    const C2PlanarLayout& layout = view.layout();
    const uint8_t* const* data = view.data();
    uint8_t* dstY = mEncoder.luma();
    uint8_t* dstUV = mEncoder.chroma();
    const int ds = mEncoder.lumaStride();
    const int w = mWidth, h = mHeight;

    switch (layout.type) {
        case C2PlanarLayout::TYPE_YUV: {
            const C2PlaneInfo& py = layout.planes[C2PlanarLayout::PLANE_Y];
            const C2PlaneInfo& pu = layout.planes[C2PlanarLayout::PLANE_U];
            const C2PlaneInfo& pv = layout.planes[C2PlanarLayout::PLANE_V];
            if (layout.numPlanes < 3 || py.allocatedDepth != 8 || py.colInc != 1 ||
                pu.colSampling != 2 || pu.rowSampling != 2 || pv.colSampling != 2 ||
                pv.rowSampling != 2) {
                ALOGE("unsupported YUV layout (%u planes, depth %u)", layout.numPlanes,
                      py.allocatedDepth);
                return false;
            }
            const uint8_t* y = data[C2PlanarLayout::PLANE_Y];
            const uint8_t* u = data[C2PlanarLayout::PLANE_U];
            const uint8_t* v = data[C2PlanarLayout::PLANE_V];
            if (pu.colInc == 2 && pv.colInc == 2 && v == u + 1 && pu.rowInc == pv.rowInc) {
                libyuv::CopyPlane(y, py.rowInc, dstY, ds, w, h);  // NV12
                libyuv::CopyPlane(u, pu.rowInc, dstUV, ds, w, h / 2);
            } else if (pu.colInc == 2 && pv.colInc == 2 && u == v + 1 && pu.rowInc == pv.rowInc) {
                libyuv::NV21ToNV12(y, py.rowInc, v, pv.rowInc, dstY, ds, dstUV, ds, w, h);
            } else if (pu.colInc == 1 && pv.colInc == 1) {  // I420, YV12
                libyuv::I420ToNV12(y, py.rowInc, u, pu.rowInc, v, pv.rowInc, dstY, ds, dstUV, ds,
                                   w, h);
            } else {
                libyuv::CopyPlane(y, py.rowInc, dstY, ds, w, h);
                for (int r = 0; r < h / 2; r++) {
                    const uint8_t* ur = u + r * pu.rowInc;
                    const uint8_t* vr = v + r * pv.rowInc;
                    uint8_t* d = dstUV + r * ds;
                    for (int c = 0; c < w / 2; c++) {
                        d[2 * c] = ur[c * pu.colInc];
                        d[2 * c + 1] = vr[c * pv.colInc];
                    }
                }
            }
            break;
        }
        case C2PlanarLayout::TYPE_RGB:
        case C2PlanarLayout::TYPE_RGBA: {
            const C2PlaneInfo& pr = layout.planes[C2PlanarLayout::PLANE_R];
            const C2PlaneInfo& pb = layout.planes[C2PlanarLayout::PLANE_B];
            const uint8_t* r = data[C2PlanarLayout::PLANE_R];
            const uint8_t* b = data[C2PlanarLayout::PLANE_B];
            if (pr.colInc != 4 || pb.colInc != 4 || pr.allocatedDepth != 8) {
                ALOGE("unsupported RGB layout (pixel step %d)", pr.colInc);
                return false;
            }
            // libyuv names formats by 32-bit word order: bytes R,G,B,A are "ABGR"
            if (b == r + 2) {
                libyuv::ABGRToNV12(r, pr.rowInc, dstY, ds, dstUV, ds, w, h);
            } else if (r == b + 2) {
                libyuv::ARGBToNV12(b, pb.rowInc, dstY, ds, dstUV, ds, w, h);
            } else {
                ALOGE("unsupported RGB byte order");
                return false;
            }
            break;
        }
        default:
            ALOGE("unsupported input layout type %d", layout.type);
            return false;
    }

    // Rows below the picture up to the macroblock boundary are encoded and then cropped: repeat
    // the last row there, so they cost no bits.
    const int alignedH = mEncoder.alignedHeight();
    for (int row = h; row < alignedH; row++) {
        memcpy(dstY + size_t(row) * ds, dstY + size_t(h - 1) * ds, w);
    }
    for (int row = h / 2; row < alignedH / 2; row++) {
        memcpy(dstUV + size_t(row) * ds, dstUV + size_t(h / 2 - 1) * ds, w);
    }
    return true;
}

void HelloAvcEncoder::fail(const std::unique_ptr<C2Work>& work, c2_status_t status) {
    mSignalledError = true;
    work->result = status;
    work->workletsProcessed = 1u;
}

void HelloAvcEncoder::process(const std::unique_ptr<C2Work>& work,
                              const std::shared_ptr<C2BlockPool>& pool) {
    work->result = C2_OK;
    work->workletsProcessed = 0u;
    work->worklets.front()->output.flags = work->input.flags;
    if (mSignalledError) return;

    // graphicBlocks() returns a copy: keep the block here
    std::optional<C2ConstGraphicBlock> inputBlock;
    const C2ConstGraphicBlock* block = nullptr;
    if (!work->input.buffers.empty()) {
        const std::shared_ptr<C2Buffer>& in = work->input.buffers[0];
        if (!in || in->data().type() != C2BufferData::GRAPHIC ||
            in->data().graphicBlocks().empty()) {
            ALOGE("input is not a graphic buffer");
            fail(work, C2_BAD_VALUE);
            return;
        }
        inputBlock.emplace(in->data().graphicBlocks().front());
        block = &*inputBlock;
        // The producer (camera, GPU) may still be writing the frame; the hardware may read it
        // directly, so wait for the producer's fence first. A frame that does not get ready is
        // dropped, like one that cannot be mapped.
        const c2_status_t fenceErr = block->fence().wait(kFenceTimeoutNs);
        if (fenceErr != C2_OK) {
            ALOGE("input frame not ready: fence %d", fenceErr);
            work->workletsProcessed = 1u;
            return;
        }
    }

    if (!mStarted && !startEncoder()) {
        fail(work, C2_CORRUPTED);
        return;
    }

    // SPS and PPS go out once, as codec-specific data, before the first frame.
    if (!mCsdSent) {
        std::vector<uint8_t> headers = hello::MakeSpsPps(mHeader);
        std::unique_ptr<C2StreamInitDataInfo::output> csd =
                C2StreamInitDataInfo::output::AllocUnique(headers.size(), 0u);
        if (!csd) {
            fail(work, C2_NO_MEMORY);
            return;
        }
        memcpy(csd->m.value, headers.data(), headers.size());
        work->worklets.front()->output.configUpdate.push_back(std::move(csd));
        mCsdSent = true;
    }

    // Parameters that may change while encoding.
    {
        IntfImpl::Lock lock = mIntf->lock();
        std::shared_ptr<C2StreamBitrateInfo::output> bitrate = mIntf->getBitrate_l();
        std::shared_ptr<C2StreamFrameRateInfo::output> frameRate = mIntf->getFrameRate_l();
        std::shared_ptr<C2StreamRequestSyncFrameTuning::output> requestSync =
                mIntf->getRequestSync_l();
        mSyncInterval = mIntf->getSyncFramePeriod_l();
        lock.unlock();

        if (bitrate != mBitrate || frameRate != mFrameRate) {
            mBitrate = bitrate;
            mFrameRate = frameRate;
            configureRateControl();
        }
        if (requestSync != mRequestSync) {
            if (requestSync->value) {
                C2StreamRequestSyncFrameTuning::output clearSync(0u, C2_FALSE);
                std::vector<std::unique_ptr<C2SettingResult>> failures;
                mIntf->config({&clearSync}, C2_MAY_BLOCK, &failures);
                mForceIdr = true;
            }
            mRequestSync = requestSync;
        }
    }

    if (!block) {  // end of stream without a frame
        work->worklets.front()->output.buffers.clear();
        work->worklets.front()->output.ordinal = work->input.ordinal;
        work->workletsProcessed = 1u;
        return;
    }

    if (block->width() < mWidth || block->height() < mHeight) {
        ALOGE("input frame %ux%u is smaller than the configured %ux%u", block->width(),
              block->height(), mWidth, mHeight);
        fail(work, C2_BAD_VALUE);
        return;
    }

    hello::H1Encoder::DmabufFrame dmabuf;
    bool inPlace = false;
    if (!mEncoder.isOpen()) {
        // The first frame: read in place if it allows (later frames are checked one by one).
        const bool direct = mZeroCopy && dmabufFrame(*block, &dmabuf);
        if (!openHardware(direct) && !(direct && openHardware(false))) {
            fail(work, C2_CORRUPTED);
            return;
        }
        ALOGI("input %s", mEncoder.dmabufInput() ? "read in place" : "copied");
        mForceIdr = true;
    }
    if (mEncoder.dmabufInput()) {
        inPlace = dmabufFrame(*block, &dmabuf) && mEncoder.fits(dmabuf);
        if (!inPlace) {
            // Converted from now on. A new hardware session, so the next frame is an IDR.
            ALOGI("frame %" PRIu64 " cannot be read in place; copying from now on", mFrames);
            if (!openHardware(false)) {
                fail(work, C2_CORRUPTED);
                return;
            }
            mForceIdr = true;
        }
    }
    if (!inPlace) {
        C2GraphicView view = block->map().get();
        if (view.error() != C2_OK) {
            ALOGE("cannot map the input frame: %d", view.error());
            work->workletsProcessed = 1u;
            return;
        }
        view.setCrop_be(C2Rect(mWidth, mHeight));  // as in C2SoftAvcEnc (b/232396154)
        const double t0 = NowMs();
        if (!copyInput(view)) {
            fail(work, C2_BAD_VALUE);
            return;
        }
        mCopyMs += NowMs() - t0;
        mCopiedFrames++;
    }

    // Time this frame stands for, for the rate control, and whether it is due to be an IDR.
    const uint64_t ts = work->input.ordinal.timestamp.peekull();
    const double nominal = 1.0 / (mFrameRate->value > 0 ? mFrameRate->value : 30);
    double seconds = nominal;
    if (mHaveTimestamp && ts > mLastTimestampUs) {
        seconds = std::clamp((ts - mLastTimestampUs) / 1e6, nominal / 4, nominal * 4);
    }
    bool idr = mForceIdr || !mHaveTimestamp;
    const int64_t interval = mSyncInterval->value;
    if (interval == 0) {
        idr = true;
    } else if (interval > 0 && interval != INT64_MAX && mHaveTimestamp &&
               int64_t(ts - mLastIdrTimestampUs) >= interval - int64_t(nominal * 5e5)) {
        idr = true;  // within half a frame of the interval
    }

    int qp = mRc.frameQp(idr, seconds);
    const double target = mRc.lastTargetBits();
    const int clamp = mRc.lastClamp();
    const hello::H1Encoder::DmabufFrame* in = inPlace ? &dmabuf : nullptr;
    hello::H1Encoder::Frame frame;
    bool ok = mEncoder.encode(idr, qp, idr ? 0 : uint16_t(mFrameNum + 1), mIdrPicId, in, &frame);
    if (!ok) {
        // The coded buffer may have overflowed, or the previous frame failed: once more as an
        // IDR frame, 6 QP coarser (half the size).
        mErrors++;
        ALOGW("frame %" PRIu64 " failed (%s); again as IDR", mFrames, mEncoder.error().c_str());
        idr = true;
        qp = std::min(qp + 6, 51);
        ok = mEncoder.encode(true, qp, 0, mIdrPicId, in, &frame);
    }
    if (!ok) {
        ALOGE("encoding failed: %s", mEncoder.error().c_str());
        fail(work, C2_CORRUPTED);
        return;
    }

    // The hardware writes the slice from a start code; prepend one if this kernel does not.
    static const uint8_t kStartCode[4] = {0, 0, 0, 1};
    const bool hasStartCode = frame.size >= 4 && frame.data[0] == 0 && frame.data[1] == 0 &&
                              (frame.data[2] == 1 || (frame.data[2] == 0 && frame.data[3] == 1));
    const size_t outSize = frame.size + (hasStartCode ? 0 : 4);

    std::shared_ptr<C2LinearBlock> outBlock;
    // A fixed capacity lets the pool reuse its blocks.
    const uint32_t capacity = uint32_t(std::max(mEncoder.codedCapacity() + 4, outSize));
    c2_status_t err = pool->fetchLinearBlock(capacity, {C2MemoryUsage::CPU_READ,
                                                        C2MemoryUsage::CPU_WRITE},
                                             &outBlock);
    if (err != C2_OK) {
        ALOGE("cannot get an output block: %d", err);
        fail(work, err);
        return;
    }
    C2WriteView wView = outBlock->map().get();
    if (wView.error() != C2_OK) {
        ALOGE("cannot map the output block: %d", wView.error());
        fail(work, wView.error());
        return;
    }
    uint8_t* out = wView.base();
    if (!hasStartCode) {
        memcpy(out, kStartCode, 4);
        out += 4;
    }
    memcpy(out, frame.data, frame.size);

    std::shared_ptr<C2Buffer> buffer = createLinearBuffer(outBlock, 0, outSize);
    if (idr) {
        buffer->setInfo(std::make_shared<C2StreamPictureTypeMaskInfo::output>(
                0u /* stream id */, C2Config::SYNC_FRAME));
    }
    work->worklets.front()->output.buffers.clear();
    work->worklets.front()->output.buffers.push_back(buffer);
    work->worklets.front()->output.ordinal = work->input.ordinal;
    work->workletsProcessed = 1u;

    mRc.frameDone(idr, qp, outSize);
    const int type = idr ? 0 : 1;
    mQpSum[type] += qp;
    mQpFrames[type]++;
    mQpMin[type] = std::min(mQpMin[type], qp);
    mQpMax[type] = std::max(mQpMax[type], qp);
    if (clamp < 0) mAtMinQp++;
    if (clamp > 0) mAtMaxQp++;
    if (mTrace) {
        ALOGI("frame %" PRIu64 " %c qp %d%s: %zu bytes for %.0f, buffer %.0f bytes, %.1f ms, %s",
              mFrames, idr ? 'I' : 'P', qp, clamp < 0 ? " (min)" : clamp > 0 ? " (max)" : "",
              outSize, target / 8, mRc.bufferBits() / 8, frame.hardwareMs,
              inPlace ? "in place" : "copied");
    }
    if (idr) {
        mIdrPicId++;
        mFrameNum = 0;
        mLastIdrTimestampUs = ts;
        mIdrFrames++;
        mForceIdr = false;
    } else {
        mFrameNum++;
    }
    if (!mHaveTimestamp) mFirstTimestampUs = ts;
    mHaveTimestamp = true;
    mLastTimestampUs = ts;
    mFrames++;
    mBytes += outSize;
    mHardwareMs += frame.hardwareMs;
    if (frame.hardwareMs > mHardwareMaxMs) mHardwareMaxMs = frame.hardwareMs;
}

// The store's component list, see HelloComponentStore.cpp.
std::shared_ptr<C2Component> CreateHelloAvcEncoder(
        c2_node_id_t id, const std::shared_ptr<C2ReflectorHelper>& reflector) {
    return std::make_shared<HelloAvcEncoder>(id,
                                             std::make_shared<HelloAvcEncoder::IntfImpl>(reflector));
}

std::shared_ptr<C2ComponentInterface> CreateHelloAvcEncoderInterface(
        c2_node_id_t id, const std::shared_ptr<C2ReflectorHelper>& reflector) {
    return std::make_shared<SimpleInterface<HelloAvcEncoder::IntfImpl>>(
            HelloAvcEncoder::kName, id, std::make_shared<HelloAvcEncoder::IntfImpl>(reflector));
}

}  // namespace android

// SPDX-License-Identifier: Apache-2.0

#include "RateControl.h"

#include <math.h>

#include <algorithm>

namespace hello {

namespace {

// Starting point when nothing has been coded yet: QP 28 at 0.15 bit per pixel and frame, which is
// what the H1 produced for ffmpeg's testsrc2 at 720p (4.3 Mbit/s at 30 frames per second, CAVLC);
// 6 QP per factor of two from there.
constexpr double kRefBitsPerPixel = 0.15;
constexpr int kRefQp = 28;

// An IDR frame at the same QP as the P frames around it is several times larger.
constexpr double kInitialIdrToP = 6;

int clampi(int v, int lo, int hi) {
    return v < lo ? lo : v > hi ? hi : v;
}

}  // namespace

void RateControl::configure(const Config& c) {
    const bool restart = !mConfigured || c.width != mConfig.width || c.height != mConfig.height ||
                         c.mode != mConfig.mode;
    mConfig = c;
    if (mConfig.fps <= 0) mConfig.fps = 30;
    if (mConfig.minQpI > mConfig.maxQpI) mConfig.minQpI = mConfig.maxQpI;
    if (mConfig.minQpP > mConfig.maxQpP) mConfig.minQpP = mConfig.maxQpP;
    mConfigured = true;
    if (restart) {
        mHaveModel[0] = mHaveModel[1] = false;
        mLastQp[0] = mLastQp[1] = -1;
        mPrevQp = -1;
        mBuffer = 0;
    }
}

int RateControl::qpFor(int type, double targetBits) const {
    if (targetBits < 1) targetBits = 1;
    return int(lround(6.0 * log2(mComplexity[type] / targetBits)));
}

int RateControl::frameQp(bool idr, double seconds) {
    const Config& c = mConfig;
    const int type = idr ? 0 : 1;
    const int minQp = idr ? c.minQpI : c.minQpP;
    const int maxQp = idr ? c.maxQpI : c.maxQpP;
    if (seconds <= 0) seconds = 1.0 / c.fps;
    mFrameBudget = double(c.bitrate) * seconds;

    mLastTarget = 0;
    mLastClamp = 0;
    if (c.mode == Mode::kConstantQp || c.bitrate == 0) {
        return clampi(c.fixedQp, minQp, maxQp);
    }

    const bool cbr = c.mode == Mode::kConstant;
    if (!mHaveModel[1]) {
        // Nothing coded yet: estimate the P complexity from the budget per pixel.
        const double pixels = double(c.width) * c.height;
        const double bpp = std::max(mFrameBudget / std::max(pixels, 1.0), 1e-4);
        const double qp0 = kRefQp - 6.0 * log2(bpp / kRefBitsPerPixel);
        mComplexity[1] = mFrameBudget * exp2(qp0 / 6.0);
        mHaveModel[1] = true;
    }
    if (!mHaveModel[0]) {
        mComplexity[0] = mComplexity[1] * kInitialIdrToP;
        mHaveModel[0] = true;
    }

    int qp;
    if (idr) {
        // One step finer than the recent P frames, but no larger than a few seconds' worth of
        // budget (constant bitrate: a few frames' worth, to keep real-time latency down).
        const double cap = mFrameBudget * (cbr ? 4 : 10);
        qp = mLastQp[1] >= 0 ? mLastQp[1] - 1 : qpFor(1, mFrameBudget) - 1;
        qp = std::max(qp, qpFor(0, cap));
        mLastTarget = mComplexity[0] * exp2(-qp / 6.0);
    } else {
        // Pay the buffer back over the horizon.
        const double horizon = cbr ? 0.5 : 2.0;  // seconds
        double target = mFrameBudget - mBuffer * seconds / horizon;
        target = std::clamp(target, mFrameBudget * (cbr ? 0.25 : 0.2), mFrameBudget * (cbr ? 2 : 3));
        mLastTarget = target;
        qp = qpFor(1, target);
        // Steps against the previous frame, IDR included: a P frame right after a key frame that
        // had to be coded coarse would otherwise refine the whole picture at once and cost many
        // times its budget. Constant bitrate as Chromium's H264RateController::ClipInterFrameQP
        // (media/gpu/h264_rate_controller.cc): at most 1 finer, at least 3 coarser allowed (or up
        // to the middle of the QP range), which also damps QP swings on uneven content.
        if (mPrevQp >= 0) {
            qp = cbr ? clampi(qp, mPrevQp - 1, std::max(mPrevQp + 3, (minQp + maxQp) / 2))
                     : clampi(qp, mPrevQp - 3, mPrevQp + 3);
        }
    }
    if (c.maxFrameBytes) {
        // Keep the predicted size within half of the hardware's coded buffer.
        qp = std::max(qp, qpFor(type, c.maxFrameBytes * 8 * 0.5));
    }
    mLastClamp = qp < minQp ? -1 : qp > maxQp ? 1 : 0;
    return clampi(qp, minQp, maxQp);
}

void RateControl::frameDone(bool idr, int qp, size_t bytes) {
    const int type = idr ? 0 : 1;
    const double bits = double(bytes) * 8;
    if (mConfig.mode != Mode::kConstantQp && mConfig.bitrate) {
        const double x = bits * exp2(qp / 6.0);
        // Smooth P estimates over a few frames; an IDR frame stands mostly on its own.
        const double w = idr ? 0.7 : 0.5;
        mComplexity[type] = mHaveModel[type] ? (1 - w) * mComplexity[type] + w * x : x;
        mHaveModel[type] = true;

        mBuffer += bits - mFrameBudget;
        // Unused budget is not saved up without limit, and an old debt is forgotten eventually.
        const bool cbr = mConfig.mode == Mode::kConstant;
        mBuffer = std::clamp(mBuffer, -double(mConfig.bitrate) * (cbr ? 0.5 : 1.0),
                             double(mConfig.bitrate) * 2.0);
    }
    mLastQp[type] = qp;
    mPrevQp = qp;
}

}  // namespace hello

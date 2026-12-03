// SPDX-License-Identifier: Apache-2.0
//
// Frame-level rate control for the H1 encoder, which takes one QP per frame and has no rate
// control of its own in this driver.
//
// Model: a frame's size halves for every 6 steps of QP (the H.264 quantiser step doubles every
// 6 QP), so bits = X * 2^(-QP/6), where X is the frame's "complexity". X is tracked separately
// for IDR and P frames from the sizes the hardware returns. Each frame gets the budget
// bitrate x (its duration); the difference between spent and budgeted bits accumulates in a
// buffer that later P frames pay back over a horizon (short for constant bitrate, longer for
// variable bitrate). IDR frames are coded one QP finer than the P frames around them, limited in
// size so that a key frame does not stall a real-time stream. A P frame's QP moves only a few steps from the
// previous frame's (key frames included; constant bitrate: Chromium's limits, -1/+3).

#pragma once

#include <stddef.h>
#include <stdint.h>

namespace hello {

class RateControl {
public:
    enum class Mode { kConstantQp, kVariable, kConstant };

    struct Config {
        Mode mode = Mode::kVariable;
        uint32_t bitrate = 0;  // bit/s
        float fps = 30;
        uint32_t width = 0, height = 0;
        int fixedQp = 28;  // kConstantQp
        int minQpI = 0, maxQpI = 51;
        int minQpP = 0, maxQpP = 51;
        size_t maxFrameBytes = 0;  // the hardware's coded buffer
    };

    // Starts over unless only the bitrate, frame rate or QP limits changed.
    void configure(const Config& c);

    // QP for the next frame; seconds = the time the frame stands for (from timestamps).
    int frameQp(bool idr, double seconds);
    // After the hardware returned the frame.
    void frameDone(bool idr, int qp, size_t bytes);

    // For logs and tests.
    Mode mode() const { return mConfig.mode; }
    double bufferBits() const { return mBuffer; }
    // Of the last frameQp(): the bits it aimed at, and whether the QP limits cut the model's QP
    // (-1: raised to the minimum, 1: lowered to the maximum, 0: no).
    double lastTargetBits() const { return mLastTarget; }
    int lastClamp() const { return mLastClamp; }

private:
    int qpFor(int type, double targetBits) const;

    Config mConfig;
    bool mConfigured = false;
    double mComplexity[2] = {0, 0};  // [0] IDR, [1] P
    bool mHaveModel[2] = {false, false};
    int mLastQp[2] = {-1, -1};
    int mPrevQp = -1;  // the previous frame's, IDR or P
    double mBuffer = 0;        // bits spent beyond the budget so far (negative: saved)
    double mFrameBudget = 0;   // budget of the frame between frameQp() and frameDone()
    double mLastTarget = 0;
    int mLastClamp = 0;
};

}  // namespace hello

// SPDX-License-Identifier: Apache-2.0
//
// SPS and PPS for the H1 encoder's slices. The hardware writes slice headers that fix several
// SPS fields (16-bit frame_num, picture order count type 2, one reference frame, deblocking
// control present), so these headers must stay in step with the driver; see
// docs/logs/2026-12-03-h264-encode.md.

#pragma once

#include <stdint.h>

#include <vector>

namespace hello {

struct H264HeaderParams {
    uint32_t width = 0;
    uint32_t height = 0;
    bool cabac = false;     // Main profile; else Constrained Baseline
    int levelIdc = 40;      // level_idc, e.g. 31 for 3.1
    int picInitQp = 26;
    int chromaQpOffset = 0;
    // VUI video signal type; written only when signalType is true (ISO/IEC 23091-2 codes)
    bool signalType = false;
    bool fullRange = false;
    int primaries = 2;  // 2 = unspecified
    int transfer = 2;
    int matrix = 2;
};

// SPS then PPS, each with a 4-byte start code (Annex B).
std::vector<uint8_t> MakeSpsPps(const H264HeaderParams& p);

// The lowest level whose limits cover the frame size, frame rate and bitrate (Table A-1).
int H264LevelIdc(uint32_t width, uint32_t height, float fps, uint32_t bitrate);

}  // namespace hello

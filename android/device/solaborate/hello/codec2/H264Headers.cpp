// SPDX-License-Identifier: Apache-2.0
//
// Bit writer and SPS/PPS as in scripts/h264enc-test (checked with ffmpeg on 2026-12-03), with the
// level computed and the VUI carrying colour information instead of fixed timing. Section
// numbers refer to ITU-T H.264.

#include "H264Headers.h"

#include <stddef.h>

namespace hello {

namespace {

class BitWriter {
public:
    void bits(uint32_t value, int n) {
        while (n--) {
            if (mBits % 8 == 0) mBytes.push_back(0);
            if ((value >> n) & 1) mBytes.back() |= 0x80 >> (mBits % 8);
            mBits++;
        }
    }
    void flag(bool f) { bits(f ? 1 : 0, 1); }
    void ue(uint32_t v) {
        uint64_t x = uint64_t(v) + 1;
        int len = 0;
        while (x >> (len + 1)) len++;
        bits(0, len);
        for (int i = len; i >= 0; i--) bits((x >> i) & 1, 1);
    }
    void se(int32_t v) { ue(v > 0 ? 2 * uint32_t(v) - 1 : 2 * uint32_t(-v)); }
    void trailing() {  // rbsp_trailing_bits (7.3.2.11)
        bits(1, 1);
        while (mBits % 8) bits(0, 1);
    }
    const std::vector<uint8_t>& bytes() const { return mBytes; }

private:
    std::vector<uint8_t> mBytes;
    size_t mBits = 0;
};

// Start code, NAL header, payload with emulation prevention bytes (7.4.1).
void AppendNal(std::vector<uint8_t>* out, uint8_t header, const std::vector<uint8_t>& rbsp) {
    out->insert(out->end(), {0, 0, 0, 1, header});
    int zeros = 0;
    for (uint8_t b : rbsp) {
        if (zeros >= 2 && b <= 3) {
            out->push_back(3);
            zeros = 0;
        }
        out->push_back(b);
        zeros = b ? 0 : zeros + 1;
    }
}

}  // namespace

std::vector<uint8_t> MakeSpsPps(const H264HeaderParams& p) {
    const uint32_t mbw = (p.width + 15) / 16, mbh = (p.height + 15) / 16;
    BitWriter s;

    // seq_parameter_set_data (7.3.2.1.1)
    s.bits(p.cabac ? 77 : 66, 8);  // profile_idc: Main or Baseline
    s.flag(!p.cabac);              // constraint_set0: Baseline conformance
    s.flag(true);                  // constraint_set1: Main conformance (with set0: Constrained Baseline)
    s.bits(0, 6);                  // constraint_set2-5, reserved_zero_2bits
    s.bits(p.levelIdc, 8);
    s.ue(0);                       // seq_parameter_set_id
    s.ue(12);                      // log2_max_frame_num_minus4: 16-bit frame_num, as the hardware writes it
    s.ue(2);                       // pic_order_cnt_type 2: output order = decoding order
    s.ue(1);                       // max_num_ref_frames
    s.flag(false);                 // gaps_in_frame_num_value_allowed_flag
    s.ue(mbw - 1);                 // pic_width_in_mbs_minus1
    s.ue(mbh - 1);                 // pic_height_in_map_units_minus1
    s.flag(true);                  // frame_mbs_only_flag
    s.flag(true);                  // direct_8x8_inference_flag
    if (mbw * 16 != p.width || mbh * 16 != p.height) {
        s.flag(true);  // frame_cropping_flag; offsets in units of 2 pixels for 4:2:0
        s.ue(0);
        s.ue((mbw * 16 - p.width) / 2);
        s.ue(0);
        s.ue((mbh * 16 - p.height) / 2);
    } else {
        s.flag(false);
    }

    // vui_parameters (E.1.1)
    s.flag(true);   // vui_parameters_present_flag
    s.flag(false);  // aspect_ratio_info_present_flag (square pixels are the default)
    s.flag(false);  // overscan_info_present_flag
    s.flag(p.signalType);  // video_signal_type_present_flag
    if (p.signalType) {
        s.bits(5, 3);  // video_format: unspecified
        s.flag(p.fullRange);
        s.flag(true);  // colour_description_present_flag
        s.bits(p.primaries, 8);
        s.bits(p.transfer, 8);
        s.bits(p.matrix, 8);
    }
    s.flag(false);  // chroma_loc_info_present_flag
    s.flag(false);  // timing_info_present_flag: frame times come from the container
    s.flag(false);  // nal_hrd_parameters_present_flag
    s.flag(false);  // vcl_hrd_parameters_present_flag
    s.flag(false);  // pic_struct_present_flag
    s.flag(true);   // bitstream_restriction_flag: lets decoders output every frame at once
    s.flag(true);   // motion_vectors_over_pic_boundaries_flag
    s.ue(2);        // max_bytes_per_pic_denom
    s.ue(1);        // max_bits_per_mb_denom
    s.ue(16);       // log2_max_mv_length_horizontal
    s.ue(16);       // log2_max_mv_length_vertical
    s.ue(0);        // max_num_reorder_frames
    s.ue(1);        // max_dec_frame_buffering
    s.trailing();

    // pic_parameter_set_rbsp (7.3.2.2)
    BitWriter q;
    q.ue(0);               // pic_parameter_set_id
    q.ue(0);               // seq_parameter_set_id
    q.flag(p.cabac);       // entropy_coding_mode_flag
    q.flag(false);         // bottom_field_pic_order_in_frame_present_flag
    q.ue(0);               // num_slice_groups_minus1
    q.ue(0);               // num_ref_idx_l0_default_active_minus1
    q.ue(0);               // num_ref_idx_l1_default_active_minus1
    q.flag(false);         // weighted_pred_flag
    q.bits(0, 2);          // weighted_bipred_idc
    q.se(p.picInitQp - 26);  // pic_init_qp_minus26: slices code their QP relative to this
    q.se(0);               // pic_init_qs_minus26
    q.se(p.chromaQpOffset);  // chroma_qp_index_offset
    q.flag(true);          // deblocking_filter_control_present_flag
    q.flag(false);         // constrained_intra_pred_flag
    q.flag(false);         // redundant_pic_cnt_present_flag
    q.trailing();

    std::vector<uint8_t> out;
    AppendNal(&out, 0x67, s.bytes());  // nal_ref_idc 3, type 7 (SPS)
    AppendNal(&out, 0x68, q.bytes());  // nal_ref_idc 3, type 8 (PPS)
    return out;
}

int H264LevelIdc(uint32_t width, uint32_t height, float fps, uint32_t bitrate) {
    // Table A-1: level_idc, MaxMBPS, MaxFS, MaxBR (1000 bit/s for Baseline and Main, VCL)
    struct Limit {
        int idc;
        uint32_t mbps, fs, br;
    };
    static constexpr Limit kLimits[] = {
            {10, 1485, 99, 64},          {11, 3000, 396, 192},        {12, 6000, 396, 384},
            {13, 11880, 396, 768},       {20, 11880, 396, 2000},      {21, 19800, 792, 4000},
            {22, 20250, 1620, 4000},     {30, 40500, 1620, 10000},    {31, 108000, 3600, 14000},
            {32, 216000, 5120, 20000},   {40, 245760, 8192, 20000},   {41, 245760, 8192, 50000},
            {42, 522240, 8704, 50000},   {50, 589824, 22080, 135000}, {51, 983040, 36864, 240000},
    };
    const uint32_t mbw = (width + 15) / 16, mbh = (height + 15) / 16, fs = mbw * mbh;
    const double mbps = double(fs) * (fps > 0 ? fps : 30);
    for (const Limit& l : kLimits) {
        // A.3.1: a frame dimension may not exceed sqrt(8 * MaxFS) macroblocks
        if (fs <= l.fs && mbps <= l.mbps && uint64_t(bitrate) <= uint64_t(l.br) * 1000 &&
            uint64_t(mbw) * mbw <= 8ull * l.fs && uint64_t(mbh) * mbh <= 8ull * l.fs) {
            return l.idc;
        }
    }
    return 51;
}

}  // namespace hello

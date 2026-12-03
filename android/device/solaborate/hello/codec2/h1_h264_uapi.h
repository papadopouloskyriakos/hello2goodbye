/* SPDX-License-Identifier: GPL-2.0 WITH Linux-syscall-note */
//
// Copied declarations from the kernel's user-space API headers, so they keep the kernel's
// licence (as Android's own copies of kernel headers in bionic do). The syscall note allows
// programs to use them without becoming a derived work of the kernel.
//
// The parts of the stateless H.264 encoder interface that this service uses. The interface is an
// RFC that is not in mainline Linux, so Android's kernel headers (bionic) do not have it. These
// declarations must match the kernel the HELLO runs: include/uapi/linux/v4l2-controls.h and
// videodev2.h after the h264enc patches of rk3288-mainline-media (0001-0011, 0013), applied by
// kernel/build-test-kernel.sh. Field order and types are copied from there, so the layout is the
// same on 32-bit ARM.

#pragma once

#include <linux/v4l2-controls.h>
#include <linux/videodev2.h>
#include <stdint.h>

#ifndef V4L2_CID_STATELESS_H264_ENCODE_PARAMS
#define V4L2_CID_STATELESS_H264_ENCODE_PARAMS (V4L2_CID_CODEC_STATELESS_BASE + 8)
#define V4L2_CID_STATELESS_H264_ENCODE_RC (V4L2_CID_CODEC_STATELESS_BASE + 9)

#define V4L2_H264_NAL_CODED_SLICE_NON_IDR_PIC 1
#define V4L2_H264_NAL_CODED_SLICE_IDR_PIC 5

#define V4L2_H264_ENCODE_FLAG_ENTROPY_CABAC 0x01

struct v4l2_ctrl_h264_encode_params {
    // slice
    uint8_t slice_type;  // V4L2_H264_SLICE_TYPE_I or _P
    uint8_t pic_parameter_set_id;
    uint16_t frame_num;
    uint16_t idr_pic_id;
    uint8_t cabac_init_idc;
    uint8_t disable_deblocking_filter_idc;
    int8_t slice_alpha_c0_offset_div2;
    int8_t slice_beta_offset_div2;
    int32_t slice_size_mb_rows;
    // PPS: must match the PPS written by user space
    int8_t pic_init_qp_minus26;
    int8_t chroma_qp_index_offset;
    uint32_t flags;  // V4L2_H264_ENCODE_FLAG_*
    // NAL unit header
    uint8_t nal_reference_idc;
    uint8_t nalu_type;
    // timestamp of the source frame whose reconstruction is the reference (P frames)
    uint64_t reference_ts;
};

struct v4l2_ctrl_h264_encode_rc {
    uint32_t qp;  // frame QP; the RK3288 driver ignores the other fields
    uint32_t qp_min;
    uint32_t qp_max;
    int32_t mad_qp_delta;
    uint32_t mad_threshold;
    uint32_t cp_distance_mbs;
    uint32_t cp_target[10];
    int32_t cp_target_error[6];
    int32_t cp_qp_delta[7];
};
#endif

static_assert(sizeof(struct v4l2_ctrl_h264_encode_params) == 40, "encode params layout");
static_assert(sizeof(struct v4l2_ctrl_h264_encode_rc) == 116, "encode rc layout");

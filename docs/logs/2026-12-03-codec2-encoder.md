# 2026-12-03: hardware H.264 encoder for Android apps (Codec2)

Device: Android 17 from eMMC, SELinux enforcing, kernel with the H1 H.264 encoder patches
([2026-12-03-h264-encode.md](2026-12-03-h264-encode.md)).

## What was built

`android/device/solaborate/hello/codec2/` is a Codec2 service of its own,
`android.hardware.media.c2-service-hello`, with one component, `c2.hello.h264.encoder`. It runs
as `mediacodec`, like the Firefly port's decoder service, under a seccomp policy (AOSP's default
Codec2 policy plus a short list for the 32-bit time calls and the looper). The vendor codec list
puts it first for `video/avc` encoding, with the hardware flag set, so Android's media framework
uses it for recording.

- Hardware access: the H1 encoder's video node through the RFC stateless encoder interface of
  the kernel patches. The service writes SPS and PPS itself (sent once as codec-specific data),
  chooses IDR or P frames, and sets one QP per frame.
- Profiles: Constrained Baseline (CAVLC) and Main (CABAC), I and P frames, up to 1920x1088.
- Bitrate modes: variable (VBR) and constant (CBR), changeable while encoding; key frame on
  request and by interval.

### Reading frames in place

Android hands an encoder graphic buffers (from the camera, from a decoder, or from an app). The
service gives the hardware the buffer itself (DMA-BUF import, the two NV12 planes as two views
of the same buffer) when the buffer's row stride equals the width rounded up to 16 pixels, the
layout the H1 expects. The graphics allocator (minigbm) aligns rows to 64 bytes, so 640, 960,
1280 and 1920 pixels wide qualify. Other buffers are copied into the encoder's own buffers, as
before. The buffer handling follows AOSP's reference V4L2 Codec2 components
(`external/v4l2_codec2`): the DMA-BUF descriptor from the buffer handle, the plane offsets from
the mapped layout, one V4L2 buffer slot per DMA-BUF, and the producer's fence waited on first.

Switch for tests: `setprop debug.hello.c2enc.zerocopy false` copies every frame.
`setprop debug.hello.c2enc.trace true` logs one line per frame (QP, size, target, buffer level).

### Rate control

A frame-level model: a frame's size halves for every 6 QP, with separate complexity estimates
for IDR and P frames taken from the sizes the hardware returns, and a buffer of spent minus
budgeted bits that later P frames pay back. Changes to a P frame's QP are limited against the
previous frame, key frames included; for CBR with the limits of Chromium's H.264 rate controller
(`media/gpu/h264_rate_controller.cc`, `ClipInterFrameQP`): at most 1 finer, at least 3 coarser.
Key frames are coded one QP finer than the P frames around them, but no larger than 4 frames'
budget for CBR (10 for VBR), so that a key frame does not stall a real-time stream. QP stays
between 10 and 51.

The step limit came from a measurement: at 1 Mbit/s on the CTS River clip, a key frame that hit
its size limit was coded at QP 47 while the P frames around it ran at 38-42. The next P frame
went back to QP 39, had to refine the whole picture and took 30 KB for a 2.4 KB target; the
largest one-second window of the stream was 1.25 times the bitrate. With the limit: 1.07.

## Found on the way

- Screen recording crashed in `CCodec::createInputSurface`: the framework's default asks for an
  OMX input surface and this build has no OMX service. AOSP's reference boards set
  `debug.stagefright.c2inputsurface=-1`; `device.mk` does the same now.
- The service first opened the hardware when the first work item arrived. That item may carry
  no frame, so the whole session ran in copy mode. Now the hardware opens with the first frame.
- A seccomp rule for `mremap` in the service's own policy stopped the service from starting:
  AOSP's default policy already filters `mremap` by argument, and minijail names an argument
  filter's jump label after the syscall, so a second filtered rule for the same syscall is a
  duplicate label and the whole policy fails to load. Rolled back within minutes; the extra rule
  is gone and the policy file says why.
- The hardware H.264 decoder (`c2.firefly.h264.decoder`) advertises levels up to 4.1. The CTS
  1080p clips are level 5.0, so a player that picks its decoder by capability uses the software
  decoder for them; `codectest transcode` now picks the decoder that way.

## Results

| Test | Result |
|---|---|
| VTS Codec2 tests for the `hello` store (`vts_media_c2_v1_0_video_enc_test`, `VtsHalMediaC2V1_0TargetComponentTest`, `VtsHalMediaC2V1_0TargetMasterTest`) | 19, 13 and 7 tests passed; 4 temporal-layer tests skipped (the encoder offers no temporal layers) |
| In place against copied, `codectest encode` 1280x720 and 1920x1080 | Identical streams (same MD5); 0 frames copied in place; the copy took 11.2 ms per 720p frame |
| Camera app, 1280x720 recording, 70 s | 29.7 frames per second, no gap over 34 ms, the encoder service at 2.7 % CPU. Before (software encoder, same test): 27.5 frames per second, the encoder at about 207 % CPU and the CPU throttling at 69-70 C; now 54 C at full clock. Recording deleted |
| Chrome, WebRTC H.264 loopback (`scripts/webrtc-loopback`) | Chrome's hardware encoder path (`NdkVideoEncodeAccelerator`) chose `c2.hello.h264.encoder`: 960x540 at 27-29 frames per second (limited by bandwidth), 0 frames dropped, 0 encoder errors. With the software encoder before: 480x270 to 640x360 |
| CTS bitrate criteria, BirthdayHalfway 1080p, 300 frames, key frame every second | CBR 5, 8, 10 Mbit/s: largest one-second window 1.08 times the bitrate (limit 1.15). VBR 5, 8, 10, 25 Mbit/s: 1.08-1.19 (limit 2). Average within 1 % of the target |
| CTS quality criteria | BirthdayHalfway 1080p at 25 Mbit/s: lowest frame Y 36.9 dB, average (4 Y + U + V) / 6 = 43.0 dB. River 720p at 15 Mbit/s: lowest Y 34.7 dB, average 40.2 dB. Limits 30 and 35 dB |
| Call bitrates, CBR (not a CTS test) | River 720p at 1 and 2.5 Mbit/s: largest window 1.07 and 1.05; BirthdayHalfway 1080p at 2.5 Mbit/s: 1.11 |
| Synthetic test picture, 7 sizes and modes (`codectest encode`) | All streams decode without errors. Two land off target at the ends of the QP range: 1080p VBR 8 Mbit/s gives 2.5 Mbit/s (280 of 300 frames at the lowest QP: the picture needs no more), 720p CBR 500 kbit/s gives +78 % (298 frames at QP 51: the picture does not fit at any quality; the encoder does not drop frames) |

The CTS media tests (`CtsMediaV2TestCases`, `CtsVideoCodecTestCases`) themselves were not run:
their test apps target an old API level and Play Protect blocks installing them unless install
verification is switched off, which was not worth it for an encoder that the main meeting apps
do not use. `scripts/codectest transcode` and `scripts/codectest/rate-check.py` apply
the same clips, settings and pass limits as `VideoEncoderTargetBitrateTest` (largest one-second
window of the stream at most 1.15 times the target bitrate for CBR, 2 times for VBR) and
`VideoEncoderPsnrTest` (every frame at least 30 dB in Y, U and V; average of (4 Y + U + V) / 6 at
least 35 dB).

## Which apps use it

- Use it (seen): Chrome for a WebRTC call in H.264, the Camera app (MediaRecorder), screen
  recording.
- Use it (from their source, not seen): WebView, WebCodecs `avc1` and MediaRecorder to MP4 in
  Chrome; apps on Google's WebRTC library, such as Jitsi Meet, when a call uses H.264. On
  Android 10 and later that library takes any encoder flagged as hardware; the old list of
  Qualcomm and Exynos encoder names applies only to older Android versions.
- Probably: the Webex web client in Chrome, which usually sends H.264 (not tried).
- Do not: Google Meet (VP8, VP9, AV1), Zoom and Teams (their own software encoders). For these
  apps the hardware encoder changes nothing.

Chrome has no software fallback when its hardware encoder fails to start, so the encoder has to
start reliably: every test above starts and stops it many times.

## Not tested yet

- A real call with H.264 between two people (Jitsi Meet, or a browser call).
- Screen recording output checked for colour (it runs through the copy path).

Verified 2026-12-03.

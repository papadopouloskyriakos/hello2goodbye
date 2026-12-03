# 2026-12-03: video call load in the browser, and H.264 decoding for apps

Device: Android 17 from eMMC, SELinux enforcing, Chrome 158 from the Play Store.

## Method

A two-way video call puts one encoder and one decoder to work on each device. To measure that
on the HELLO alone, a page in Chrome opens the camera at 1280x720 and 30 frames per second and
sends it from one `RTCPeerConnection` to a second one in the same page. Both directions run on the
HELLO: the encoder for the outgoing picture and the decoder for the incoming one. The DevTools
protocol (over `adb forward` to `chrome_devtools_remote`) starts the call and reads
`getStats()` every 10 s: resolution and frame rate on both sides, which encoder and decoder
WebRTC chose, and why it lowered the quality (`qualityLimitationReason`). Script:
`scripts/webrtc-loopback/run.sh <video/VP8|video/H264> <seconds>` (Verified 2026-12-03).

For the test, Chrome got the camera permission and the command-line switch
`--use-fake-ui-for-media-stream` (read from `/data/local/tmp/chrome-command-line` on debuggable
builds), which accepts the page's camera request. Both were removed afterwards and the removal
was checked. No picture was saved. The camera's LED ring is on while the test runs.

## VP8 (Google Meet's usual codec in browsers)

Chrome encodes and decodes VP8 in software (libvpx). WebRTC starts at 480x270 and raises the
resolution step by step: 1280x720 at 15 frames per second (about 35-40 ms to encode a frame),
then the CPU limit took it back to 960x540 at 19-20 frames per second. No frame was dropped.

## H.264: the hardware decoder failed for apps

With H.264, Chrome encoded with Android's software encoder `c2.android.avc.encoder` and tried
the RK3288's hardware decoder (`c2.firefly.h264.decoder`, the first H.264 decoder in the list)
for the incoming picture. It failed on the first frame ("Failed to queue input buffer",
`MediaCodec.CodecException` 14), WebRTC switched to its fallback, which on Android has no H.264
decoder (`NullVideoDecoder`), and every received frame was dropped: the incoming picture would
have stayed black.

The cause was an SELinux denial in the codec service:

    avc: denied { read write } for comm="MediaCodec_loop" path="memfd:MessageQueue (deleted)"
      scontext=u:r:mediacodec:s0 tcontext=u:object_r:untrusted_app_34:s0 tclass=memfd_file

An app's `MediaCodec` gives the codec service message queues in shared memory that the app
created. With kernel patch 0008 a memfd carries the label of the process that created it, as
Android 17's policy expects. AOSP allows its own software codec service to use app memfds
(`system/sepolicy/private/mediaswcodec.te`), but the vendor codec domain `mediacodec`, in which
the Firefly port's hardware codec service runs, had no such rule. The earlier decoding test
([2026-12-03-video-decode.md](2026-12-03-video-decode.md)) ran as root into plain buffers and
never handed the service such a queue.

Fix: `android/device/solaborate/hello/sepolicy/hello_platform.te` allows `mediacodec` the same
access to app memfds that AOSP gives `mediaswcodec`. The vendor image differs from the installed
one only in the compiled policy and three build dates.

After installing it, the same H.264 test: Chrome decoded the incoming picture on the hardware
decoder (`ExternalDecoder (MediaCodecVideoDecoder)`), 1280x720 at 18-22 frames per second, then
following the sender down to 480x270 at 29; 2-3 frames dropped in total, all at the start; no
memfd denial. Sending stays limited by the software encoder: 1280x720 at 13-19 frames per
second, then 640x360 and 480x270 at 24-30. The camera checklist (two recordings with sound, Wi-Fi
scan, Bluetooth, Zoom starts) passed under the new policy.

## What this means for calls

- A 1:1 call at 720p in both directions is more than this CPU sustains in software; WebRTC
  settles at about 960x540 at 20 frames per second (VP8) or lower (H.264 sent in software).
  Call apps that use their own encoders (Zoom) behave differently; not measured yet.
- Receiving H.264 now uses the hardware decoder, which leaves the CPU to the encoder. Before the
  fix, any app that decoded H.264 to the screen through MediaCodec got the same failure.
- A hardware H.264 encoder (the RK3288 has one; mainline Linux does not drive it for H.264 yet)
  would lift the sending limit.

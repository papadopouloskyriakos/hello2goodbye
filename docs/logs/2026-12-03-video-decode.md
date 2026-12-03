# 2026-12-03: hardware H.264 decoding

Device: Android 17 from eMMC, SELinux enforcing. Tool: `scripts/codectest` (MediaCodec from the
command line, decoding into buffers without a display, as fast as the codec goes). Test clips:
synthetic `testsrc2` pictures made with ffmpeg/libx264 on the PC, 20 s at 30 fps each:
1920x1080 High profile 6 Mbit/s, and 1280x720 Main profile 3 Mbit/s.

## Codecs Android offers

```
dec c2.firefly.h264.decoder hw=true types=video/avc
dec c2.android.avc.decoder hw=false types=video/avc
enc c2.android.avc.encoder hw=false types=video/avc
(HEVC, VP8, VP9: software only, AOSP's c2.android.* and OMX.google.*)
```

The hardware decoder is listed first for `video/avc`, so apps that ask for "an H.264 decoder"
get it. There is no hardware encoder (see the encoder note in [../android-port.md](../android-port.md)).

## Decoding

| Clip | Codec | Frames | Speed | CPU (4 cores) |
|---|---|---|---|---|
| 1080p | `c2.firefly.h264.decoder` | 600 of 600 | 43.6-44.0 fps | 48 % |
| 1080p | `c2.android.avc.decoder` (software) | 600 of 600 | 32.1-33.1 fps | 72 % |
| 720p | `c2.firefly.h264.decoder` | 600 of 600 | 90.5 fps | not measured |
| 720p | `c2.android.avc.decoder` (software) | 600 of 600 | 63.4 fps | not measured |

That the hardware does the work: the Codec2 service logged `Using V4L2 media driver hantro-vpu
(6.18.60) for S264`, and the video decoder's interrupt (`ff9a0000.video-codec`, IRQ 62) counted
exactly 600 more after one 600-frame clip. The CPU figure for the hardware decoder is mostly the
copying of each decoded picture out to the test program; a player that hands pictures straight
to the display does not do that. Both decoders produced the same values at the sampled points
of the output.

Not tested here: playback to the screen in a video app or in a web page.

# codectest

A small command-line check of Android's video codecs, run on the device with `app_process`
(no app, no UI).

- `list`: H.264, HEVC, VP8 and VP9 codecs with their hardware flag;
- `decode <file> <codec name>`: decodes the video track of `<file>` with that codec into
  buffers (no display) as fast as it goes and prints frames per second.
- `encode <codec name> <w> <h> <frames> <bit/s> <out.h264> [cbr|vbr] [main|cb] [file.i420]`:
  encodes a moving test picture (or raw I420 frames from a file, repeated) to an H.264 file
  (Annex B, codec config first), with 30 frames per second of timestamps and a key frame every
  second; prints frames per second, key frames and the bitrate. Check the file with
  `ffmpeg -v error -i out.h264 -f null -`.
- `transcode <in.mp4> <encoder> <bit/s> <out.h264> [cbr|vbr] [main|cb] [frames]`: decodes the
  video track of `<in.mp4>` and encodes it with `<encoder>` (the source's timestamps, a key
  frame every second), as the CTS encoder tests do with their clips; prints frames, the
  bitrate and the speed. Used to check rate control and quality on real content.

`rate-check.py` checks streams made with `transcode` from the CTS clips against the bitrate and
quality limits of CTS `VideoEncoderTargetBitrateTest` and `VideoEncoderPsnrTest` (see its
header). The clips are in Google's `CtsVideoCodecTestCases` media package. Example for one
stream:

```
adb shell app_process -cp /data/local/tmp/codectest.dex /system/bin CodecTest transcode \
  /sdcard/AVICON-MOBILE-BirthdayHalfway-SI17-CRUW03-L-420-8bit-SDR-1080p-30fps.mp4 \
  c2.hello.h264.encoder 5000000 /data/local/tmp/bd-cbr-5000000.h264 cbr cb 300
adb pull /data/local/tmp/bd-cbr-5000000.h264 streams/
python3 rate-check.py streams/ clips/
```

Verified 2026-12-03 (see `docs/logs/2026-12-03-codec2-encoder.md`).

Build (on the build host, against the tree's SDK; Java 21 for `d8`):

```
A=~/hello-build/aosp; J=$A/prebuilts/jdk/jdk21/linux-x86
$J/bin/javac --release 11 -cp $A/prebuilts/sdk/current/public/android.jar -d cls CodecTest.java
PATH=$J/bin:$PATH $A/out/host/linux-x86/bin/d8 --min-api 28 --output . cls/*.class
mv classes.dex codectest.dex
```

Run:

```
adb push codectest.dex clip.mp4 /data/local/tmp/
adb shell app_process -cp /data/local/tmp/codectest.dex /system/bin CodecTest list
adb shell app_process -cp /data/local/tmp/codectest.dex /system/bin CodecTest decode /data/local/tmp/clip.mp4 c2.firefly.h264.decoder
```

Verified 2026-12-03 (see `docs/logs/2026-12-03-video-decode.md`).

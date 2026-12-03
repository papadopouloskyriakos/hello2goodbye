# codectest

A small command-line check of Android's video codecs, run on the device with `app_process`
(no app, no UI).

- `list`: H.264, HEVC, VP8 and VP9 codecs with their hardware flag;
- `decode <file> <codec name>`: decodes the video track of `<file>` with that codec into
  buffers (no display) as fast as it goes and prints frames per second.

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

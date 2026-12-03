# h264enc-test

Encodes raw NV12 frames to an H.264 file with the RK3288's hardware encoder (Hantro H1), through the
stateless encoder interface that the H.264 encoder patches of
[rk3288-mainline-media](https://github.com/ohayoyogi/rk3288-mainline-media) add to the kernel
(`kernel/build-test-kernel.sh` applies them). A test of the hardware path: constant QP, no rate
control. It writes the SPS and PPS itself; the hardware writes the slices.

Build on the build PC (the kernel tree of `build-test-kernel.sh --android` provides the headers):

    make -C <out>/work/linux-6.18.60 O=<out>/work/build ARCH=arm headers_install INSTALL_HDR_PATH=/tmp/khdr
    arm-linux-gnueabihf-gcc -static -O2 -Wall -Wextra -I/tmp/khdr/include -o h264enc-test h264enc-test.c

Run on the HELLO as root:

    adb push h264enc-test /data/local/tmp/
    adb shell su 0 /data/local/tmp/h264enc-test -w 1280 -h 720 -n 300 -q 28 -c -o /data/local/tmp/out.h264

- `-w`, `-h`: size (even, at least 128x128; the hardware works in 16x16 blocks, other sizes are
  cropped in the SPS).
- `-n` frames, `-q` QP (0-51), `-g` IDR interval, `-c` CABAC (Main profile; default CAVLC,
  Constrained Baseline), `-f` frame rate written into the stream.
- `-i file.nv12`: input frames (W x H luma rows, then interleaved chroma rows); without it a moving
  test pattern is generated, which is slow at 1080p (it limits the frame rate, not the encoder).

It prints the hardware time per frame. Check the result on a PC with
`ffprobe -count_frames out.h264` and `ffmpeg -v error -i out.h264 -f null -`.

Verified 2026-12-03 ([../../docs/logs/2026-12-03-h264-encode.md](../../docs/logs/2026-12-03-h264-encode.md)).

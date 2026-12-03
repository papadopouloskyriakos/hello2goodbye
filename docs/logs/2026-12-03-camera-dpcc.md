# 2026-12-03: hot pixels, defect pixel correction in the ISP

Device: Android 17 from eMMC, SELinux enforcing, the room dark (the camera's automatic exposure at
its limits: 3846 lines, analogue gain 22x).

## Why

`hello-camerad` set up exposure, white balance, black level and gamma in the RK3288 ISP, but not
its defect pixel cluster correction (DPCC). In a dark room at full gain the picture showed bright
single dots that stay in place: hot pixels of the sensor.

## Measurement

Frames straight from the ISP's main path, 1920x1080 NV12, with a static `v4l2-ctl` (from the
v4l-utils build of `kernel/build-test-kernel.sh`) as root:

```
v4l2-ctl -d /dev/video0 --set-fmt-video=width=1920,height=1080,pixelformat=NV12 \
    --stream-mmap=4 --stream-skip=90 --stream-count=4 --stream-to=dark.nv12
```

90 frames are skipped so that the automatic exposure has settled. On the PC, for each of the four
frames, pixels of the Y plane more than 24 above the median of their 5x5 neighbourhood are counted
as outliers; outliers at the same place in all four frames are fixed defects, the rest is noise.

## Change

DPCC stage 1 with three method sets, the sets of libcamera's rkisp1 tuning data
(`src/ipa/rkisp1/data/ov5640.yaml`, CC0-1.0), encoded the way libcamera's
`src/ipa/rkisp1/algorithms/dpcc.cpp` does. Not tuned for the IMX317.

## Result

| Run | Fixed outliers (in all 4 frames) | Outliers per frame |
|---|---|---|
| Without DPCC, after a reboot | 74, 70 | 300-312 |
| With DPCC (test build run by hand) | 27, 23 | 223-284 |
| With DPCC, installed (vendor image) | 24 | 244-261 |

About two thirds of the fixed defects are removed; random noise changes little. Recording with the
Camera app still works (two rounds, no errors), no SELinux denials for `hello-camerad`.

Two things learned on the way:

- Once a parameter buffer has switched DPCC on, the ISP keeps it on until a parameter buffer
  switches it off, also across streams and after the program that set it has exited. The first
  comparison was therefore wrong (the "without" run after the test still had DPCC on); the table
  uses runs after a reboot.
- A test binary on `/data` cannot be started as the `hello-camerad` service by bind-mounting it
  over `/vendor/bin/hello-camerad`: under SELinux enforcing, init may not switch into the
  service's domain for a file on a `nosuid` file system (`security_bounded_transition` denied).
  The test build was run by hand as root instead.

The rest of the image quality (colour matrix, lens shading, noise filter, sharpening) needs a lit
scene and was not looked at.

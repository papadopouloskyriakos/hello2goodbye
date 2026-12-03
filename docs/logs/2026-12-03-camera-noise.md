# 2026-12-03: noise reduction and sharpening in the camera pipeline

Device: Android 17 from eMMC, SELinux enforcing. Camera: IMX317 through the RK3288 ISP (Linux
`rkisp1`), 3A by `hello-camerad`. Frames stay private; only numbers are given here.

## Method

Before this step the project's camera tuning had been written ahead of reading the reference
implementations. This time the sources came first:

- Linux 6.18 `rkisp1` (`include/uapi/linux/rkisp1-config.h`, `rkisp1-params.c`): register
  fields, and what the driver writes when a block is configured or enabled;
- libcamera's rkisp1 algorithms (`src/ipa/rkisp1/algorithms/filter.cpp`, `dpf.cpp`, `ccm.cpp`,
  `lsc.cpp`): the open reference;
- Rockchip's camera engine for this ISP generation (`camera_engine_rkisp`,
  `rkisp/ia-engine/aaa/adpf/source/adpf.c` and `cam_ia_api/cam_ia10_engine_isp_modules.cpp`):
  how the vendor turns a module calibration into register values;
- the HELLO module's own calibration (`/system/etc/IMX317.xml` on the stock system) and Rockchip's
  published calibration for the same sensor on another module
  (`iqfiles/imx317-preisp_HJM5040A31700A_HJM5040A31700A.xml` in the same engine repository);
- for measurement method: Imatest's sharpness, noise and texture documentation and the Raspberry
  Pi camera tuning guide.

Rule for the result: the vendor calibration converted with the vendor's own code is the
baseline; measurements check it.

The colour matrix and lens shading encodings written earlier were checked against libcamera's
`ccm.cpp` (4.7 fixed point, clamped to -8...+7.99, 11 bits) and `lsc.cpp`
(gradient = round(32768 / sector size)); both match.

## The two blocks

- **DPF**, the denoising pre-filter: a bilateral filter on the raw Bayer data after the colour
  gains and lens shading, before demosaicing. The HELLO module's calibration has a DPF profile:
  a 17-point noise level curve (logarithmic spacing), the spatial sigma for green and for
  red/blue, and a gradient and offset for the strength against sensor gain. It is identical to
  Rockchip's calibration for the same sensor, so it is the sensor's default rather than a
  per-module measurement.
- **FLT**, the filter inside the demosaicing: below gradient thresholds it blurs, above them it
  sharpens. The HELLO's calibration has no filter settings. Rockchip's IMX317 calibration has a
  curve of denoise and sharpening levels against sensor gain (points at 1, 2, 4, 6 and 8x).

Conversion, as in Rockchip's engine:

- noise level curve: calibration value shifted right by 2 (the register has 10 bits);
- spatial weights: 16 * exp(-r^2 / (2 sigma^2)) for the engine's six kernel radii, rounded;
- strength: s = min(2, sqrt(gradient * gain) + offset), programmed as its inverse round(64 / s):
  64 at gain 1, 45 at 2x, 32 from 4x up; recomputed when the gain moves by more than 0.15;
- gain compensation from the colour gains and lens shading, 13x9 red/blue kernel, all four
  colour channels;
- filter levels: the point nearest to the sensor gain (gain clamped to 1-8x). Rockchip's file
  gives the levels one-based and the engine subtracts one; its denoise entry at 1x and 2x is 0,
  which the engine turns into an invalid level, so level 0 is used there. Resulting zero-based
  levels (denoise / sharpening): 0/7 at 1x and 2x, 0/5 at 4x, 1/4 from 6x up;
- filter register tables: Rockchip's (`cam_ia10_isp_flt_config`); libcamera's `filter.cpp` has
  the same values except two green stage-1 choices and the luminance weight word.

Driver details that matter: the filter's settings and its enable bit are written separately
(`rkisp1_flt_config` keeps the enable bit); the DPF strength has no enable and is written
whenever its block is flagged; the DPF mode bits are only ever set, never cleared, by a new
configuration, so the daemon keeps one mode. Like the colour matrix and lens shading, both
blocks keep their settings across streams, so the daemon switches them off explicitly when it
is told not to use them.

## Raw frames and the sensor's noise

To check the noise model, raw Bayer frames were taken from the ISP main path
([../../scripts/camera-iq/](../../scripts/camera-iq/)). The RK3288 writes them as 10-bit samples
MSB-aligned in big-endian 16-bit words (every sample's padding bits were zero under that
reading); the black level is 50 of 1023, and lens shading is not applied in this mode.

Up to 4x analogue gain the temporal variance rose with signal as expected (read noise about
0.3 DN^2 at 1x near black). From 8x up, and in the brightest areas at every gain, the room's
light sources varied between frames by far more than sensor noise, even after removing flicker
per row. A full noise model needs a static, flicker-free scene; it was not needed for this step,
because the conversion above takes the noise curve from the calibration.

## A/B on the device

A test build of the daemon ran by hand with different options; for each run 16 frames of
1920x1080 NV12 after 10 s of settling (`scripts/camera-iq/nrstats.py`). Room as before: dim,
warm light, sensor gain about 16x, so DPF inverse strength 32 and filter levels 1/4. Noise is the
temporal standard deviation per pixel, median over the flattest 30 % of the picture, in 8-bit
code values. The reference ran first and last; the two agree within 3 %.

| Variant | Y | Cb | Cr |
|---|---|---|---|
| neither block (as installed before) | 2.63 | 3.70 | 2.45 |
| DPF only | 1.03 | 3.24 | 1.82 |
| filter only, levels 1/4 | 3.49 | 2.56 | 1.63 |
| **DPF + filter by gain (installed)** | **1.06** | **2.06** | **1.24** |
| DPF + filter 1/2 | 0.89 | 2.18 | 1.26 |
| DPF + filter 2/4 | 0.87 | 2.06 | 1.20 |
| neither block, repeated at the end | 2.61 | 3.79 | 2.45 |

The DPF removes most of the luma noise; the filter's chroma stage removes the colour noise, and
its sharpening alone raises the luma noise. Together: luma noise -60 %, colour noise -44 % (Cb)
and -49 % (Cr), within the limits set before the run (luma at most 0.7x, colour at most 0.6x).

Detail and sharpness could not be judged from this scene: most of the picture was an
out-of-focus object close to the lens, and the detail measure differed by 28 % between the two
identical reference runs. Those frames were deleted (a person was partly in view).

## Installed

Vendor image with the new `hello-camerad` and a tuning file that adds the DPF profile; it
differs from the previous image in exactly these two files (280 files compared). After the boot:
SELinux enforcing, no denials, no ISP errors in the kernel log; while streaming the daemon reports
`DPF 32, filter 1/4` at 17.6x; the on-device checklist passed (two Camera app recordings with AAC
sound, Wi-Fi scan, Bluetooth on, Zoom starts). The checklist recordings were deleted.

Not done:

- sharpness and texture on a proper target (a slanted edge for MTF50P and overshoot, a dead-leaves
  pattern for texture loss), at low and at high gain. Rockchip's curve sharpens strongly at 1x
  and 2x (sharpening level 7 with no flat-area exemption), which is unchecked here;
- the effect on the encoded bitrate in a call;
- the daemon's start-up messages are lost from the 256 KiB main log buffer within a minute of
  boot; the 10-second status line carries the state.

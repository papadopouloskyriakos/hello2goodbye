# Camera image quality measurements

Small tools used to measure the HELLO's camera pipeline (IMX317 sensor, RK3288 ISP, Linux
`rkisp1`). Frames of a room are private: keep them on the machine that analyses them and delete
them afterwards. The scripts print numbers only.

- `rawcap.sh <out dir> <frames> <exposure>:<gain> ...` (on the device, as root): raw Bayer
  frames from the ISP main path at a fixed exposure (sensor lines) and analogue gain (128 = 1x).
  It stops `vendor.hello-camerad`, switches the ISP output and the main path resizer to
  `SRGGB10_1X10`, disables the self path link, and restores the normal YUV pipeline and the
  service at the end. Needs `media-ctl` and `v4l2-ctl` in `/data/local/tmp`. The RK3288 main
  path writes the 10-bit samples MSB-aligned in big-endian 16-bit words, not as the usual
  little-endian `RG10`. Verified 2026-12-03.
- `noiseprof.py <raw files>`: temporal noise against signal per Bayer channel from such stacks,
  with flicker removed per row, and a fit of shot and read noise over gain. Verified 2026-12-03
  (needs a static scene without changing light sources; see
  [../../docs/logs/2026-12-03-camera-noise.md](../../docs/logs/2026-12-03-camera-noise.md)).
- `nrstats.py <reference.nv12> <file.nv12>...`: temporal noise of Y, Cb and Cr in flat areas and
  a detail measure (gradient energy of the stack mean in textured areas) of NV12 1920x1080 frame
  stacks, for A/B comparisons of `hello-camerad` options (`-n dpf`, `-n flt`, `-F d:s`). The
  noise figure is robust; the detail figure needs a scene that does not change between the runs.
  Verified 2026-12-03.

NV12 stacks come from `v4l2-ctl -d /dev/video0 --set-fmt-video=width=1920,height=1080,pixelformat=NV12 --stream-mmap=4 --stream-skip=300 --stream-count=16 --stream-to=<file>`
while no app uses the camera.

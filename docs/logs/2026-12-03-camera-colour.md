# 2026-12-03: colour correction and lens shading from the camera's own calibration

Device: Android 17 from eMMC, SELinux enforcing. Camera: IMX317 through the RK3288 ISP (Linux
`rkisp1`), 3A by `hello-camerad`. Frames for the comparisons were taken with `v4l2-ctl` from the
ISP's main path (1920x1080 NV12) and stay private; only numbers are given here.

## Starting point

`hello-camerad` ran exposure, grey-world white balance, black level, gamma and defect pixel
correction. It set no colour correction matrix and no lens shading correction, so colours were
pale (the sensor's colour filters overlap; a matrix separates them again) and the corners were
darker and cyan-tinted (the lens loses more red than blue towards the edges).

## The stock calibration

The stock system has the camera module's calibration for Rockchip's camera engine in
`/system/etc/IMX317.xml`. That engine drove the same ISP block that `rkisp1` programs, and the
file's tables are in the hardware's own formats:

- per illuminant (A, D65, D50, D75, TL84, CWF, Horizon): the white balance gains under that
  light and a colour correction matrix (two saturation levels; the stock tables use the full one
  at every sensor gain);
- per illuminant and resolution: lens shading tables of 17x17 samples for R, Gr, Gb and B
  (1024 = 1.0, the centre is 1.0) with sector sizes for half the image, at full (100 %) and at
  reduced (70 %) vignetting correction; the stock engine went from 100 % at gain 1x to 70 % at 8x.

The samples are stored row by row: the left and right edges need much more correction than the
top and bottom middles, as expected for a 16:9 picture. For D50, D75 and Horizon the shading
tables run into the hardware's limit (4095, a gain of 4) along the edges, against about 2 for the
other lights; these three cannot be measurements, so they are left out (matrix included).

## Change

- `android/device/solaborate/hello/camera/make-camera-tuning.py` converts the stock file into a
  small text file for one resolution (1920x1080): A, D65, CWF and TL84 with their white balance
  gains, matrices and both shading tables. `android/extract-files.sh` runs it on the owner's own
  backup; the result goes to `/vendor/etc/hello-camera-tuning.txt` and is not distributed.
- `hello-camerad` loads that file. After each white balance step it weights the illuminants by
  how close the current gains are to theirs (a Gaussian in log gain), blends their matrices and
  shading tables, and picks the vignetting level from the sensor gain. It sends the matrix or the
  tables to the ISP only when they moved noticeably. Without the file, or with `-n ccm` /
  `-n lsc`, it switches the blocks off explicitly: the ISP keeps both until told, also when the
  daemon is replaced.

## Does the white balance still settle in the same place?

The matrices map grey to grey, so grey world should settle on the same gains with or without
them. Checked in the same scene (a dim room with warm light, sensor gain about 20x, so 70 %
vignetting correction), 15 s per variant, after a reboot:

| Variant | White balance gains R / B | Colourfulness (mean chroma) | Corner / centre brightness |
|---|---|---|---|
| installed daemon (neither) | 1.50 / 3.13 | 3.4 | 1.48 |
| matrix only | 1.46 / 2.95 | 7.6 | 1.48 |
| shading only | 1.49 / 3.15 | 3.4 | 1.58 |
| both | 1.44 / 3.06 | 7.8 | 1.58 |
| new daemon, no tuning file | 1.50 / 3.06 | 3.4 | 1.48 |

(The scene is not a flat field, so the brightness ratio only shows the change, not the
remaining vignetting.) The gains agree within a few percent. The matrix roughly doubles the
colour; the shading correction lifts the corners and makes them less cyan. Chroma noise in a flat
area roughly doubles with the matrix at this gain; on screen it is a fine grain.

## Installed

Vendor image with the new `hello-camerad` and the tuning file (it differs from the previous one
only in these two files and the build dates of three property files). After the boot: SELinux
enforcing, no denials for the daemon, the file labelled `vendor_configs_file`; while streaming the
daemon reports the blend, for example `light A 80% shading 70%`. The on-device checklist passed
(two Camera app recordings without errors, with AAC sound).

Not done: a check against a colour chart, sharpening and noise reduction (the ISP has both;
the stock file has noise reduction settings), and a bright room.

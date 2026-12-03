# 2026-12-03: camera picture follows the mounting (accelerometer)

Device: Android 17 from eMMC, SELinux enforcing. The HELLO can stand on a TV or hang upside down
under it; the stock system turned the picture in the second case. Here the same is done with:

- `hello-camerad` (`android/device/solaborate/hello/camera/hello-camerad.c`): reads the MMA8452's
  Z axis every 0.5 s from `/sys/devices/platform/ff160000.i2c/i2c-4/4-001d/iio:device*/` and sets
  `vendor.hello.camera.inverted` to 1 after three readings above +0.5 g, to 0 after three below
  -0.5 g. `persist.vendor.hello.camera.mount` (`auto`, `upright`, `inverted`) overrides the
  accelerometer, for example for a mounting at an angle.
- The external camera HAL (`android/aosp-patches/hardware-interfaces-0003-*`): while the property
  is 1, the ISP's NV12 frame is turned by 180 degrees in the same libyuv call that converts it to
  the HAL's internal frame, so preview, video and JPEG are all turned.
- SELinux: property type `vendor_hello_camera_prop`, set by `hello_camerad`, read by the camera HAL.

## Accelerometer at rest

Standing as usual on the bench:

```
/sys/bus/iio/devices/iio:device0/name: mma8452
in_accel_x_raw -44, in_accel_y_raw 20, in_accel_z_raw -1040, in_accel_scale 0.009577
```

Z = -1040 x 0.009577 = -9.96 m/s2, i.e. -1 g: gravity along -Z when standing, as on the stock
system. Hanging upside down gives +1 g.

## Test (06:31-06:33)

Not tested: turning the HELLO over by hand (nobody at the device). The override stands in for it:

| Step | `vendor.hello.camera.inverted` | Recording |
|---|---|---|
| after boot (accelerometer) | 0 | 1280x720, 181 frames in 6.74 s (26.9 fps), AAC 48 kHz |
| `setprop persist.vendor.hello.camera.mount inverted` | 1 | 1280x720, 178 frames in 6.77 s (26.3 fps), AAC 48 kHz |
| `setprop persist.vendor.hello.camera.mount auto` | 0, log: `camera mounted upright (accelerometer)` | |

The room was dark (mean brightness 2 to 3 of 255), so the pictures were compared by the sensor's
hot pixels, which stay at fixed places on the sensor. Frame at 2 s of each recording, the 40
brightest pixels of the upright frame looked up in the inverted frame (within 2 pixels): found at
the same place 0 of 40, at the place turned by 180 degrees, (1279 - x, 719 - y), 32 of 40. The
brightest pixel of each frame is the same hot pixel, moved exactly that way. (The coordinates are
left out here: a hot-pixel map identifies a camera.) No SELinux denial from the camera HAL or `hello-camerad`.

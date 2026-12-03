# 2026-12-03: camera sizes and video recording

Device: Android 17 from eMMC, AOSP external camera HAL (patched for the ISP's multi-planar NV12),
`hello-camerad` for the pipeline and 3A. App: AOSP Camera (`com.android.camera2`).

## Problem

Preview worked, but:

- Only 640x480 was advertised (`dumpsys media.camera`, `android.scaler.availableStreamConfigurations`),
  and the HAL logged `failed to get supported frame rates for format:NV12 w 1920 h 1080`.
- The first connect from the Camera app failed ("Can't connect to the camera", `-19`), and the
  video intent always did. CameraService logged `generated preview size list is empty` for the
  legacy camera API (API1), which the Camera app uses for video and tries first for photos.

## Causes

1. `external_camera_config.xml` was read only up to `<Provider>`. AOSP's loader
   (`ExternalCameraUtils.cpp`, `loadFromCfg`) returns early when `<Provider>` has no `<ignore>`
   element, so the whole `<Device>` section, including the FPS limits, was skipped. The HAL then
   used its defaults (640x480 at 30 fps, 1280x720 at 7.5 fps, 1920x1080 at 5 fps), and every size
   whose only frame rate (30 fps) exceeds its limit was dropped.
2. No `media_profiles_V1_0.xml` on the device. Without it the media framework's defaults cap
   video at CIF (352x288); API1 bounds its preview and video sizes by that, and with only 640x480
   left the list was empty.

## Fix

- `<ignore/>` (empty) inside `<Provider>`.
- `camera/media_profiles_V1_0.xml` in `/vendor/etc`: camcorder profiles 480p and 720p
  (H.264 + AAC 48 kHz mono at 30 fps), and encoder limits up to 1920x1080. 1080p recording is left
  out until its speed is measured.

## Result (boot of 2026-12-03 03:28 CET, no live changes)

```
android.scaler.availableStreamConfigurations (d000a): int32[36]
  [33 640 480 OUTPUT ] [35 640 480 OUTPUT ] [34 640 480 OUTPUT ]
  [33 1280 720 OUTPUT ] [35 1280 720 OUTPUT ] [34 1280 720 OUTPUT ]
  [33 1920 1080 OUTPUT ] [35 1920 1080 OUTPUT ] [34 1920 1080 OUTPUT ]
```

Camera app in video mode (`am start -a android.media.action.VIDEO_CAMERA`), recording started and
stopped with one tap each:

```
$ ffprobe VID_20261203_023127.mp4
stream|codec_name=h264|width=1280|height=720|avg_frame_rate=8280000/303187|duration=6.737489|nb_frames=184
stream|codec_name=aac|sample_rate=48000|channels=1|duration=6.848000|nb_frames=321
volumedetect: mean_volume -40.8 dB, max_volume -21.3 dB
```

About 27 fps, encoded in software (`c2.android.avc.encoder`).

## Known weakness

Starting a recording with the camera key (`input keyevent KEYCODE_CAMERA`) made the Camera app
start twice within 8 ms. CameraService then waited for the HAL to finish its in-flight requests
before adding the recording stream, timed out after 5 s (`waitUntilDrainedLocked: ... Connection
timed out (-110)`, "Stream 0 is active") and put the camera device into an error state until
the app was restarted. A HAL should drain within that time; not investigated yet.

Correction, later the same day: the double start was not the cause. The HAL gave up on its first
buffer request for the recording stream after 132 ms and then kept one set of buffers; see
[2026-12-03-camera-buffer-requests.md](2026-12-03-camera-buffer-requests.md).

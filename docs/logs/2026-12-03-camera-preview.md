# 2026-12-03: first camera preview in an Android app

Device state: Android 17 from eMMC, kernel built by `kernel/build-test-kernel.sh --android`
(patches 0001-0004, IMX317 driver with the I/O-domain wait), cold-booted. The camera service
listed one FRONT camera (`dumpsys media.camera`), but no app had opened it yet.

## 1. AOSP Camera app: "Can't connect to the camera"

```
adb shell am start -W -n com.android.camera2/com.android.camera.CameraLauncher
```

After the first-run dialog the app showed "Camera error: Can't connect to the camera".
Log (`logcat -b all`):

```
I ExtCamDevSsn: configureStreams: request stream 640x480
I ExtCamDevSsn: configureV4l2StreamLocked: V4L2 buffer size is 460800
W ExtCamDevSsn: configureV4l2StreamLocked: VIDIOC_STREAMON failed, wait 33ms and try again   (x15)
E ExtCamDevSsn: configureV4l2StreamLocked: VIDIOC_STREAMON ioctl failed: Broken pipe
E ExtCamDevSsn: V4L configuration failed!, format:NV12, w 640, h 480
E Camera3-Device: Camera 0: configureStreamsLocked: Unable to configure streams with HAL: Function not implemented (-38)
```

Kernel: `rkisp1 ff910000.isp: start pipeline failed -32` (EPIPE: a link failed validation).

## 2. Which link

Media graph (`media-ctl -d /dev/media0 -p`, static build pushed to `/data/local/tmp`):

```
imx317 3-001a             pad0  SRGGB10_1X10/1920x1080
rkisp1_csi                pad0  SRGGB10_1X10/800x600     <- not configured
rkisp1_isp                pad0  SRGGB10_1X10/1920x1080   pad2 YUYV8_2X8/1920x1080
rkisp1_resizer_mainpath   pad0  YUYV8_2X8/1920x1080      pad1 YUYV8_1_5X8/640x480
rkisp1_resizer_selfpath   pad0  YUYV8_2X8/800x600        <- not configured
```

With link-validation debug output on (`echo "file mc-entity.c +p" > .../dynamic_debug/control`)
and the CSI receiver set to 1920x1080 by hand, streaming the main path directly:

```
./v4l2-ctl -d /dev/video0 --set-fmt-video=width=640,height=480,pixelformat=NV12 --stream-mmap --stream-count=3
rkisp1 ff910000.isp: Link 'imx317 3-001a':0 -> 'rkisp1_csi':0 is valid
rkisp1 ff910000.isp: Validating pad 'rkisp1_resizer_selfpath':0
rkisp1 ff910000.isp: Link 'rkisp1_isp':2 -> 'rkisp1_resizer_selfpath':0 failed validation: -32
rkisp1 ff910000.isp: start pipeline failed -32
```

Starting a stream validates every enabled link the graph walk reaches, including the self path,
which nobody streams from but which the ISP output also feeds.

## 3. Fix, tested live

```
./media-ctl -d /dev/media0 -V '"rkisp1_resizer_selfpath":0 [fmt:YUYV8_2X8/1920x1080 crop:(0,0)/1920x1080]'
./v4l2-ctl -d /dev/video0 --set-fmt-video=width=640,height=480,pixelformat=NV12 --stream-mmap --stream-count=30 --stream-to=/data/local/tmp/f640.nv12
-> 13,824,000 bytes = 30 x 460,800 (640x480 NV12); frame 25 converted to PNG shows the room
```

AOSP Camera app relaunched: live preview on the HDMI screen (640x480 stream, 4:3 in a 16:9
layout), `Device 0 is open`. One `waitForBufferRequestDone: ... timeout` at stream start, after
which frames flowed. Focus is fixed (no lens motor), so near objects are soft.

## 4. Permanent fix

`hello-camerad` (`android/device/solaborate/hello/camera/hello-camerad.c`) now sets, in addition
to sensor -> ISP -> main path resizer: the CSI receiver's sink pad to the sensor format, and the
self path resizer's sink pad and crop to the ISP output size.

Verified 2026-12-03 02:33 CET from a boot of the rebuilt vendor image (reset through mask ROM and
our U-Boot, not a power cycle), with no media-ctl commands: the AOSP Camera app shows a live preview
and CameraService logs `Start camera streaming for com.android.camera2`. The app's first connect
after boot failed with `Failed to initialize camera "0": No such device (-19)`; its automatic retry
a second later succeeded. Cause of the first failure not yet known.

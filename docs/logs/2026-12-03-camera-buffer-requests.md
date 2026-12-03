# 2026-12-03: stopping a recording timed out (camera HAL buffer requests)

Device: Android 17 from eMMC, AOSP external camera HAL with
`android/aosp-patches/hardware-interfaces-0001-*`. App: AOSP Camera (`com.android.camera2`).

## Symptom

Some recordings could not be stopped. CameraService logged

```
E Camera3-Device: Camera 0: waitUntilDrainedLocked: Error waiting for HAL to drain: Connection timed out (-110)
E Camera2Client: stopRecording: Camera 0: Waiting to stop streaming failed: Connection timed out (-110)
E Camera2Client: stopRecording: Camera 0: Unable to return to preview
```

and the camera stayed in an error state until the app was restarted. The earlier log
([2026-12-03-camera-recording.md](2026-12-03-camera-recording.md)) blamed a double start from the
camera key; that was wrong. It happens with a single start.

## Reproduction (03:59, one start)

```
am start -W -a android.media.action.VIDEO_CAMERA; sleep 8
input keyevent KEYCODE_CAMERA          # start recording
input tap 1812 540                     # stop (shutter button)
```

At the start of the recording, right after the HAL started streaming at 1280x720:

```
03:59:32.918 I ExtCamDevSsn: configureV4l2StreamLocked: start V4L2 streaming 1280x720@30.000000fps
03:59:33.096 E ExtCamDevSsn: waitForBufferRequestDone: wait for buffer request finish timeout!
03:59:33.096 E ExtCamDevSsn: threadLoop: wait for BufferRequest done failed! res -1
03:59:33.110 W ExtCamDevSsn: threadLoop: Could not import buffer for stream 0
```

The recording itself went on; stopping it 80 s later failed as above (04:00:54).

## Cause

The HAL uses HAL buffer management: a request thread (`BufferRequestThread`) asks CameraService
for output buffers (`requestStreamBuffers`), and the output thread waits for it in
`waitForBufferRequestDone`. Upstream waits only 132 ms (`kReqProcTimeoutMs`, with a TODO noting
that the first buffers of a new stream can take much longer). The first buffers of the video
encoder's input surface take longer than that here. After the timeout:

- the request thread is still inside `requestStreamBuffers`; the buffers it receives later are
  left in `mPendingReturnBufferReqs`,
- the next request takes those instead of its own, and so does every later one: one set of
  buffers always stays with the HAL,
- `requestBufferStart` may replace `mBufferReqs` while the request thread is still writing to it.

When the recording stops, CameraService waits for all buffers to come back, which never happens.

CameraService bounds `requestStreamBuffers` itself: a stream's buffer wait is at least 3 s
(`Camera3Stream::kWaitForBufferDuration`), a dequeue 1 s (`Camera3OutputStream::kDequeueBufferTimeout`).

## Change: `android/aosp-patches/hardware-interfaces-0002-camera-external-buffer-request-wait.patch`

Applies on top of 0001.

- `waitForBufferRequestDone` waits until the request thread has finished the request (it
  empties `mBufferReqs` on every path), up to 4.5 s. A request that took longer than 132 ms is
  logged (`buffer request took N ms`).
- `requestBufferStart` refuses a new request while the request thread is still busy.
- If the 4.5 s run out anyway, the request is marked abandoned and the request thread gives the
  buffers it then receives back to CameraService (`returnStreamBuffers`). This path has not been
  triggered on the device.

## Test without flashing (04:06-04:12)

Built only `android.hardware.camera.provider-V1-external-service`; of the three files it produces
only `vendor/lib/camera.device-external-impl.so` differed from the device. Put in place for the
running system only (gone after a reboot):

```
chcon u:object_r:vendor_file:s0 /data/local/tmp/camj/camera.device-external-impl.so
mount -o bind /data/local/tmp/camj/camera.device-external-impl.so /vendor/lib/camera.device-external-impl.so
stop vendor.camera.provider-ext; start vendor.camera.provider-ext
```

Each round: force-stop the Camera app, open it in video mode, start with the camera key, stop
with a tap 8 s later, then count log lines.

| Library | Rounds | Slow buffer requests | Buffer request timeouts | Drain timeouts | Files saved |
|---|---|---|---|---|---|
| new | 10 | 2 (169 ms, 252 ms), each in the first round after a provider restart | 0 | 0 | 10, 4.7-5.1 MB |
| stock (control, same sequence) | 2 | (not logged by the stock HAL) | 1, in round 1 | 1, in round 1 | 1 (round 2) |

The slow first request after a provider restart is what the stock HAL cannot handle; with the
change it completes and the recording stops normally.

## Installed (04:17-04:21)

Rebuilt Android with the patch; only `vendor.img` was written (the build number in the fingerprint
is fixed, and the ramdisk did not change). Before writing, the image itself was checked: the
library in it has the tested checksum. Written and read back by
`android/update-emmc-partitions.sh`; `sys.boot_completed=1` 83 s after the eMMC was released.

After that boot, with no bind mount, 3 rounds as above:

```
round 1: drain-timeouts 0 bufreq-timeouts 0 stop-errors 0 slow-requests: 187 ms 135 ms
  import-errors 0 file 4808195 VID_20261203_042106.mp4
round 2: drain-timeouts 0 bufreq-timeouts 0 stop-errors 0 slow-requests:
  import-errors 0 file 4897429 VID_20261203_042131.mp4
round 3: drain-timeouts 0 bufreq-timeouts 0 stop-errors 0 slow-requests:
  import-errors 0 file 4908605 VID_20261203_042157.mp4
```

# 2026-12-03: sustained load, memory and app heap sizes

Device: Android 17 from eMMC, SELinux enforcing, case closed, standing on the desk. Load: the
AOSP Camera app recording 1280x720 video with sound for 15 minutes, the closest thing to a video
call that can be run without a second party. Script on the PC: start the recording, every 30 s
read the CPU and GPU temperatures, the CPU clock and the load average, stop the recording, then
count the video frames per minute of the file with `ffprobe` (the file was deleted afterwards).

## Where the CPU time goes

`top -H` during the recording (400% = all four cores):

| Thread(s) | CPU |
|---|---|
| AOSP software H.264 encoder (`c2.android.avc.encoder`, four threads) | about 207% |
| External camera HAL (frame conversion) | 40% |
| Camera app render thread | 14% |
| SurfaceFlinger | 8% |
| AAC encoder | 5% |

So 720p H.264 in software takes about half of the CPU. The RK3288's hardware encoder is not
available to Android yet (the kernel driver only does JPEG on this chip; see
[../android-port.md](../android-port.md)).

## Temperature and frame rate (mainline thermal limits)

The device tree inherits the mainline `rk3288.dtsi` CPU limits: throttling from 70 C, full
throttling from 75 C, critical at 90 C.

| Minute | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 | 11 | 12 | 13 | 14 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Video frames per second | 27.5 | 27.6 | 27.6 | 27.6 | 27.3 | 27.2 | 27.5 | 27.2 | 24.0 | 23.4 | 20.8 | 22.1 | 20.0 | 25.3 |

The CPU went from 50 C to 69 C in ten minutes at 1608 MHz, then the clock moved between 1416 and
1608 MHz to hold 69-70 C, and the frame rate dropped to 20-24 per second. Nothing failed: the app
kept recording, no errors in the log.

## Memory

During the recording: `MemAvailable` about 1.0 GB of 2.0 GB, swap (zram) 90 MB used.

`CmaFree` showed 6 MB of the 128 MB contiguous memory area. That turned out to be harmless: the
shared buffers of the camera and display path, summed per exporter from `/proc/*/fdinfo` (this
kernel has no DMA-BUF statistics in sysfs), were 29 buffers from the display driver (40.7 MiB)
and 29 small ones from the system heap (0.3 MiB). The display controllers, the ISP and the video
codec all sit behind IOMMUs (`/sys/kernel/iommu_groups`), so these buffers do not need contiguous
memory; the kernel lends the free part of the CMA area to ordinary movable pages, which is what
`CmaFree` showed.

## App heap sizes

The build inherited the Firefly port's heap profile for 1 GB devices
(`tablet-7in-hdpi-1024-dalvik-heap.mk`): an app's normal heap limit (`dalvik.vm.heapgrowthlimit`)
was 80 MB. The HELLO presents a 1920x1080 screen at 240 dpi, which Android classes as an
extra-large screen at high density, and for that CTS (`ActivityManagerMemoryClassTest`) expects at
least 96 MB. The HELLO has 2 GB, so the device now uses AOSP's 2 GB tablet profile
(`tablet-10in-xhdpi-2048-dalvik-heap.mk`): start 16 MB, limit 192 MB, large-heap apps 512 MB.

Result after installing the new vendor image:

- `getprop` shows 16m, 192m and 512m.
- The first boot took 112 s instead of about 52 s. ART records every `dalvik.vm.*` property in
  `/data/misc/apexdata/com.android.art/dalvik-cache/cache-info.xml`, so changing the heap sizes
  made `odrefresh` compile the boot image again (`init: Wait for property 'odsign.key.done=1'
  took 66619ms`). That happens once: the next boot took 53 s, with 2.4 s for that step.
- `MemAvailable` 20 s after boot: 1,108 MB (1,126 MB before).
- Camera checklist (two recordings with start and stop) passed, SELinux enforcing.

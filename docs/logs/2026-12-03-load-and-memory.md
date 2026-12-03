# 2026-12-03: sustained load, temperature limits, memory and app heap sizes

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

## Temperature limits as on stock

The stock firmware's device tree gives the CPU a target temperature of 80 C (`target-temp =
<0x50>` in its `clk_core` node), with the clock lowered in steps above it. The same recording
with the limits changed at runtime (`/sys/class/thermal/thermal_zone0/trip_point_0_temp` 75000,
`trip_point_1_temp` 80000; critical trip 90 C and hardware shutdown 95 C unchanged), starting
from 54 C:

| Minute | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 | 11 | 12 | 13 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Video frames per second | 27.3 | 27.6 | 27.4 | 27.1 | 27.4 | 27.4 | 27.4 | 27.3 | 27.3 | 27.3 | 27.3 | 27.3 | 27.3 |

The CPU levelled off at 73-75 C and stayed at 1608 MHz throughout; video gaps longer than 100 ms
went from 71 to 6. The device tree now sets these limits (`cpu_alert0` 75 C, `cpu_alert1` 80 C;
the compiled tree differs from the previous one in those two values only). After installing it,
the zone reports 75000, 80000 and 90000 from boot.

In both runs the end of the recording file did not parse cleanly (`ffprobe`: "partial file"; the
video packets stop 18 s and 88 s before the end of the file). Explained afterwards: the test
script, not the recording. The script copied the file to the PC with a 30 s time limit on
`adb pull`, which cut off files above about 490 MB. A third 15-minute run showed it: the file on
the device was 524.2 MB, the copy ended at about 491.0 MB (where `ffprobe` found a video sample
cut short: 22,730 of 22,734 bytes); the
recorder writes its index at the start of the file, so `ffprobe` still saw the full length.
The scripts now allow 10 minutes for the copy and print both sizes. A fourth 15-minute
recording, copied whole (529,171,933 bytes on both sides), parsed to the end: 24,821 video frames
in 898.6 s, 27.6 frames per second, audio 898.9 s.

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

## Load after a power cycle (cold boot)

Every load test before this one followed a software reboot, after which some chips keep the
state the previous run left them in. The owner unplugged the power for about 30 s and plugged it
back in (2026-12-03, 15:54).

- The reset status register (`CRU_GLB_RST_ST`, 0xff7601f8) read 0: a power-on reset, neither a
  software nor a watchdog reset. The persistent RAM log (pstore) was empty, so the run before had
  not ended in a kernel crash.
- Regulator registers read back over I2C as root (`i2cget -f -y 0 ...`):
  ACT8846 REG2 VSET0/VSET1 0x39/0x39 (3.3 V), REG3 0x14/0x14 (1.1 V), REG4 0x28/0x31 (2.0/2.5 V;
  the board drives VSEL high, so VSET1 applies: 2.5 V as on stock); CPU regulator (SYR827 at
  0x40) VSEL0 0xa7 = 1.2 V, enabled; GPU regulator (SYR828 at 0x41) VSEL0 0x93 = 0.95 V,
  enabled; both VSEL1 (suspend) 0x97 = 1.0 V.
- Load: four workers (`sha256sum /dev/zero`) for 300 s, logged every 10 s. The CPU ran at
  1.608 GHz and 1.35 V while it warmed from 55 to 75 C (about 250 s), then the 75 C trip point
  held it at 1.416-1.512 GHz and 1.2-1.35 V; the highest readings were 75.8 C (CPU) and 69.6 C
  (GPU). Uptime ran through without a break and Android stayed up.

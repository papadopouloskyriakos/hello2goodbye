# 2026-12-04: TV switched off and on

A meeting-room TV is switched off every evening, changes input, and may be off when the HELLO
starts after a power cut. Many TVs drop the HDMI hot-plug signal in standby or on another input,
so the HELLO sees the display disappear and come back. The bench monitor never did that.

## How Android 17 handles it here

drm_hwcomposer (`drm/DrmHwc.cpp`, `drm/ResourceManager.cpp`) re-reads the connectors on every
kernel hot-plug event (`HOTPLUG=1` from the DRM device). The primary display always exists: when
its connector is disconnected, the composer turns the output off and keeps the display as a
placeholder of 1024x768 ("headless mode"); when the connector returns, it attaches it to the
primary display again with the display's own modes.

## Bench test

The TV's hot-plug signal was simulated as root: the connector forced to disconnected and back
through sysfs, and the kernel's hot-plug event sent as a synthetic uevent, which the composer
reads like a real one:

```
echo off > /sys/class/drm/card0-HDMI-A-1/status        # TV gone (echo detect: back)
echo "change $(cat /proc/sys/kernel/random/uuid) HOTPLUG=1" > /sys/class/drm/card0/uevent
```

| Case | Result |
|---|---|
| TV off for 20 s, then on | Off: CRTC inactive, no plane, SurfaceFlinger at the 1024x768 placeholder. On: 1920x1080 at 60 Hz, picture plane back. SurfaceFlinger and the system server kept running (same process ids); no crash |
| Android's display stack started with no TV (composer restart, which restarts SurfaceFlinger and the framework), TV on 75 s later | Started at 1024x768 with the home screen on top; after the TV came on 1920x1080 at 60 Hz and the home screen laid out for 1920x1080 (screenshot checked, then deleted); no crash, no ANR |

While no TV is attached, apps see a 1024x768 screen; when it returns they get a configuration
change back to 1920x1080. The home screen handles that. Whether a meeting app keeps a running
call through it is not tested.

Not tested yet: a real TV in standby, on another input, and with the cable pulled; the HELLO
powered on while the TV is off (the kernel console and the boot animation then run without a
display, which the test above does not cover).

Verified 2026-12-04.

Correction (later the same night): the opening paragraph overstates how often this case happens.
Most TVs keep the hot-plug signal high in standby, and the driver keeps the output on while it is
high, so Android sees nothing at all; only a TV that drops the signal leads to the case tested
here. Forcing the connector in sysfs skips the driver's own hot-plug handling. Also, Android's rule
for a disconnected primary display is a placeholder with the last active mode, not 1024x768, so
that apps get no configuration change; see [2026-12-04-hdmi-mode.md](2026-12-04-hdmi-mode.md).

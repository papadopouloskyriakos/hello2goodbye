<p align="center">
  <img src="docs/img/banner.png" alt="hello2goodbye: a TV-top video call bar being given new software from a laptop" width="100%">
</p>

# hello2goodbye

Bringing the Solaborate HELLO (first generation) back to life after its cloud was switched off.

The HELLO is a TV-top video calling device from a 2016 Kickstarter: a 4K camera, a microphone
and an Android box in one bar, connected to a TV over HDMI. Its services were shut down around
March 2022 and the manufacturer no longer supports it. The hardware is fine; the software has
nowhere to log in to.

This project documents the device and works towards a current Android build for it, so the
units already in people's hands can be used for video calls again.

Not affiliated with Solaborate. Everything here was worked out on one unit owned by the author.

## What it looks like

<p align="center">
  <img src="docs/img/home.png" alt="The home screen on the TV: the time and date, the installed video call apps (Google Meet, Jitsi Meet, Microsoft Teams, Zoom) with the remote's focus on the first, today's video meetings, a field to join with a link or code, and buttons for the browser, all apps, Settings and a light screen" width="100%">
</p>

The home screen on the TV, made for a remote control (screenshot from the author's unit at
night: the background follows the time of day, and the screen is in dark mode). It lists the
video call apps that are installed, the day's meetings that have a meeting link (from the
device's Google calendar, when Google's apps are installed), and joins a meeting from a link or
code. The call apps are
the vendors' own Android apps; this project is not affiliated with them.

## Status

Verified 2026-12-03, on one unit: **Android 17 runs on the HELLO from its own eMMC**, on a mainline
Linux 6.18 kernel and a current U-Boot, with SELinux enforcing. Working: the camera (preview and
720p video with sound at 30 frames per second, also in long recordings), the microphone, HDMI
video at 1920x1080 on a PC monitor and, since 2026-12-05, on the owner's 4K TV (the TV switched
off and on is only simulated so far; see [docs/verification.md](docs/verification.md)), Wi-Fi on 2.4 and 5 GHz, Ethernet, hardware H.264 decoding and encoding, the LED ring (lit
while the camera is on, pulsing while Android starts, blinking while a call rings), a home screen
made for the remote, and the project's own boot logo. Bluetooth pairs with a PC. A new install
comes up ready on the first boot. The IR receiver
decodes the HELLO remote's codes, but no real button press has been tried yet. Google Meet,
Microsoft Teams, Zoom and Jitsi Meet install and start. A Google Meet call on the TV had sound both
ways ([2026-12-05-first-call-on-a-tv.md](docs/logs/2026-12-05-first-call-on-a-tv.md); the first try found
and fixed silence after a start from cold power); the
other apps have not made a call yet. Results per
component: [docs/verification.md](docs/verification.md). Release 1.0 is on the
[releases page](https://github.com/papadopouloskyriakos/hello2goodbye/releases) (verified
2026-12-06: installed on the author's unit with its installer, checked, and the unit put back;
[log](docs/logs/2026-12-06-release-1.0.md)). [docs/install.md](docs/install.md) explains how to
install it step by step, [docs/flashing.md](docs/flashing.md) how to build it yourself, and
[docs/android-port.md](docs/android-port.md) what is still missing and what was decided against.

Earlier steps, verified 2026-12-02:

- The hardware is identified (Rockchip RK3288, 2 GB RAM, 8 GB eMMC, Sony IMX317 camera).
  See [docs/hardware.md](docs/hardware.md).
- The device can be put into Rockchip flashing mode with the RES pinhole, without opening the
  case. See [docs/hardware.md](docs/hardware.md#flashing-mode).
- The whole eMMC can be backed up and verified over USB. See [docs/backup.md](docs/backup.md).
- The stock Android 5.1.1 can be opened up: network ADB with root, and the stock Android
  launcher instead of the dead Solaborate one. See [docs/stock-adb.md](docs/stock-adb.md).
- A current U-Boot and a mainline Linux 6.18 kernel can be started on the device from RAM, over
  USB, without writing anything to it. See [docs/ram-boot.md](docs/ram-boot.md).

## If you own a HELLO

**To install it, follow [docs/install.md](docs/install.md): step by step, from downloading the
release to the home screen on your TV.** You need a Linux PC, a USB A-to-A data cable, a pin for
the RES button, a USB mouse or keyboard for the first setup, and about an hour. The installer
first copies your HELLO's whole storage to the PC (your unit's calibration is in it), and
`restore.sh` puts your old system back from that copy.

Other ways, for the curious:

- Back up the stock system by hand: [docs/backup.md](docs/backup.md) (the installer does this
  for you).
- Open up the stock system with root adb: [docs/stock-adb.md](docs/stock-adb.md).
- Build Android 17 yourself: [docs/flashing.md](docs/flashing.md). A build needs a Linux PC with
  about 400 GB of free disk and 24 GB of RAM with 32 GB of swap, or more.

Reports from other units are welcome, especially a different board revision or stock firmware
version. Open an issue. Do not post serial numbers, MAC addresses or Wi-Fi details.

## Safety

- Back up before any write, and keep the backup off the device.
- Do not write the bootloader area unless you know how to recover the unit from mask ROM mode.
- This is a hobby project for an unsupported device. You do this at your own risk.

## Repository layout

    docs/install.md         installing the release, step by step
    docs/hardware.md        what is inside, ports, flashing mode
    docs/wiring.md          buses, GPIOs and power rails, for kernel work
    docs/backup.md          full eMMC backup over USB
    docs/stock-adb.md       ADB, root and a normal launcher on the stock system
    docs/ram-boot.md        U-Boot and mainline Linux from RAM, without flashing
    docs/android-port.md    the Android 17 port: plan, status, app compatibility
    docs/flashing.md        building and installing Android 17 on the eMMC
    docs/verification.md    hardware test matrix
    docs/fcc/               pointers to the public FCC filing
    docs/img/               images used by these pages
    docs/logs/              dated lab notes behind the documents above
    android/                AOSP device files, patches, build and install scripts
    bootloader/             U-Boot patch, configurations and build script
    kernel/                 HELLO device tree, kernel patches, configuration and build script
    scripts/                backup, RAM boot and test tools

## Prior art and credits

No earlier revival of this device was found. The port builds on other people's RK3288 work:

- [android-firefly-rk3288](https://github.com/hehuang139/android-firefly-rk3288): AOSP on a
  Firefly RK3288 with a mainline kernel.
- [rk3288-mainline-media](https://github.com/ohayoyogi/rk3288-mainline-media): camera capture
  and hardware H.264 encoding for RK3288 on a mainline kernel.
- [rkdeveloptool](https://github.com/rockchip-linux/rkdeveloptool): the Rockchip USB tool.

## Licence

Apache-2.0, see [LICENSE](LICENSE) and [NOTICE](NOTICE). No manufacturer firmware or
application is distributed here.

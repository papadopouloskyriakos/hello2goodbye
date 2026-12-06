# hello2goodbye for the Solaborate HELLO

Android 17 for the first-generation Solaborate HELLO (2017, RK3288), the video-call camera that
sits on a TV. It turns the HELLO into a meeting-room device for Zoom, Microsoft Teams, Google Meet,
Jitsi Meet and similar apps, on the TV it is plugged into. It has nothing to do with Solaborate,
which switched the HELLO's cloud service off in 2022.

Project, sources and the full list of what works: https://github.com/papadopouloskyriakos/hello2goodbye
(`docs/verification.md`). Step-by-step guide with troubleshooting: `docs/install.md` there.

**Installing erases the HELLO's built-in storage.** The installer first saves a copy of all of
it on your PC, and `restore.sh` puts it back. This has been done on one HELLO, the author's; other
units may differ (see "Risks").

## What you need

- A PC with Linux (x86-64), 11 GB of free disk space and these programs. On Debian or Ubuntu:
  `sudo apt install rkdeveloptool usbutils python3 e2fsprogs dosfstools util-linux parted xz-utils`
- A USB A-to-A cable (USB-A plug at both ends) and a pin or paper clip for the RES button.
- Optional, for Google Play and Google Meet: MindTheGapps for Android 17, 32-bit ARM, from
  https://github.com/MindTheGapps/17.0.0-arm/releases (the `.zip`, about 340 MB). Google's apps
  are not part of this release; the installer takes the core of that package (Google Play
  services, Play Store, calendar and contacts sync).

## Install

1. Unpack this release and open a terminal in its folder.
2. Run `sudo ./install.sh`, or with Google's apps
   `sudo ./install.sh --gapps ~/Downloads/MindTheGapps-17.0.0-arm-<date>.zip`.
3. Follow the screen: unplug the HELLO's power, connect the cable, hold RES while you plug the
   power in. The installer then
   - starts a small loader in the HELLO's memory that shows its storage to the PC as a disk;
   - copies the whole storage to `hello-backup-<date>/hello-emmc.img` (twice, compared);
   - takes the HELLO's own Wi-Fi and Bluetooth firmware, its Wi-Fi calibration and its camera
     calibration out of that system and adds them to the new one (these files belong to the
     HELLO's makers and are not in this release);
   - asks before it erases anything, writes the new system and reads every part back;
   - restarts the HELLO.
4. Unplug the USB cable. The first start takes about 5 minutes and ends on the home screen.
5. Choose the Wi-Fi network, the time zone and the language in Settings (on the home screen:
   Settings). Use a USB mouse, keyboard or air-mouse remote: the HELLO's own infrared remote has
   not been tried on hello2goodbye yet.

With Google's apps: add your Google account in Settings (accounts). Google Play may refuse
to work ("This device isn't Play Protect certified") until you register the device's Google
Services Framework ID at https://www.google.com/android/uncertified (the page explains how to
find the ID); it can take a day.

## Going back

`sudo ./restore.sh hello-backup-<date>/hello-emmc.img` writes the copy back, exactly as it was:
the stock system with its bootloader, or what was on it before. Unplug the USB cable before the
HELLO starts the stock system: it switches that port to host mode and puts 5 V on the cable.

## Good to know

- **No automatic updates.** A new release is installed the same way; the installer then takes
  the manufacturer files from the installed hello2goodbye instead of the stock system. User data
  (accounts, apps) does not survive a reinstall.
- **adb is off.** Switch it on in Settings > System > Developer options (first tap "Build
  number" seven times in Settings > About). `--adb-key ~/.android/adbkey.pub` switches it on from the
  first start for that one computer, over USB and over the network (port 5555). adb asks on the
  TV screen before it accepts any other computer. The release is a userdebug build with
  `ro.debuggable=0`: `adb root` is refused, and so is `adb shell su` ("su: setgid failed";
  seen 2026-12-06), so adb gives no root. (Whoever can hold RES with a PC attached can replace
  the whole system anyway: there is no verified boot.)
- **Signed with the project's own release keys**, not Android's public test keys.
- No setup wizard and no lock screen: it is a shared meeting-room device. Anyone with the remote
  can use the accounts signed in on it.
- The HELLO's microphone, camera and TV sound are set up for calls; the call apps' own echo
  cancelling does the rest. The TV's sound settings matter: a "Game" or "PC" picture mode and
  sound effects off give the shortest delay.

## Risks

- Tested on one unit. Before you install, you can check that your HELLO behaves like the
  author's without writing anything: `docs/ram-boot.md` in the project runs the bootloader and
  Linux from memory.
- The installer and `restore.sh` were run on the author's unit while it ran an earlier
  hello2goodbye (2026-12-06), so the manufacturer files came from that system. Taking them from
  the stock system was checked on a copy of the author's stock eMMC (the same files, byte for
  byte), not on a unit.
- If the new bootloader fails on a unit before it can be reached over USB, holding RES at power
  on still gives the chip's own USB mode on the author's unit (verified); if that also fails, the
  way back needs the case opened.

## Licences

hello2goodbye is Apache-2.0 (`licenses/`). The images contain Android (AOSP, mostly Apache-2.0),
Linux and U-Boot (GPL-2.0: their exact sources are published next to this release), FFmpeg
(LGPL-2.1, built from the revision and patch named in `SOURCES.txt`), Mesa and other open-source
parts under their own licences, and Rockchip's memory set-up and USB loader
(`licenses/rockchip-rkbin-LICENSE`). `SOURCES.txt` names every source revision.

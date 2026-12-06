# Installing hello2goodbye on your HELLO, step by step

This guide takes you from a HELLO (first generation) and a Linux PC to the hello2goodbye home
screen on your TV, with the ready-made release. You do not need to build anything.

- **It erases the HELLO's built-in storage.** The installer first saves a complete copy of it on
  your PC, and `restore.sh` writes that copy back if you want your old system again.
- **Allow about an hour.** Most of it is copying and checking; you only act at the start and
  the end.
- **Tested on one unit, the author's** (2026-12-06,
  [logs/2026-12-06-release-1.0.md](logs/2026-12-06-release-1.0.md)). That unit ran an earlier
  hello2goodbye, not the stock system. Installing over the stock system was checked on a copy of
  the author's stock storage, not on a unit. If you are the first to install over stock, please
  report how it went (an issue on GitHub; no serial numbers, MAC addresses or Wi-Fi details).

## What you need

- The HELLO with its power adapter, and a TV or monitor on its HDMI port.
- A PC with Linux on an ordinary Intel or AMD processor (x86-64), for example Ubuntu 24.04 or
  Debian 12, with 11 GB of free disk space and an internet connection. The installer does not
  run on Windows or macOS.
- A USB A-to-A cable: USB-A plugs at both ends, made for data (a charge-only cable does not
  work).
- A pin or a straightened paper clip, for the RES button.
- A USB mouse or keyboard, or an air-mouse remote with a USB receiver, for the first setup
  (choosing the Wi-Fi network and typing its password). The HELLO's own infrared remote is not
  a substitute: its buttons have not been tried on hello2goodbye yet.
- Optional: Google's apps, if you want Google Play and Google Meet (step 3).

## Step 1: Install the tools on the PC

Open a terminal and run:

    sudo apt update
    sudo apt install rkdeveloptool usbutils python3 e2fsprogs dosfstools util-linux parted xz-utils

`rkdeveloptool` talks to the HELLO's chip over USB. It is a normal package on Ubuntu 24.04 and
Debian 12 (checked 2026-12-06); the author's install used Ubuntu 24.04's package.

## Step 2: Download the release and check it

From the project's [releases page](https://github.com/papadopouloskyriakos/hello2goodbye/releases),
download `hello2goodbye-1.0.tar` (about 530 MB) and `SHA256SUMS` into the same folder, for
example `Downloads`. Then:

    cd ~/Downloads
    sha256sum -c --ignore-missing SHA256SUMS

It must print `hello2goodbye-1.0.tar: OK`. If it prints anything else, download the tar again.
Unpack it and go into its folder:

    tar -xf hello2goodbye-1.0.tar
    cd hello2goodbye-1.0

## Step 3 (optional): Google's apps

Google's apps are not part of the release; the installer can add them from MindTheGapps, a
package you download yourself. You need them for Google Play and Google Meet. Without them,
apps such as Zoom can still be installed from their makers' sites (see "Apps" below).

From https://github.com/MindTheGapps/17.0.0-arm/releases download the newest
`MindTheGapps-17.0.0-arm-<date>.zip` (about 340 MB; it must be the `17.0.0-arm` one, for
Android 17 on 32-bit ARM) into `Downloads`.

## Step 4: Run the installer

In the `hello2goodbye-1.0` folder, run one of these:

    sudo ./install.sh
    sudo ./install.sh --gapps ~/Downloads/MindTheGapps-17.0.0-arm-<date>.zip

(Write the zip's real file name instead of `<date>`; the Tab key completes it.)

The installer checks its own files, then asks you to connect the HELLO:

1. Unplug the HELLO's power.
2. Connect the cable to one of the two USB-A ports on the back of the HELLO and to the PC,
   preferably to a port on the PC itself rather than a hub. The back of the HELLO has, from left
   to right: USB-A, the RES pinhole, USB-A, HDMI, power, Ethernet, the microSD slot and the power
   button.
3. Push the pin into the RES hole (between the two USB-A ports) until you feel the button, keep it
   pressed, plug the power in, and keep holding for 3 seconds. Then let go.

The TV stays dark now; that is normal. Only one of the two USB-A ports works for this. If the
installer is still waiting after a minute, unplug the power, move the cable to the other USB-A
port, and repeat from 3 (the installer waits 2 minutes; if it gives up with "no HELLO on USB",
start it again).

From here the installer works on its own:

- It starts a small loader in the HELLO's memory, which shows the HELLO's storage to the PC as
  a disk. The installer checks that this disk has the model name and the exact size of the
  HELLO's storage, so it cannot write to one of your PC's disks.
- It copies the whole storage into the folder `hello-backup-<date>`, twice, and compares the
  two copies. It says "about 10 minutes"; on the author's PC, through a USB hub, it took 24.
- It takes your HELLO's own Wi-Fi and Bluetooth firmware, its Wi-Fi calibration and its camera
  calibration from that copy and adds them to the new system. These files belong to the HELLO's
  makers and are not in the release.
- It asks:

      Erase the HELLO (/dev/sdX) and install hello2goodbye? Type yes:

  Type `yes` and press Enter. Anything else stops the installer without writing.
- It writes the new system (about 7 minutes), reads every part back and compares it.
- It prints `Done`, and the HELLO restarts by itself. **Unplug the USB cable now.**

**Keep the `hello-backup-<date>` folder** (about 8 GB, inside `hello2goodbye-1.0`). It is the
only way back to your old system, and the only other copy of your unit's calibration.

## Step 5: First start and setup

1. The first start takes about 5 minutes: the hello2goodbye logo, then the boot animation, then
   the home screen.
2. Plug the USB mouse, keyboard or remote receiver into one of the HELLO's USB-A ports (if it
   does not react, try the other port).
3. On the home screen open **Settings** and choose your Wi-Fi network. Set the time zone and
   language there as well (a new install starts on GMT and English).
4. With Google's apps: add your Google account in Settings (accounts), then open the Play Store.
   If Google Play says "This device isn't Play Protect certified", register the device's Google
   Services Framework ID at https://www.google.com/android/uncertified (that page explains how
   to find the ID); it can take up to a day before Play works. Not tested on the release.

## Apps

The home screen shows the video call apps that are installed. These were installed and started
on the author's unit: Google Meet, Microsoft Teams, Zoom and Jitsi Meet (from Google Play). A
Google Meet call with sound both ways was made on a TV; calls with the other apps were not
tried. Webex has no app for this processor; use it in the browser.

Without Google's apps, install apps from files their makers offer, for example Zoom from
https://zoom.us/client/latest/zoom.apk. The easiest way is adb from your PC: run the installer
with `--adb-key ~/.android/adbkey.pub` (adb is then on for that PC only), then
`adb install zoom.apk`. Without that option adb is off until you switch it on in Settings >
System > Developer options.

For calls, set your TV's picture mode to "Game" or "PC" and switch its sound effects off: that
gives the shortest delay, which helps the apps cancel the echo.

## If something goes wrong

- **"no HELLO on USB"**: use the other USB-A port on the HELLO, a port directly on the PC, a
  different A-to-A cable (some carry only power), and hold RES while plugging the power in.
- **"the two reads of the eMMC differ"**: usually the cable or a hub. Start again; nothing has
  been written yet.
- **"neither the stock system nor hello2goodbye on the eMMC"**: your HELLO holds some other
  system. Nothing has been written. The installer can take the four manufacturer files from a
  folder instead (`--files`, see the top of `install.sh`); ask in an issue if you need help.
- **The installer stopped while writing, or the HELLO does not reach the home screen within
  15 minutes**: put your old system back as below.
- **Any other error**: nothing has been written unless the installer had already printed
  "Writing". Start it again with a new folder for the copy: `--backup-dir <new folder>`.

## Going back to your old system

    sudo ./restore.sh hello-backup-<date>/hello-emmc.img

Connect the HELLO the same way as in step 4. `restore.sh` checks the copy, asks (type `yes`),
writes the whole storage back exactly as it was and compares it (21 minutes through a USB hub on
the author's PC). Then **unplug the USB cable first**, and only then unplug and replug the HELLO's
power: the stock system switches that USB port to host mode and puts 5 V on the cable, so it must
not start with a PC connected. Verified 2026-12-06 on the author's unit (back to the earlier
hello2goodbye it ran, not to stock).

## Good to know

- No automatic updates. A new release is installed the same way; accounts and apps do not
  survive a reinstall.
- There is no setup wizard and no lock screen: it is a shared meeting-room device, so anyone
  with the remote can use the accounts signed in on it.
- More about the release (what is in it and what is not, licences): the `README.md` inside the
  release, and [../android/release/README.md](../android/release/README.md). What works, per
  part of the hardware: [verification.md](verification.md). Building it yourself:
  [flashing.md](flashing.md).

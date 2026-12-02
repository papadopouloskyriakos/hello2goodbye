# Installing the new build

There is no build to install yet. This page will hold the instructions once there is one.
See [android-port.md](android-port.md) for where the work stands.

What you can do today:

- Back up your unit: [backup.md](backup.md).
- Open up the stock system: [stock-adb.md](stock-adb.md).

## How installation is expected to work

This is the plan, not a tested procedure.

1. **Try it from a microSD card first.** The first releases are meant to boot from a card in
   the HELLO's microSD slot and leave the eMMC, and with it the stock system, untouched.
   Remove the card and the device is as it was.
2. **Install to the eMMC later**, with `rkdeveloptool` in flashing mode, the same way the
   backup is made. This replaces the stock system. It will require a verified backup and a
   tested way back.
3. **Bring your own firmware files.** The Wi-Fi firmware and calibration and similar files
   belong to the manufacturer and are not distributed here. The installer will take them from
   your own backup.

## What will be published with a release

- The images, with checksums.
- The exact commands, each marked "Verified" with a date or "Not tested".
- A list of what works and what does not on that release.
- The way back to stock.

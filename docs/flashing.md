# Installing the new build

There is no release to install yet. The procedure below builds Android 17 yourself and runs it
from a microSD card, leaving the eMMC and the stock system untouched. Not tested end to end yet:
the build and the card writing work (2026-12-02); the first boot on the device is pending.
See [android-port.md](android-port.md) for where the work stands.

What you can do today:

- Back up your unit: [backup.md](backup.md).
- Open up the stock system: [stock-adb.md](stock-adb.md).
- Run U-Boot and mainline Linux from RAM: [ram-boot.md](ram-boot.md).

## Android 17 from a microSD card (not tested yet)

You need a Linux PC that can build AOSP (x86-64, about 400 GB of disk, ideally 64 GB of RAM),
`rkdeveloptool`, the USB-A to USB-A cable, a microSD card of 16 GB or more, and your stock
backup (for the Wi-Fi firmware).

1. Sync AOSP 17 with the Firefly-RK3288 port's pinned manifest into `~/hello-build/aosp`, and
   clone the port into `~/hello-build/android-firefly-rk3288` (see the port's BUILD.md).
2. Build the kernel: `kernel/build-test-kernel.sh --android`.
3. Copy the device files from your backup:
   `android/extract-files.sh <backup>/system.img ~/hello-build/aosp`
   (add `HELLO_ADB_KEY=~/.android/adbkey.pub` to use ADB without the on-screen prompt).
4. Apply `android/aosp-patches/hardware-interfaces-0001-*.patch` in
   `~/hello-build/aosp/hardware/interfaces` (`git apply`).
5. Build: `android/build-android.sh`. The result is in
   `~/hello-build/aosp/out/target/product/hello`.
6. Build the two RAM bootloaders: `bootloader/build-ram-uboot.sh --sd-reader` and
   `bootloader/build-ram-uboot.sh --sd-boot`.
7. Put the card in the HELLO, put the HELLO in loader mode, and run
   `scripts/ram-boot-uboot.sh bootloader/out-sd-reader/hello-ram-uboot-loader.bin`.
   The card appears on the PC as a USB disk ("UMS disk"). Check its size before going on.
8. Write it: `sudo android/write-sd-card.sh ~/hello-build/aosp/out/target/product/hello /dev/sdX`.
   This erases the card.
9. Eject the disk on the PC (`eject /dev/sdX`). The HELLO boots Android 17 from the card.

Later boots: put the HELLO in loader mode and run `scripts/ram-boot-uboot.sh` with
`bootloader/out-sd/hello-ram-uboot-loader.bin`. Without that the HELLO starts its stock system
as before.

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

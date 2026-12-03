# Installing the new build

There is no release to download yet: you build Android 17 yourself and install it. Two ways,
both run on the author's unit:

- **From a microSD card**, leaving the eMMC and the stock system untouched. Verified 2026-12-02,
  with the difference noted below.
- **On the HELLO's own eMMC**, replacing the stock system and its bootloader. Verified 2026-12-03.

The difference: the author's bootloaders were built with `HELLO_NETCONSOLE=<PC address>` set,
which adds a network console that sends U-Boot's messages to that PC (and offers the kernel the
same through `${hello_kernel_debug}`). That build runs DHCP at every boot, so it is for
development only. Since 2026-12-03 the eMMC runs U-Boot proper (sector 16384) from the plain
`--storage` build named below (verified with four reboots,
[logs/2026-12-03-boot-logo.md](logs/2026-12-03-boot-logo.md)); its SPL (sector 64) is still the
one built with the network console, which the SPL does not use. The card was only run with the
network console builds.

Since 2026-12-03 the eMMC's kernel command line names the boot disk by its boot partition's UUID
(`androidboot.boot_part_uuid`): with the system on both the eMMC and a microSD card, Android
otherwise sometimes took the wrong disk's partitions and restarted
([logs/2026-12-03-boot-race.md](logs/2026-12-03-boot-race.md)). The install scripts write it (not run
since that change); an `extlinux.conf` written before needs it added, as do
`androidboot.console=ttyS2 sysctl.kernel.ctrl-alt-del=0` (see the same log: keyboards and the text
console).

What works on the new system: [verification.md](verification.md). Where the work stands:
[android-port.md](android-port.md).

Before anything else:

- Back up your unit and keep the backup off the device: [backup.md](backup.md). The eMMC install
  erases the stock system, and your backup holds the only copy of your unit's Wi-Fi calibration.
- Run U-Boot and mainline Linux from RAM once, to see that your unit behaves like the author's:
  [ram-boot.md](ram-boot.md).

## Build (all ways)

You need a Linux PC that can build AOSP (x86-64, about 400 GB of disk, ideally 64 GB of RAM;
32 GB with swap works when the build runs with fewer jobs), docker, `rkdeveloptool`, `fastboot`,
the USB-A to USB-A cable and your stock backup (for the Wi-Fi and Bluetooth firmware).

1. Sync AOSP 17 with the Firefly-RK3288 port's pinned manifest into `~/hello-build/aosp`, and
   clone the port into `~/hello-build/android-firefly-rk3288` (see the port's BUILD.md).
2. Apply the patches in `android/aosp-patches/` with `git apply`, in order of their numbers:
   `hardware-interfaces-*.patch` in `~/hello-build/aosp/hardware/interfaces`,
   `connectivity-*.patch` in `~/hello-build/aosp/packages/modules/Connectivity`,
   `wpa_supplicant-*.patch` in `~/hello-build/aosp/external/wpa_supplicant_8` and
   `frameworks-base-*.patch` in `~/hello-build/aosp/frameworks/base`.
3. Build the kernel: `kernel/build-test-kernel.sh --android`.
4. Copy the device files from your backup:
   `android/extract-files.sh <backup>/system.img ~/hello-build/aosp`
   (add `HELLO_ADB_KEY=~/.android/adbkey.pub` to use ADB without the on-screen prompt).
5. Build: `android/build-android.sh`. The result is in
   `~/hello-build/aosp/out/target/product/hello`.

## Way 1: from a microSD card

Verified 2026-12-02 with the network-console variants of the two RAM bootloaders: Android 17
reached `sys.boot_completed=1` from a card written by `write-sd-card.sh`.

1. Build the two RAM bootloaders: `bootloader/build-ram-uboot.sh --sd-reader` and
   `bootloader/build-ram-uboot.sh --sd-boot`.
2. Put the card in the HELLO, put the HELLO in loader mode
   ([hardware.md](hardware.md#flashing-mode)), and run
   `scripts/ram-boot-uboot.sh bootloader/out-sd-reader/hello-ram-uboot-loader.bin`.
   The card appears on the PC as a USB disk ("UMS disk 0"). Check its size before going on.
3. Write it: `sudo android/write-sd-card.sh ~/hello-build/aosp/out/target/product/hello /dev/sdX`.
   This erases the card.
4. Eject the disk on the PC (`eject /dev/sdX`). The HELLO boots Android 17 from the card.

Later boots: put the HELLO in loader mode and run `scripts/ram-boot-uboot.sh` with
`bootloader/out-sd-boot/hello-ram-uboot-loader.bin`. Without that the HELLO starts its stock
system as before. The first boot on a fresh card takes several minutes.

## Way 2: on the eMMC

Verified 2026-12-03 with the network-console variants of both bootloaders.

**This erases the whole eMMC, including the stock system and its bootloader.**

1. Build the RAM bootloader that offers the eMMC to the PC, and the bootloader to install:
   `bootloader/build-ram-uboot.sh --emmc-reader` and `bootloader/build-ram-uboot.sh --storage`.
2. Put the HELLO in loader mode and run
   `scripts/ram-boot-uboot.sh bootloader/out-emmc-reader/hello-ram-uboot-loader.bin`.
   The eMMC appears on the PC as a USB disk ("UMS disk 0", 7456 MiB). Check that it is the HELLO
   before going on: the script below refuses any disk that does not have exactly the HELLO's
   eMMC size.
3. Write it:
   `sudo HELLO_I_MEAN_EMMC=yes android/write-emmc.sh ~/hello-build/aosp/out/target/product/hello bootloader/out-storage /dev/sdX`.
   It writes a new partition table, the system images and then the boot block, and reads every
   piece back. About 7 minutes.
4. Eject the disk on the PC (`eject /dev/sdX`). The HELLO resets and boots Android 17 from its
   eMMC. The first boot takes about 5 minutes (4 min 18 s measured on 2026-12-03). It ends on
   the home screen with Wi-Fi on and no setup wizard; choose a network and the time zone in
   Settings.

From then on the HELLO starts Android 17 on its own. Our U-Boot looks at the microSD card first:
a card written by `write-sd-card.sh` is booted instead of the eMMC. No card is needed: verified
2026-12-03 with the slot empty (boot as fast as with a card in it).

### Updating an installed system

Verified 2026-12-03 (used for every change since the install).

1. Bring the HELLO into the chip's USB mode (mask ROM), either by holding RES while powering it
   on, or from running Android 17: `adb reboot maskrom` (device tree from 2026-12-03 on; with
   an older one, as root: `adb shell "devmem 0xff730094 4 0xef08a53c; reboot hello-maskrom"`).
2. `rkdeveloptool db bootloader/out-emmc-reader/hello-ram-uboot-loader.bin`: the eMMC appears as
   a USB disk.

   Steps 1 and 2 in one: `scripts/ram-boot-uboot.sh bootloader/out-emmc-reader/hello-ram-uboot-loader.bin`
   with the HELLO running Android 17 on USB adb (or already in mask ROM). It prints the disk's
   name. Verified 2026-12-03 with the reader built without the network console and the HELLO on
   Wi-Fi only: disk after 25 s, and after the eject Android was up again 60 s later.
3. `sudo android/update-emmc-partitions.sh /dev/sdX system=<image> vendor=<image> boot/boot/zImage=<file> ...`
   writes only the named partitions or boot files, and reads each back. userdata is kept.
4. Eject the disk; the HELLO boots the updated system.

### Moving to the current partition sizes

Verified 2026-12-03 (on the one installed unit; the way back was tested on a disk image only).

Installations before 2026-12-03 have system 1536 MiB and product 384 MiB; builds since then
need system 1024 MiB and product 896 MiB (room for the optional Google apps, see
[../android/README.md](../android/README.md)). With the eMMC exported as in steps 1 and 2 above:

    sudo android/move-emmc-boundary.sh /dev/sdX 1024 system=<system.img> system_ext=<system_ext.img> product=<product.img>

It saves the old partition table, rewrites only the system, system_ext and product entries
(boot, vendor, metadata and userdata keep their place, content and identifiers), then writes the
three images and reads them back. The images must be of the new sizes for system and product; the
same command with 1536 and images of the old sizes goes back.

### Trying a boot configuration

Verified 2026-12-03 (the fallback path with a deliberately unconfirmed trial boot).

For a change that might leave Android without a working adb (kernel command line, kernel, device
tree), boot it as a trial first:

1. Add `androidboot.hello.trial=1` to the `APPEND` line of the new `extlinux.conf` (and keep
   `androidboot.init_fatal_reboot_target=maskrom`), and write it as
   `boot/extlinux/extlinux.conf` as above. Keep the old file.
2. When Android is up, confirm within 7 minutes of the start of the boot:
   `adb root; adb shell setprop vendor.hello.trial_ok 1`.
3. Without that confirmation `hello-bootwatch` restarts the HELLO into mask ROM
   (`reboot,maskrom`), and so does init on a fatal error. Write the old `extlinux.conf` back as
   in "Updating an installed system", steps 2 to 4.

A confirmed trial still has the trial flag in its configuration: write the final file without
it, otherwise every later boot waits for a confirmation and ends in mask ROM.

### Ways back

- If our bootloader fails before Linux starts, its watchdog resets the HELLO into mask ROM, and
  step 2 above works again. Holding RES at power-on does the same. Both verified 2026-12-02/03.
- If the running kernel hangs, the same watchdog resets the HELLO after about 90 s and it boots
  normally. Verified 2026-12-03 ([logs/2026-12-03-watchdog.md](logs/2026-12-03-watchdog.md)).
- To the stock system: export the eMMC as in step 2 and write your backup back to the disk.
  Not tested for the whole eMMC. Writing back through the export is verified for the data
  partitions (2026-12-03: 5 GB written, read back identical, the HELLO booted with its old
  state; [logs/2026-12-03-fresh-install.md](logs/2026-12-03-fresh-install.md)), and reading
  the export matched the stock backup.

## Your own firmware files

The Wi-Fi and Bluetooth firmware, the Wi-Fi calibration and the camera module's calibration
belong to their manufacturers and are not distributed here. `android/extract-files.sh` takes them
from your own backup; it converts the camera calibration (`/etc/IMX317.xml`) for `hello-camerad`
with `android/device/solaborate/hello/camera/make-camera-tuning.py`. Without that file the camera
works without colour correction, lens shading correction and the noise reduction pre-filter.

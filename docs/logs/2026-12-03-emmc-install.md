# Android 17 and our U-Boot installed on the HELLO's eMMC (2026-12-02/03)

Verified 2026-12-03 on the HELLO. Owner's standing approval for device writes.

## Before

- Resized images (system 1536, system_ext 256, product 384, vendor 256 MiB) built and booted from
  the microSD card first: `sys.boot_completed=1`.
- eMMC export (RAM U-Boot `--emmc-reader`) tested read-only: 15269888 sectors, sectors 0-16383
  identical to the stock backup (with the five zeroed boot-block sectors), so a full restore of the
  stock eMMC from the backup is possible.
- The microSD card's boot entry was renamed (`extlinux/extlinux.conf.card-disabled`) so that our
  U-Boot, which tries the card first, boots the eMMC. Renaming it back makes the card the rescue
  system again.

## Install (`android/write-emmc.sh`, eMMC exported by the RAM U-Boot)

GPT (boot 128 MiB FAT, system, system_ext, product, vendor, metadata 32 MiB, userdata about 4.8 GB);
system images written and read back identical with `cmp`; `sfdisk --verify` clean; then the boot
block (`idbloader.img`: Rockchip DDR blob + our SPL) at sectors 64, 1088, 2112, 3136 and 4160 and
U-Boot proper at 16384, each read back identical. Took about 7 minutes.

## First boot from the eMMC

Eject -> reset -> boot ROM runs our boot block from the eMMC -> SPL -> U-Boot (banner 8 s after the
reset) -> card skipped (entry renamed) -> `sysboot` from the eMMC -> Android 17: `sys.boot_completed=1`
about 5 minutes after the reset (first boot, empty userdata), `androidboot.boot_devices=ff0f0000.mmc`,
`/dev/block/by-name/system` on the eMMC.

## Recovery paths (all verified on this unit)

- Hold RES at power-on: our U-Boot enters the boot ROM's USB mode (mask ROM).
- Any SPL or early U-Boot failure: the watchdog resets into mask ROM.
- From Android 17 as root: `devmem 0xff730094 4 0xef08a53c; reboot <unknown reason>`.
- In mask ROM: `rkdeveloptool db` of the RAM U-Boot (`--emmc-reader`) exports the eMMC for a restore.

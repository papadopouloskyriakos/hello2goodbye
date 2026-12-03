# 2026-12-03: serial number and a fixed Ethernet MAC from U-Boot

## Problem

- No serial number: `androidboot.serialno=${serial#}` in the boot entry expanded to nothing,
  `ro.serialno` was empty, and adb listed the HELLO without a usable serial.
- No fixed Ethernet MAC: U-Boot (`NET_RANDOM_ETHADDR`) and then Linux used a random, locally
  administered address on every boot, so the HELLO got a new DHCP lease, and a new address, at
  each boot.

The stock system kept its MAC in Rockchip's vendor storage, which our boot chain does not read.

## Change

U-Boot's own mechanism for Rockchip SoCs (`misc_init_r` in `arch/arm/mach-rockchip/board.c`):
read the CPU ID from the eFuse (`rockchip,rk3288-efuse`, offset 0x7, 16 bytes), set `cpuid#`,
`serial#` and an `ethaddr` derived from a SHA-256 of the CPU ID (locally administered, unicast).
U-Boot writes `serial#` into the kernel device tree (`/serial-number`) and `ethaddr` into the
Ethernet node, and the boot entry passes `serial#` to Android.

- `bootloader/hello-ram.config`, `bootloader/hello-storage.config`: `CONFIG_MISC`,
  `CONFIG_ROCKCHIP_EFUSE`, `CONFIG_MISC_INIT_R`, `CONFIG_SHA256`.
- `bootloader/u-boot-2024.01-hello.diff`: build the eFuse driver into U-Boot proper only. As
  shipped in v2024.01 it is also built into the TPL, which fails to link
  (`undefined reference to dev_read_addr_ptr`); SPL and TPL do not need it.

Compared with the installed build, the new storage build differs in exactly those four options and
that Makefile line; its SPL differs only in the build timestamp. Only U-Boot proper (eMMC sector
16384) was replaced; the boot block (DDR blob + SPL) was not touched.

## Test from RAM first (nothing written)

Android -> mask ROM (`tools/hello-to-maskrom.sh`) -> `rkdeveloptool db` of the RAM build with the
same options -> `fastboot getvar serialno` returned 16 hex digits; `fastboot oem run` with
`test -n "${ethaddr}"` and `test -n "${cpuid#}"` both succeeded; `oem run:reset` booted Android
from the eMMC as before.

## Install and result

From Android as root: `dd` of `u-boot-dtb.img` to `/dev/block/mmcblk1` at sector 16384 with
`conv=fsync`, then read back after dropping caches: SHA-256 identical. The previous U-Boot area was
saved first and matched the installed build byte for byte.

After a reboot: `/proc/device-tree/serial-number`, `ro.serialno`, `ro.boot.serialno` and the adb
serial all equal the serial U-Boot reported. After a second reboot the Ethernet MAC was identical
(locally administered, unicast). That the router then keeps handing out the same address was not
checked. Wi-Fi, Bluetooth, display,
audio HAL, camera and internet access unchanged.

The serial number and MAC are device-unique and are not recorded here.

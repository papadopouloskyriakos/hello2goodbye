# 2026-12-01 23:47-00:00 CET - full flash backup over rockusb (loader mode)

Tool: `rkdeveloptool` 1.32 (pine64 build, Ubuntu 24.04 package, unpacked in the home folder). Script: `scripts/rk-backup.sh`. Read commands only; nothing was written to the device.

## Result

- Whole flash read twice: 15,269,888 sectors = 7,818,182,656 bytes, in 30 chunks of 256 MiB.
- One chunk (`flash-023.bin`) differed between the two reads in a single 1,024-byte span. Two further reads of that chunk both matched the second read, so the first read had a transient glitch; that chunk was replaced. Both copies now have identical SHA-256 for all 30 chunks.
- SHA-256 of the whole flash (chunks concatenated): `01e4c65ae8e1732edf97f2ea45f95c041cd0edc0b9bde18136150b6be6600276`
- Location (owner's laptop): `~/hello2goodbye/backups/2026-12-01-stock/` (chunks, `SHA256SUMS`, `parts/` with one image per partition) and `~/hello2goodbye/backups/2026-12-01-stock-verify/` (second copy of the chunks).
- Read speed about 30 MB/s; a full pass takes about 4 minutes.

Not covered: in loader mode, rockusb LBA 0 is the start of the `parameter` area. The eMMC region before it (the first-stage loader / idbloader) is not exposed, so it is **not** in this backup. Getting it needs mask-ROM mode or a root shell on the running system.

## Tool quirks found

- `rl <begin> <len> <file>`: `<begin>` is in 512-byte sectors, `<len>` is in **bytes**.
- `rcb` and `ppt` hang this loader until a power cycle with RES held.
- Read at least twice and compare; one transient read error was seen in 4 passes.

## Partition table (from the `parameter` block; offsets and sizes in 512-byte sectors)

| Partition | Offset | Size | Content |
|---|---|---|---|
| parameter | 0x0 | 0x2000 | Rockchip `PARM` block, several copies |
| uboot | 0x2000 | 0x2000 | |
| misc | 0x4000 | 0x2000 | |
| resource | 0x6000 | 0x8000 | Rockchip `RSCE` (DTB, logos) |
| kernel | 0xE000 | 0x8000 | Rockchip `KRNL` image |
| boot | 0x16000 | 0x10000 | Android boot image |
| recovery | 0x26000 | 0x10000 | Android boot image |
| backup | 0x36000 | 0x1A000 | |
| cache | 0x50000 | 0x40000 | ext4 |
| kpanic | 0x90000 | 0x2000 | |
| system | 0x92000 | 0x300000 (1.5 GiB) | ext4 |
| metadata | 0x392000 | 0x8000 | ext4 |
| userdata | 0x39A000 | 0x5DC000 (2.9 GiB) | ext4, not encrypted |
| radical_update | 0x976000 | 0x20000 | ext4 |
| user | 0x996000 | to end (2.5 GiB) | FAT (internal "SD card") |

Parameter header: `FIRMWARE_VER:5.0.0`, `MACHINE_MODEL:HELLO`, `MACHINE:3288`, `androidboot.selinux=permissive`, `console=ttyFIQ0`.

## build.prop highlights (system partition)

```
ro.build.display.id=Solaborate 5.1.1 LMY49F eng.solaborate.20171124.145906 test-keys
ro.build.version.release=5.1.1        ro.build.version.sdk=22
ro.build.version.security_patch=2016-03-01
ro.build.type=userdebug               ro.build.tags=test-keys
ro.product.device=rk3288_box          ro.product.board=rk30sdk
ro.adb.secure=0                       persist.sys.usb.config=mtp,adb
```

`/system/xbin/su` is present.

## Apps on the system partition

Solaborate-specific: `SolaborateHello`, `HelloLauncher`, `HelloUpdater`, `HelloIME`, `HelloCast_v4.3.7_B171030`, `SilentAPKInstaller`, `WinStartService`, `TestingApp`, `StressTest`.
Rockchip stock: `RKUpdateService`, `RkApkinstaller`, `RkExplorer`, `WifiDisplay`, `DualScreenApk`, `MediaFloat`.
Also present: AOSP `Launcher3`, `Settings`, `Browser`, `Camera2`, `Gallery2`; Google Play Services and Play Store (`PrebuiltGmsCore`, `Phonesky`); `Youtube`.
On userdata: `com.waxrain.airplaydmr`, a Play Store update.

Wi-Fi firmware directory is the generic Rockchip set (Broadcom/AMPAK AP6xxx and Realtek files); it does not by itself identify the fitted module.

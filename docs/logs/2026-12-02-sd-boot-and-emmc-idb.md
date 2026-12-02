# U-Boot from a boot medium: fail-safes, first standalone microSD boot (2026-12-02)

Verified 2026-12-02 on the HELLO. Commands were run through the RAM-loaded U-Boot (fastboot
`oem run`) and the test runner on the owner's laptop; U-Boot output came over the network console.

## Storage U-Boot (bootloader/build-ram-uboot.sh --storage)

`idbloader.img` = Rockchip `rk3288_ddr_400MHz_v1.12.bin` + our SPL, packed with
`mkimage -n rk3288 -T rksd` (decodes as "Rockchip RK32 (SD/MMC) boot image", the same type as the
stock boot block); `u-boot-dtb.img` at sector 16384. Findings while bringing it up:

| Finding | Evidence | Change |
|---|---|---|
| RES is SAR-ADC channel 1: about 1020 of 1023 at rest, 0-1 held | raw ADC reads while the owner pressed RES | `rockchip_dnl_key_pressed()` reads the ADC registers directly (U-Boot's ADC driver does not probe here) |
| An SPL hang left the HELLO unrecoverable until a power cycle | no USB re-enumeration after the hang | dead-man's switch: SPL sets BOOT_BROM_DOWNLOAD, routes the watchdog to the first global reset and starts it; U-Boot proper clears the flag |
| A software global reset issued from the SPL left the board dead | no USB, no watchdog afterwards | SPL `hang()` waits for the armed watchdog instead |
| The watchdog reset reaches a usable mask ROM | fresh enumeration about 75 s later, `db` accepted (several runs) | - |
| SPL binman symbols are left at 0 when packing with mkimage | `nm` + bytes of the packed SPL | `SPL_BINMAN_SYMBOLS` off |
| With raw-image support the SPL jumped into stock eMMC data | breadcrumbs, SPL console | `SPL_RAW_IMAGE_SUPPORT` off |
| Started over USB, the SPL cannot read either storage device (the boot ROM has not set them up) | SPL console captured in DDR: `Trying to boot from MMC2`, `mmc_load_image_raw_sector: mmc block read error`, `Trying to boot from MMC1`, `### ERROR ###` | test the real path instead (below) |

Diagnostics used: breadcrumbs in PMU_SYS_REG1 (0xff730098, survives reset) and, for test builds
(`HELLO_KCFLAGS=-DHELLO_CONLOG`), the SPL console copied to DDR at 0x10000000.

## eMMC write (owner approved, 22:53)

Before: the first sector of each stock boot-block copy (raw sectors 64, 1088, 2112, 3136, 4160) read
back with CRC32 7ef10d75, equal to the backup. Write: one zeroed sector to each (`mmc dev 0;
mmc write 0x02000000 <sector> 1`, "1 blocks written: OK" each). After: CRC32 b2aa7578 (512 zero
bytes) for all five. Nothing else on the eMMC was changed. Rollback file: the five original sectors
from the verified backup (`backups/.../idb-first-sectors-64-1088-2112-3136-4160.bin`, not published).

## First standalone boot from the microSD card (22:54)

Reset -> boot ROM skips the eMMC, runs our boot block from the card -> SPL -> U-Boot proper from the
card (banner on the network console 8 s after reset) -> Android 17 (USB adb at 82 s,
`sys.boot_completed=1` at 136 s uptime). No laptop loader involved.

## RES key, active check (23:09)

U-Boot with the active RES check written to the card (read back identical), booted from the card
(Android up). Owner held RES, power-cycled, kept holding about 15 s: the HELLO enumerated as mask ROM
9 s after power-on instead of booting Android. Breadcrumb afterwards (read through fastboot
`itest` results): top byte 0x4b (written by the RES check), both ADC readings <= 3. The diagnostic
U-Boot was then accepted by `rkdeveloptool db` (usable mask ROM). Without RES the same U-Boot boots
Android normally (several boots).

Also verified: from running Android 17 as root, `devmem 0xff730094 4 0xef08a53c` followed by
`reboot <unknown reason>` enters mask ROM (the kernel's reboot-mode driver writes nothing for an
unknown reason).

Still open: the watchdog is not visible to Linux after U-Boot (no /sys/class/watchdog), so the
dead-man's switch covers SPL and early U-Boot only.

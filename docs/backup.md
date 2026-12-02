# Full backup

Do this before anything else. It reads the whole eMMC over USB and changes nothing on the
device. Verified 2026-12-01 on one unit: 7.3 GB in about four minutes per pass.

## What you need

- A Linux PC with about 16 GB free.
- A USB-A to USB-A data cable.
- `rkdeveloptool`. On Ubuntu 24.04: `sudo apt install rkdeveloptool`.
- The device in flashing mode. See [hardware.md](hardware.md#flashing-mode).

## Steps

1. Check the device answers:

       rkdeveloptool ld
       rkdeveloptool rfi

   `ld` must show `Loader`. `rfi` shows the flash size in sectors.

2. Run the backup script twice, into two folders:

       scripts/rk-backup.sh "$(command -v rkdeveloptool)" backups/stock-1
       scripts/rk-backup.sh "$(command -v rkdeveloptool)" backups/stock-2

   The script uses read commands only. It reads the flash in 256 MiB chunks and writes
   `SHA256SUMS`.

3. Compare the two passes:

       diff <(cut -d' ' -f1 backups/stock-1/SHA256SUMS) <(cut -d' ' -f1 backups/stock-2/SHA256SUMS)

   No output means they are identical. If one chunk differs, read that chunk a third time and
   keep the version that two reads agree on.

4. Copy one of the folders to another disk.

## What the backup does not contain

Loader mode cannot read the first 4 MiB of the eMMC (the first-stage loader). To save that
part too, use a root shell on the running stock system once you have one
(see [stock-adb.md](stock-adb.md)):

    adb exec-out 'su 0 dd if=/dev/block/mmcblk0 bs=512 count=8192 2>/dev/null' > pre-parameter.bin

Read it twice and compare. Verified 2026-12-02.

## Splitting into partitions

Join the chunks and cut the image using the table in [hardware.md](hardware.md#partition-table):

    cat backups/stock-1/flash-*.bin > full.img
    dd if=full.img of=system.img bs=512 skip=$((0x92000)) count=$((0x300000))

The first bytes of `full.img` are the `parameter` block. It is plain text and lists the
partitions of your unit:

    strings -n 8 full.img | grep -m1 '^CMDLINE'

## Restoring

Write a partition image back at its offset with `rkdeveloptool wl <offset> <file>`, then read
it back and compare. Only the system partition has been written and verified this way so far
(2026-12-02). A full restore of every partition is not tested.

## Privacy

The backup contains your Wi-Fi passwords, the device serial number and its MAC addresses, and
any account data that was on the device. Do not publish it.

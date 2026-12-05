#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
#
# Write a copy of the HELLO's eMMC that install.sh made back to the HELLO: the stock system, or
# whatever was on it before, exactly as it was (including its bootloader and data).
#
# Usage: sudo ./restore.sh <backup dir>/hello-emmc.img [--yes]
# Needs: as install.sh.
set -euo pipefail
here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
img=${1:?usage: restore.sh <backup dir>/hello-emmc.img [--yes]}
yes=${2:-}
die() { printf '\nrestore.sh: %s\n' "$*" >&2; exit 1; }
[ "$(id -u)" = 0 ] || die "run as root (sudo)"
export PATH=$PATH:/sbin:/usr/sbin
[ "$(stat -c %s "$img")" = $((15269888 * 512)) ] || die "$img does not have the size of the HELLO's eMMC"
if [ -f "$img.sha256" ]; then
    echo "Checking the copy against its checksum ..."
    [ "$(sha256sum < "$img" | cut -d' ' -f1)" = "$(cut -d' ' -f1 "$img.sha256")" ] || die "$img is damaged"
fi
cat <<'TXT'
Connect the HELLO: unplug its power, connect this PC to one of its USB-A ports with a USB A-to-A
cable, hold RES while plugging the power in, keep holding 3 seconds. Waiting 2 minutes ...
TXT
for _ in $(seq 1 60); do lsusb -d 2207: >/dev/null 2>&1 && break; sleep 2; done
out=$("$here/ram-boot-uboot.sh" "$here/bootloader/hello-ram-uboot-loader.bin") || die "could not start the eMMC reader"
disk=/dev/$(echo "$out" | sed -n 's|.*storage as /dev/\([a-z]*\)\.$|\1|p')
name=$(basename "$disk")
[ -b "$disk" ] && [ "$(tr -d ' ' < /sys/block/$name/device/model)" = UMSdisk0 ] &&
    [ "$(cat /sys/block/$name/size)" = 15269888 ] || die "the HELLO's eMMC did not appear as a disk"
if [ "$yes" != --yes ]; then
    printf 'Overwrite the HELLO (%s) with %s? Type yes: ' "$disk" "$img"
    read -r answer; [ "$answer" = yes ] || die "stopped; nothing was written"
fi
for p in $(lsblk -nro NAME "$disk" | tail -n +2); do umount "/dev/$p" 2>/dev/null || true; done
dd if="$img" of="$disk" bs=4M status=progress conv=fsync
cmp "$img" <(dd if="$disk" bs=4M iflag=direct status=none) || die "read-back differs: run restore.sh again before unplugging"
echo "read back identical"
cat <<'TXT'
Done. Unplug the USB cable first, then unplug the HELLO's power and plug it in again: it starts
what was on it before. (The stock system switches that USB port to host mode and would put 5 V
on the cable, so it must not start with a PC connected.)
TXT

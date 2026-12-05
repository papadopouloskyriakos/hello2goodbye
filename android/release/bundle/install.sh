#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
#
# Install hello2goodbye (Android 17) on a Solaborate HELLO (first generation) from this release.
# THIS ERASES THE HELLO'S WHOLE eMMC. The script first saves a copy of all of it on this PC
# (read twice and compared), which restore.sh can write back.
#
# The release images carry nothing that belongs to the HELLO's makers or to Google. This script
# copies the Wi-Fi and Bluetooth firmware, the Wi-Fi calibration and the camera calibration from
# the HELLO's own system (stock, or an earlier hello2goodbye) into the images before it writes them,
# and Google's apps from a MindTheGapps zip if you give one.
#
# Usage: sudo ./install.sh [--gapps MindTheGapps-17.0.0-arm-<date>.zip] [--adb-key FILE]
#                          [--backup-dir DIR] [--files DIR] [--yes]
#   --gapps     Google Play services, Play Store and calendar/contacts sync from MindTheGapps
#               (https://github.com/MindTheGapps/17.0.0-arm/releases). Without it, apps come from
#               their makers' sites or F-Droid; Google Meet needs it.
#   --adb-key   a computer's adb public key (~/.android/adbkey.pub): adb is on from the first start,
#               also over the network (port 5555), for that computer only. Without it adb is off
#               until switched on in Settings > System > Developer options.
#   --backup-dir a new or empty folder for the copy of the eMMC (default: ./hello-backup-<date>;
#               11 GB free needed). Keep that folder: restore.sh needs the copy in it.
#   --files     a directory with the four manufacturer files, if the HELLO has neither the stock
#               system nor hello2goodbye on it (brcmfmac4356-sdio.bin, brcmfmac4356-sdio.txt,
#               BCM4356A2.hcd, hello-camera-tuning.txt)
#   --yes       do not ask before erasing
# Environment: RKDEVELOPTOOL=<path> if rkdeveloptool is not on the PATH.
# Needs: Linux, root, rkdeveloptool, lsusb, python3, e2fsprogs (debugfs, e2fsck, mkfs.ext4),
# dosfstools (mkfs.vfat), util-linux (sfdisk, wipefs, eject), parted (partprobe), xz, a USB A-to-A
# cable.
set -euo pipefail
here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
gapps= adbkey= backup= files= yes=
while [ $# -gt 0 ]; do
    case $1 in
    --gapps) gapps=$(realpath "$2"); shift 2 ;;
    --adb-key) adbkey=$(realpath "$2"); shift 2 ;;
    --backup-dir) backup=$(realpath -m "$2"); shift 2 ;;
    --files) files=$(realpath "$2"); shift 2 ;;
    --yes) yes=1; shift ;;
    *) sed -n '2,/^set -euo/p' "$0" | sed '$d; s/^# \{0,1\}//'; exit 1 ;;
    esac
done
say() { printf '\n== %s\n' "$*"; }
die() { printf '\ninstall.sh: %s\n' "$*" >&2; exit 1; }
[ "$(id -u)" = 0 ] || die "run as root (sudo)"
export PATH=$PATH:/sbin:/usr/sbin
command -v "${RKDEVELOPTOOL:-rkdeveloptool}" >/dev/null || die "rkdeveloptool is missing (see README.md, 'What you need')"
for t in lsusb python3 debugfs e2fsck mkfs.ext4 mkfs.vfat sfdisk wipefs partprobe eject xz sha256sum cmp; do
    command -v $t >/dev/null || die "$t is missing (see README.md, 'What you need')"
done
[ -z "$gapps" ] || [ -f "$gapps" ] || die "no such file: $gapps"
[ -z "$adbkey" ] || grep -q '^QAAAA' "$adbkey" || die "$adbkey is not an adb public key"
backup=${backup:-$PWD/hello-backup-$(date +%Y%m%d-%H%M%S)}
# a new or empty folder: an earlier copy (perhaps the only copy of the stock system) is never
# overwritten, and the work files deleted at the end are only this run's
[ ! -e "$backup" ] || [ -z "$(ls -A "$backup")" ] || die "$backup is not empty: give a new folder with --backup-dir"
mkdir -p "$backup"
[ "$(df --output=avail -B1M "$backup" | tail -1)" -gt 11000 ] || die "$backup needs 11 GB free (eMMC copy and work files)"

say "Checking this release's files"
(cd "$here" && sha256sum --quiet -c SHA256SUMS) || die "files of this release are damaged; download it again"

say "Connect the HELLO"
cat <<'TXT'
  1. Unplug the HELLO's power.
  2. Connect this PC to one of the HELLO's two USB-A ports with a USB A-to-A cable.
  3. Hold the RES button (the pinhole between the USB ports) with a pin, plug the power in,
     and keep holding it for 3 seconds.
  Waiting for the HELLO on USB (2 minutes; if nothing happens, try the other USB-A port) ...
TXT
for _ in $(seq 1 60); do lsusb -d 2207: >/dev/null 2>&1 && break; sleep 2; done
lsusb -d 2207: >/dev/null 2>&1 || die "no HELLO on USB"
out=$("$here/ram-boot-uboot.sh" "$here/bootloader/hello-ram-uboot-loader.bin") || die "could not start the eMMC reader"
echo "$out"
disk=/dev/$(echo "$out" | sed -n 's|.*storage as /dev/\([a-z]*\)\.$|\1|p')
[ -b "$disk" ] || die "the HELLO's eMMC did not appear as a disk"
name=$(basename "$disk")
[ "$(tr -d ' ' < /sys/block/$name/device/model)" = UMSdisk0 ] || die "$disk is not the HELLO"
[ "$(cat /sys/block/$name/size)" = 15269888 ] || die "$disk does not have the size of the HELLO's eMMC"
layout=$(python3 "$here/hello-release-tool.py" layout "$disk")
echo "The HELLO's eMMC is $disk; it holds: $layout"

say "Copying the whole eMMC to $backup (twice, about 10 minutes)"
img=$backup/hello-emmc.img
# direct reads: the second must come from the HELLO again, not from this PC's page cache
dd if="$disk" of="$img" bs=4M iflag=direct status=progress conv=fsync
first=$(sha256sum < "$img" | cut -d' ' -f1)
second=$(dd if="$disk" bs=4M iflag=direct status=none | sha256sum | cut -d' ' -f1)
[ "$first" = "$second" ] || die "the two reads of the eMMC differ; check the cable and start again"
echo "$first  hello-emmc.img" > "$backup/hello-emmc.img.sha256"
echo "eMMC copy verified: $img"

if [ -z "$files" ]; then
    files=$backup/hello-files
    case $layout in
    stock) python3 "$here/hello-release-tool.py" stock-files "$img" "$files" ;;
    hello2goodbye)
        vendor=/dev/$(lsblk -nro NAME,PARTLABEL "$disk" | awk '$2=="vendor"{print $1}')
        python3 "$here/hello-release-tool.py" installed-files "$vendor" "$files" ;;
    *) die "neither the stock system nor hello2goodbye on the eMMC: give the files with --files" ;;
    esac
fi

say "Preparing the images"
work=$backup/work
rm -rf "$work"; mkdir -p "$work"
for p in system system_ext product vendor; do xz -dc "$here/images/$p.img.xz" > "$work/$p.img"; done
cp "$here/images/ramdisk.img" "$work/"
python3 "$here/hello-release-tool.py" prepare "$work" "$files" ${gapps:+--gapps "$gapps"} ${adbkey:+--adb-key "$adbkey"}

if [ -z "$yes" ]; then
    printf '\nErase the HELLO (%s) and install hello2goodbye? Type yes: ' "$disk"
    read -r answer; [ "$answer" = yes ] || die "stopped; nothing was written"
fi
say "Writing (about 7 minutes)"
HELLO_I_MEAN_EMMC=yes HELLO_KERNEL="$here/boot/zImage" HELLO_DTB="$here/boot/rk3288-hello.dtb" \
    "$here/write-emmc.sh" "$work" "$here/bootloader" "$disk"
sync
eject "$disk" || true
rm -rf "$work"
say "Done"
cat <<TXT
  The HELLO restarts by itself and starts Android. The first start takes about 5 minutes and ends
  on the home screen. Unplug the USB cable now.
  The copy of the old eMMC stays in $backup: keep it. restore.sh writes it back.
TXT

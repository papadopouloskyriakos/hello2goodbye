#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
#
# Update single Android partitions on the HELLO's installed eMMC (layout of write-emmc.sh), while
# the eMMC is exported to this PC by the RAM U-Boot (bootloader/build-ram-uboot.sh --emmc-reader).
# Each image is checked against its partition size, written, and read back with cmp.
#
# Usage: update-emmc-partitions.sh <block device> <partition>=<image> [<partition>=<image> ...]
#   partition: system, system_ext, product, vendor (whole-partition images), or boot/<file> for a
#   file in the boot FAT partition: boot/boot/zImage, boot/boot/rk3288-hello.dtb,
#   boot/boot/ramdisk.img, boot/extlinux/extlinux.conf. userdata is never touched.
# Environment: HELLO_EMMC_SECTORS (default 15269888) is the exact size the target must have.
# Needs: root, lsblk, blockdev, cmp
set -euo pipefail
dev=${1:?usage: update-emmc-partitions.sh <block device> <partition>=<image> ...}; shift
[ $# -ge 1 ] || { echo "nothing to write" >&2; exit 1; }
want=${HELLO_EMMC_SECTORS:-15269888}
[ "$(id -u)" = 0 ] || { echo "run as root" >&2; exit 1; }
[ -b "$dev" ] || { echo "$dev is not a block device" >&2; exit 1; }
name=$(basename "$dev")
[ "$(tr -d ' ' < /sys/block/$name/device/model 2>/dev/null)" = UMSdisk0 ] || { echo "$dev is not U-Boot's USB disk; refusing" >&2; exit 1; }
[ "$(cat /sys/block/$name/size)" = "$want" ] || { echo "$dev is not the HELLO eMMC ($want sectors); refusing" >&2; exit 1; }
partprobe "$dev" 2>/dev/null || true
udevadm settle --timeout=15 2>/dev/null || true
# lsblk can list a partition before udev has made its device node: wait for both
part(){ local n i; for i in $(seq 1 15); do n=$(lsblk -nro NAME,PARTLABEL "$dev" | awk -v l="$1" '$2==l{print $1}'); [ -n "$n" ] && [ -b "/dev/$n" ] && { echo "/dev/$n"; return 0; }; sleep 1; done; return 1; }
for a in "$@"; do
    p=${a%%=*}; img=${a#*=}
    case "$p" in
        system|system_ext|product|vendor) ;;
        boot/boot/zImage|boot/boot/rk3288-hello.dtb|boot/boot/ramdisk.img|boot/extlinux/extlinux.conf)
            [ -s "$img" ] || { echo "missing $img" >&2; exit 1; }; part boot >/dev/null || { echo "no boot partition" >&2; exit 1; }; continue ;;
        *) echo "partition $p not allowed" >&2; exit 1;;
    esac
    [ -s "$img" ] || { echo "missing $img" >&2; exit 1; }
    pd=$(part "$p") || { echo "no $p partition on $dev (not installed with write-emmc.sh?)" >&2; exit 1; }
    [ $(stat -c %s "$img") -le $(blockdev --getsize64 "$pd") ] || { echo "$img larger than $p" >&2; exit 1; }
done
files=()
for a in "$@"; do
    p=${a%%=*}; img=${a#*=}
    case "$p" in boot/*) files+=("$a"); continue;; esac
    pd=$(part "$p")
    echo "writing $p ($pd)"; dd if="$img" of="$pd" bs=4M conv=fsync status=none
done
if [ ${#files[@]} -gt 0 ]; then
    t=$(mktemp -d); mount "$(part boot)" "$t"
    for a in "${files[@]}"; do
        p=${a%%=*}; img=${a#*=}; f=$t/${p#boot/}
        [ -e "$f" ] && cp "$f" "$f.prev"
        echo "copying $img to boot:${p#boot/}"; cp "$img" "$f"
    done
    sync; umount "$t"; mount -o ro "$(part boot)" "$t"
    for a in "${files[@]}"; do
        p=${a%%=*}; img=${a#*=}
        cmp "$img" "$t/${p#boot/}" || { umount "$t"; echo "read-back of boot:${p#boot/} differs" >&2; exit 1; }
        echo "boot:${p#boot/} read back identical"
    done
    umount "$t"; rmdir "$t"
fi
sync; echo 3 > /proc/sys/vm/drop_caches
for a in "$@"; do
    p=${a%%=*}; img=${a#*=}
    case "$p" in boot/*) continue;; esac
    pd=$(part "$p")
    cmp -n "$(stat -c %s "$img")" "$img" "$pd" || { echo "read-back of $p differs" >&2; exit 1; }
    echo "$p read back identical"
done

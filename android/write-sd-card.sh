#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
#
# Write the HELLO Android build to a microSD card, for booting it with the RAM bootloader
# (bootloader/build-ram-uboot.sh --sd-boot) without touching the HELLO's eMMC.
# THIS ERASES THE WHOLE CARD.
#
# Layout (GPT, names as in device/solaborate/hello/init/fstab.hello):
#   boot 256 MiB FAT (extlinux.conf, zImage, ramdisk.img, rk3288-hello.dtb), system 4 GiB,
#   system_ext 1 GiB, product 1 GiB, vendor 512 MiB, metadata 32 MiB, userdata: rest of the card.
#
# Usage: write-sd-card.sh <product out dir: out/target/product/hello> <card block device, e.g. /dev/sdX>
# Needs: root, sgdisk, mkfs.vfat, e2fsck, resize2fs, partprobe
set -euo pipefail
prod=${1:?usage: write-sd-card.sh <product out dir> <block device>}
dev=${2:?usage: write-sd-card.sh <product out dir> <block device>}
[ "$(id -u)" = 0 ] || { echo "run as root" >&2; exit 1; }
[ -b "$dev" ] || { echo "$dev is not a block device" >&2; exit 1; }
name=$(basename "$dev")
[ "$(cat /sys/block/$name/removable 2>/dev/null)" = 1 ] || { echo "$dev is not removable; refusing" >&2; exit 1; }
size=$(( $(cat /sys/block/$name/size) * 512 ))
[ $size -ge $((15 * 1024 * 1024 * 1024)) ] || { echo "card smaller than 16 GB" >&2; exit 1; }
for f in kernel ramdisk.img system.img system_ext.img product.img vendor.img; do
    [ -s "$prod/$f" ] || { echo "missing $prod/$f" >&2; exit 1; }
done
dtb=$(ls "$prod"/dtb/*.dtb "$prod"/*.dtb 2>/dev/null | head -1 || true)
[ -n "$dtb" ] || dtb=$(dirname "$0")/device/solaborate/hello/prebuilts/rk3288-hello.dtb
[ -s "$dtb" ] || { echo "no device tree found" >&2; exit 1; }

echo "Erasing $dev ($((size / 1024 / 1024 / 1024)) GiB) in 5 s; Ctrl-C to stop"; sleep 5
for p in $(lsblk -nro NAME "$dev" | tail -n +2); do umount "/dev/$p" 2>/dev/null || true; done
wipefs -q -a "$dev"
sgdisk -Z "$dev" >/dev/null
sgdisk -o \
    -n 1:32768:+256M -c 1:boot -t 1:0700 \
    -n 2:0:+4G -c 2:system -t 2:8300 \
    -n 3:0:+1G -c 3:system_ext -t 3:8300 \
    -n 4:0:+1G -c 4:product -t 4:8300 \
    -n 5:0:+512M -c 5:vendor -t 5:8300 \
    -n 6:0:+32M -c 6:metadata -t 6:8300 \
    -n 7:0:0 -c 7:userdata -t 7:8300 "$dev" >/dev/null
partprobe "$dev"; sleep 2
part(){ local n; n=$(lsblk -nro NAME,PARTLABEL "$dev" | awk -v l="$1" '$2==l{print $1}'); echo "/dev/$n"; }

mkfs.vfat -F 32 -n HELLOBOOT "$(part boot)" >/dev/null
t=$(mktemp -d); mount "$(part boot)" "$t"; mkdir -p "$t/boot" "$t/extlinux"
cp "$prod/kernel" "$t/boot/zImage"; cp "$prod/ramdisk.img" "$t/boot/ramdisk.img"; cp "$dtb" "$t/boot/rk3288-hello.dtb"
cat > "$t/extlinux/extlinux.conf" <<CONF
DEFAULT android
TIMEOUT 30
LABEL android
    MENU LABEL Android 17 - HELLO (microSD)
    LINUX /boot/zImage
    INITRD /boot/ramdisk.img
    FDT /boot/rk3288-hello.dtb
    APPEND console=ttyS2,115200n8 console=tty1 loglevel=4 androidboot.hardware=hello androidboot.boot_devices=ff0c0000.mmc androidboot.selinux=permissive androidboot.verifiedbootstate=orange androidboot.flash.locked=0 androidboot.serialno=\${serial#} firmware_class.path=/vendor/firmware clk_ignore_unused pd_ignore_unused
CONF
sync; umount "$t"; rmdir "$t"
for p in system system_ext product vendor; do
    echo "writing $p"; dd if="$prod/$p.img" of="$(part $p)" bs=4M conv=fsync status=none
done
if [ -s "$prod/userdata.img" ]; then
    echo "writing userdata"; dd if="$prod/userdata.img" of="$(part userdata)" bs=4M conv=fsync status=none
    e2fsck -fy "$(part userdata)" >/dev/null 2>&1 || true; resize2fs "$(part userdata)" >/dev/null 2>&1 || true
fi
dd if=/dev/zero of="$(part metadata)" bs=1M count=32 conv=fsync status=none
sync; echo "done: $dev"

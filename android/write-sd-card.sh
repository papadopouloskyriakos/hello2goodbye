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
# Environment: HELLO_KERNEL, HELLO_DTB to use a kernel or device tree other than the product's;
# HELLO_QUICK=1 on a card this script already wrote: keep the partitions and system images, write
# only the boot files and fresh metadata and userdata file systems, plus the images named in
# HELLO_IMAGES (for example HELLO_IMAGES="system"). With HELLO_QUICK, HELLO_KEEP_DATA=1 also keeps
# metadata and userdata (logs and crash records of the previous boot stay readable, and Android
# skips its slow first-boot setup). HELLO_EXTRA_ARGS is appended to the kernel command line.
# Needs: root, sfdisk, mkfs.vfat, e2fsck, resize2fs, partprobe, wipefs
set -euo pipefail
prod=${1:?usage: write-sd-card.sh <product out dir> <block device>}
dev=${2:?usage: write-sd-card.sh <product out dir> <block device>}
[ "$(id -u)" = 0 ] || { echo "run as root" >&2; exit 1; }
[ -b "$dev" ] || { echo "$dev is not a block device" >&2; exit 1; }
name=$(basename "$dev")
[ "$(cat /sys/block/$name/removable 2>/dev/null)" = 1 ] || { echo "$dev is not removable; refusing" >&2; exit 1; }
size=$(( $(cat /sys/block/$name/size) * 512 ))
[ $size -ge $((15 * 1024 * 1024 * 1024)) ] || { echo "card smaller than 16 GB" >&2; exit 1; }
for f in ramdisk.img system.img system_ext.img product.img vendor.img; do
    [ -s "$prod/$f" ] || { echo "missing $prod/$f" >&2; exit 1; }
done
dtb=${HELLO_DTB:-$(ls "$prod"/dtb/*.dtb "$prod"/*.dtb 2>/dev/null | head -1 || true)}
[ -n "$dtb" ] || dtb=$(dirname "$0")/device/solaborate/hello/prebuilts/rk3288-hello.dtb
[ -s "$dtb" ] || { echo "no device tree found" >&2; exit 1; }

part(){ local n; n=$(lsblk -nro NAME,PARTLABEL "$dev" | awk -v l="$1" '$2==l{print $1}'); echo "/dev/$n"; }
if [ -n "${HELLO_QUICK:-}" ]; then
    # card already written by this script: only refresh the boot files, metadata and userdata
    for p in boot system metadata userdata; do
        [ "$(part $p)" != /dev/ ] || { echo "no $p partition: run without HELLO_QUICK" >&2; exit 1; }
    done
    for p in $(lsblk -nro NAME "$dev" | tail -n +2); do umount "/dev/$p" 2>/dev/null || true; done
fi
[ -n "${HELLO_QUICK:-}" ] || { echo "Erasing $dev ($((size / 1024 / 1024 / 1024)) GiB) in 5 s; Ctrl-C to stop"; sleep 5; }
if [ -z "${HELLO_QUICK:-}" ]; then
for p in $(lsblk -nro NAME "$dev" | tail -n +2); do umount "/dev/$p" 2>/dev/null || true; done
wipefs -q -a "$dev"
L=0FC63DAF-8483-4772-8E79-3D69D8477DE4		# Linux filesystem
sfdisk -q --wipe always "$dev" >/dev/null <<TABLE
label: gpt
start=32768, size=256MiB, name=boot, type=EBD0A0A2-B9E5-4433-87C0-68B6B72699C7
size=4GiB, name=system, type=$L
size=1GiB, name=system_ext, type=$L
size=1GiB, name=product, type=$L
size=512MiB, name=vendor, type=$L
size=32MiB, name=metadata, type=$L
name=userdata, type=$L
TABLE
partprobe "$dev"; sleep 2
fi
# The boot partition's GPT UUID names the boot disk for Android's first-stage init
# (androidboot.boot_part_uuid): only partitions on that disk count. With androidboot.boot_devices
# alone, another disk with the same partition names (the eMMC and a microSD card with this system)
# can satisfy init's wait if it is detected first; init then fails to mount and reboots. Lower
# case: init compares it with the kernel's PARTUUID as a string.
boot_uuid=$(sfdisk --part-uuid "$dev" 1 | tr 'A-F' 'a-f')
[ ${#boot_uuid} = 36 ] || { echo "could not read the boot partition's UUID" >&2; exit 1; }

mkfs.vfat -F 32 -n HELLOBOOT "$(part boot)" >/dev/null
t=$(mktemp -d); mount "$(part boot)" "$t"; mkdir -p "$t/boot" "$t/extlinux"
cp "${HELLO_KERNEL:-$prod/kernel}" "$t/boot/zImage"; cp "$prod/ramdisk.img" "$t/boot/ramdisk.img"; cp "$dtb" "$t/boot/rk3288-hello.dtb"
# SELinux: permissive by default on the card, which is the rescue medium; enforcing
# (HELLO_SELINUX=enforcing) is verified on the eMMC only.
# Keyboards: the kernel's text console (tty1) is on HDMI and every keyboard types into it. Debug
# builds run a shell on Android's console, so it goes to the unwired serial port
# (androidboot.console=ttyS2), and Ctrl+Alt+Del is passed to init (which ignores it) instead of
# resetting the board at once (sysctl.kernel.ctrl-alt-del=0).
# Boot logo: one copy of the kernel's logo (the project wordmark), centred where the boot animation
# draws it; kernel messages go below it, without a blinking cursor.
# On a fatal init error, and on a trial boot that is not confirmed, the HELLO restarts into mask ROM
# (docs/flashing.md, "Trying a boot configuration").
cat > "$t/extlinux/extlinux.conf" <<CONF
DEFAULT android
TIMEOUT 30
LABEL android
    MENU LABEL Android 17 - HELLO (microSD)
    LINUX /boot/zImage
    INITRD /boot/ramdisk.img
    FDT /boot/rk3288-hello.dtb
    APPEND console=ttyS2,115200n8 console=tty1 loglevel=4 androidboot.hardware=hello androidboot.boot_devices=ff0c0000.mmc androidboot.boot_part_uuid=${boot_uuid} androidboot.selinux=${HELLO_SELINUX:-permissive} androidboot.verifiedbootstate=orange androidboot.flash.locked=0 androidboot.serialno=\${serial#} firmware_class.path=/vendor/firmware rockchip_isp1.webcam_mode=1 androidboot.init_fatal_reboot_target=maskrom androidboot.console=ttyS2 sysctl.kernel.ctrl-alt-del=0 fbcon=logo-pos:center fbcon=logo-count:1 vt.global_cursor_default=0 log_buf_len=4M ${HELLO_EXTRA_ARGS:-} \${hello_kernel_debug}
CONF
sync; umount "$t"; rmdir "$t"
# full mode writes every system image; quick mode only those named in HELLO_IMAGES
for p in ${HELLO_QUICK:+${HELLO_IMAGES:-}} ${HELLO_QUICK:-system system_ext product vendor}; do
    [ "$p" = 1 ] && continue
    echo "writing $p"; dd if="$prod/$p.img" of="$(part $p)" bs=4M conv=fsync status=none
done
# metadata must be a file system before Android's first stage mounts it (that stage cannot
# format); userdata is created empty here, Android fills it on first boot
if [ -n "${HELLO_QUICK:-}" ] && [ -n "${HELLO_KEEP_DATA:-}" ]; then
    echo "keeping metadata and userdata"
else
    mkfs.ext4 -q -F -L metadata "$(part metadata)"
    mkfs.ext4 -q -F -L userdata "$(part userdata)"
fi
sync; echo "done: $dev"

#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
#
# Install the HELLO Android build and the storage U-Boot on the HELLO's own eMMC, while the eMMC is
# exported to this PC as a USB disk by the RAM U-Boot (bootloader/build-ram-uboot.sh --emmc-reader).
# THIS ERASES THE WHOLE eMMC, including the stock system. Keep a verified full backup first.
#
# Layout (GPT, names as in device/solaborate/hello/init/fstab.hello), 7456 MiB eMMC:
#   sectors 0-33 GPT; 64 idbloader.img (DDR blob + SPL; also copies at 1088, 2112, 3136, 4160);
#   16384 u-boot-dtb.img; then boot 128 MiB FAT, system 1024 MiB, system_ext 256 MiB,
#   product 896 MiB, vendor 256 MiB, metadata 32 MiB, userdata: the rest.
# The boot block is written last: if anything fails before, the eMMC has no boot block and the HELLO
# keeps booting from its microSD card (or falls back to USB mask ROM).
#
# Usage: HELLO_I_MEAN_EMMC=yes write-emmc.sh <product out dir> <storage U-Boot dir> <block device>
#   <storage U-Boot dir> holds idbloader.img and u-boot-dtb.img (build-ram-uboot.sh --storage).
# Environment: HELLO_KERNEL, HELLO_DTB as in write-sd-card.sh; HELLO_EXTRA_ARGS is appended to the
# kernel command line; HELLO_EMMC_SECTORS (default 15269888) is the exact size the target must have.
# The installed command line has no network console and no kernel DHCP (ip=): both make the kernel
# wait for an Ethernet link while it boots, and Android brings up Ethernet itself. With a U-Boot
# built with HELLO_NETCONSOLE, HELLO_EXTRA_ARGS='${hello_kernel_debug}' passes its kernel settings on.
# Needs: root, sfdisk, mkfs.vfat, mkfs.ext4, partprobe, wipefs, cmp
set -euo pipefail
prod=${1:?usage: write-emmc.sh <product out dir> <storage U-Boot dir> <block device>}
ub=${2:?usage: write-emmc.sh <product out dir> <storage U-Boot dir> <block device>}
dev=${3:?usage: write-emmc.sh <product out dir> <storage U-Boot dir> <block device>}
want=${HELLO_EMMC_SECTORS:-15269888}
[ "$(id -u)" = 0 ] || { echo "run as root" >&2; exit 1; }
[ "${HELLO_I_MEAN_EMMC:-}" = yes ] || { echo "set HELLO_I_MEAN_EMMC=yes: this erases the HELLO's eMMC" >&2; exit 1; }
[ -b "$dev" ] || { echo "$dev is not a block device" >&2; exit 1; }
name=$(basename "$dev")
[ "$(tr -d ' ' < /sys/block/$name/device/model 2>/dev/null)" = UMSdisk0 ] || { echo "$dev is not U-Boot's USB disk; refusing" >&2; exit 1; }
[ "$(cat /sys/block/$name/size)" = "$want" ] || { echo "$dev has $(cat /sys/block/$name/size) sectors, not the HELLO eMMC's $want; refusing" >&2; exit 1; }
[ "$(blockdev --getro "$dev")" = 0 ] || { echo "$dev is read-only; refusing" >&2; exit 1; }
for f in ramdisk.img system.img system_ext.img product.img vendor.img; do
    [ -s "$prod/$f" ] || { echo "missing $prod/$f" >&2; exit 1; }
done
for f in idbloader.img u-boot-dtb.img; do [ -s "$ub/$f" ] || { echo "missing $ub/$f" >&2; exit 1; }; done
dtb=${HELLO_DTB:-$(ls "$prod"/dtb/*.dtb "$prod"/*.dtb 2>/dev/null | head -1 || true)}
[ -s "$dtb" ] || { echo "no device tree found" >&2; exit 1; }
MiB=$((1024 * 1024))
declare -A size=([system]=1024 [system_ext]=256 [product]=896 [vendor]=256)
for p in system system_ext product vendor; do
    [ $(stat -c %s "$prod/$p.img") -le $(( ${size[$p]} * MiB )) ] || { echo "$p.img does not fit ${size[$p]} MiB" >&2; exit 1; }
done
[ $(stat -c %s "$ub/idbloader.img") -le $((1024 * 512)) ] || { echo "idbloader.img larger than 1024 sectors" >&2; exit 1; }
[ $(stat -c %s "$ub/u-boot-dtb.img") -le $((16384 * 512)) ] || { echo "u-boot-dtb.img larger than 8 MiB" >&2; exit 1; }

echo "Erasing the HELLO eMMC $dev ($((want / 2048)) MiB) in 10 s; Ctrl-C to stop"; sleep 10
for p in $(lsblk -nro NAME "$dev" | tail -n +2); do umount "/dev/$p" 2>/dev/null || true; done
wipefs -q -a "$dev"
L=0FC63DAF-8483-4772-8E79-3D69D8477DE4		# Linux filesystem
sfdisk -q --wipe always "$dev" >/dev/null <<TABLE
label: gpt
first-lba: 34
start=32768, size=128MiB, name=boot, type=EBD0A0A2-B9E5-4433-87C0-68B6B72699C7
size=1024MiB, name=system, type=$L
size=256MiB, name=system_ext, type=$L
size=896MiB, name=product, type=$L
size=256MiB, name=vendor, type=$L
size=32MiB, name=metadata, type=$L
name=userdata, type=$L
TABLE
partprobe "$dev"; sleep 2
part(){ local n; n=$(lsblk -nro NAME,PARTLABEL "$dev" | awk -v l="$1" '$2==l{print $1}'); echo "/dev/$n"; }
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
# SELinux: enforcing (verified 2026-12-03 on the eMMC); HELLO_SELINUX=permissive for debugging.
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
    MENU LABEL Android 17 - HELLO (eMMC)
    LINUX /boot/zImage
    INITRD /boot/ramdisk.img
    FDT /boot/rk3288-hello.dtb
    APPEND console=ttyS2,115200n8 console=tty1 loglevel=4 androidboot.hardware=hello androidboot.boot_devices=ff0f0000.mmc androidboot.boot_part_uuid=${boot_uuid} androidboot.selinux=${HELLO_SELINUX:-enforcing} androidboot.verifiedbootstate=orange androidboot.flash.locked=0 androidboot.serialno=\${serial#} firmware_class.path=/vendor/firmware rockchip_isp1.webcam_mode=1 androidboot.init_fatal_reboot_target=maskrom androidboot.console=ttyS2 sysctl.kernel.ctrl-alt-del=0 fbcon=logo-pos:center fbcon=logo-count:1 vt.global_cursor_default=0 log_buf_len=4M ${HELLO_EXTRA_ARGS:-}
CONF
sync; umount "$t"; rmdir "$t"
for p in system system_ext product vendor; do
    echo "writing $p"; dd if="$prod/$p.img" of="$(part $p)" bs=4M conv=fsync status=none
done
mkfs.ext4 -q -F -L metadata "$(part metadata)"
mkfs.ext4 -q -F -L userdata "$(part userdata)"
sync; echo 3 > /proc/sys/vm/drop_caches
for p in system system_ext product vendor; do
    cmp -n "$(stat -c %s "$prod/$p.img")" "$prod/$p.img" "$(part $p)" || { echo "read-back of $p differs; boot block NOT written" >&2; exit 1; }
done
echo "system images read back identical"

# boot block last: from now on the boot ROM starts the HELLO from its eMMC
for s in 64 1088 2112 3136 4160; do dd if="$ub/idbloader.img" of="$dev" seek=$s conv=fsync status=none; done
dd if="$ub/u-boot-dtb.img" of="$dev" seek=16384 conv=fsync status=none
sync; echo 3 > /proc/sys/vm/drop_caches
for s in 64 1088 2112 3136 4160; do
    cmp -n "$(stat -c %s "$ub/idbloader.img")" "$ub/idbloader.img" <(dd if="$dev" skip=$s count=1024 status=none) || { echo "boot block copy at $s differs" >&2; exit 1; }
done
cmp -n "$(stat -c %s "$ub/u-boot-dtb.img")" "$ub/u-boot-dtb.img" <(dd if="$dev" skip=16384 count=16384 status=none) || { echo "U-Boot at 16384 differs" >&2; exit 1; }
sfdisk --verify "$dev" >/dev/null 2>&1 && echo "GPT verified" || echo "warning: sfdisk --verify reported a problem" >&2
echo "done: the HELLO eMMC ($dev) holds the boot block, U-Boot and Android 17"

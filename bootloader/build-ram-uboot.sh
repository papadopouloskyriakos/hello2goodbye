#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Build the HELLO RAM bootloader: U-Boot v2024.01 (Firefly-RK3288 configuration plus the changes in
# u-boot-2024.01-hello.diff and hello-ram.config), packed so that the RK3288 boot ROM can run it
# from RAM over USB. Nothing in this file writes to a device.
#
# Output: out/hello-ram-uboot-loader.bin, for `rkdeveloptool db` in mask ROM mode.
#
# Needs: Linux x86_64, make, gcc-arm-linux-gnueabihf, bison, flex, swig, python3 with
# setuptools and pyelftools, libssl-dev, libgnutls28-dev, uuid-dev, device-tree-compiler, curl.
#
# Usage: build-ram-uboot.sh [--sd-boot | --sd-reader] [output-directory]
#   default:     U-Boot waits for fastboot on USB (for loading kernels over the cable)
#   --sd-boot:   U-Boot boots /extlinux/extlinux.conf from the microSD card (android/write-sd-card.sh)
# Environment: HELLO_NETCONSOLE=<ip of a PC on the same network> sends U-Boot's console to UDP port
# 6666 of that PC as well (U-Boot takes an address by DHCP), and passes the kernel a netconsole
# setting for the same port through ${hello_kernel_debug}, which the card's extlinux.conf appends.
# Receive it with `socat -u udp-recv:6666 -` or `nc -u -l 6666`.
#   --sd-reader: U-Boot offers the microSD card in the HELLO to the PC as a USB disk, so a card
#                can be written without taking it out (the eMMC is never offered); when the PC
#                ejects the disk, U-Boot boots the card
set -euo pipefail

mode=fastboot
case "${1:-}" in
    --sd-boot) mode=sd; shift ;;
    --sd-reader) mode=ums; shift ;;
esac
here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
out=$(realpath -m "${1:-$here/out}")
[ $mode = sd ] && out=$(realpath -m "${1:-$here/out-sd}")
[ $mode = ums ] && out=$(realpath -m "${1:-$here/out-sd-reader}")
work="$out/work"
jobs=$(nproc)

uboot_tag=v2024.01
uboot_sha256=a03c3c2ba9d2bea5176c6406f1f3429a79e1147be242f5a07dbd9e89b3cc83c4
rkbin_commit=3e288fe814e059dd06833495f845cab04ac20a5c
ddr_blob=bin/rk32/rk3288_ddr_400MHz_v1.12.bin

mkdir -p "$work"
cd "$work"

# 1. U-Boot source
if [ ! -d u-boot ]; then
    curl -fsSL -o u-boot.tar.gz "https://codeload.github.com/u-boot/u-boot/tar.gz/refs/tags/$uboot_tag"
    echo "$uboot_sha256  u-boot.tar.gz" | sha256sum -c -
    mkdir u-boot
    tar -xzf u-boot.tar.gz -C u-boot --strip-components=1
    patch -d u-boot -p1 < "$here/u-boot-2024.01-hello.diff"
fi

# 2. Configure and build
make -C u-boot CROSS_COMPILE=arm-linux-gnueabihf- O="$work/build" firefly-rk3288_defconfig >/dev/null
u-boot/scripts/kconfig/merge_config.sh -m -O "$work/build" "$work/build/.config" "$here/hello-ram.config" >/dev/null
if [ $mode = sd ]; then
    u-boot/scripts/config --file "$work/build/.config" --set-str BOOTCOMMAND \
        "echo HELLO U-Boot: booting from the microSD card; mmc dev 1; mmc rescan; part list mmc 1; sysboot mmc 1:1 any \${scriptaddr} /extlinux/extlinux.conf; fastboot usb 0" \
        --set-val BOOTDELAY 2
fi
if [ $mode = ums ]; then
    # mmc 1 is the microSD slot (sdmmc); mmc 0, the eMMC, is not exported
    u-boot/scripts/config --file "$work/build/.config" --set-str BOOTCOMMAND \
        "echo HELLO U-Boot: offering the microSD card as a USB disk, eject it to boot it; mmc dev 1; ums 0 mmc 1; mmc rescan; part list mmc 1; sysboot mmc 1:1 any \${scriptaddr} /extlinux/extlinux.conf; fastboot usb 0"
fi
if [ $mode != fastboot ]; then
    # Android boots (microSD): no U-Boot display. A scanout left running by U-Boot makes the
    # kernel's display IOMMU fault on U-Boot's framebuffer when it is switched on early (seen
    # with the camera nodes present), and the kernel display driver then fails to bind.
    u-boot/scripts/config --file "$work/build/.config" --disable VIDEO --disable FDT_SIMPLEFB
fi
if [ -n "${HELLO_NETCONSOLE:-}" ]; then
    u-boot/scripts/config --file "$work/build/.config" --enable NETCONSOLE
    cmd=$(sed -n 's/^CONFIG_BOOTCOMMAND="\(.*\)"$/\1/p' "$work/build/.config")
    u-boot/scripts/config --file "$work/build/.config" --set-str BOOTCOMMAND \
        "setenv autoload no; dhcp; setenv ncip $HELLO_NETCONSOLE; setenv stdout \${stdout},nc; setenv stderr \${stderr},nc; setenv hello_kernel_debug loglevel=8 printk.devkmsg=on netconsole=6665@\${ipaddr}/eth0,6666@$HELLO_NETCONSOLE/; version; $cmd"
fi
make -C u-boot CROSS_COMPILE=arm-linux-gnueabihf- O="$work/build" olddefconfig >/dev/null
make -C u-boot -j"$jobs" CROSS_COMPILE=arm-linux-gnueabihf- O="$work/build" >/dev/null

# 3. Relocation shim (the boot ROM does not run downloaded code at address 0)
arm-linux-gnueabihf-gcc -c -march=armv7-a -mfpu=vfpv3-d16 -o shim.o "$here/reloc-shim.S"
arm-linux-gnueabihf-ld -Ttext=0 -o shim.elf shim.o
arm-linux-gnueabihf-objcopy -O binary shim.elf shim.bin

# 4. One RAM image: [shim, 256 B][SPL ... U-Boot image header at 0xFFFC0][padding to 0x190000]
python3 - "$work" <<'PY'
import struct, sys
w = sys.argv[1]
shim = open(f"{w}/shim.bin", "rb").read()
spl = open(f"{w}/build/spl/u-boot-spl.bin", "rb").read()
uboot = open(f"{w}/build/u-boot-dtb.img", "rb").read()
magic, _, _, _, load, entry = struct.unpack(">6I", uboot[:24])
if magic != 0x27051956 or load != 0x00100000:
    sys.exit(f"unexpected U-Boot image header: magic {magic:#x}, load {load:#x}")
if len(shim) != 0x100:
    sys.exit(f"shim is {len(shim)} bytes, expected 256")
header_at = 0x00100000 - 0x40
if len(spl) > header_at:
    sys.exit("SPL too large")
payload = spl + bytes(header_at - len(spl)) + uboot
limit = 0x190000
if len(payload) > limit:
    sys.exit("payload larger than the shim copies")
open(f"{w}/hello-ram-payload.bin", "wb").write(shim + payload + bytes(limit - len(payload)))
PY

# 5. Rockchip DDR init (471) + our payload (472), merged with Rockchip's boot_merger
mkdir -p rkbin/bin/rk32 rkbin/tools rkbin/bin/hello
for f in "$ddr_blob" tools/boot_merger; do
    [ -s "rkbin/$f" ] || curl -fsSL -o "rkbin/$f" "https://raw.githubusercontent.com/rockchip-linux/rkbin/$rkbin_commit/$f"
done
chmod +x rkbin/tools/boot_merger
cp hello-ram-payload.bin rkbin/bin/hello/
cat > rkbin/HELLO-RAM-UBOOT.ini <<INI
[CHIP_NAME]
NAME=RK320A
[VERSION]
MAJOR=2
MINOR=58
[CODE471_OPTION]
NUM=1
Path1=$ddr_blob
Sleep=1
[CODE472_OPTION]
NUM=1
Path1=bin/hello/hello-ram-payload.bin
[LOADER_OPTION]
NUM=2
LOADER1=FlashData
LOADER2=FlashBoot
FlashData=$ddr_blob
FlashBoot=bin/hello/hello-ram-payload.bin
[OUTPUT]
PATH=hello-ram-uboot-loader.bin
INI
(cd rkbin && rm -f hello-ram-uboot-loader.bin && ./tools/boot_merger HELLO-RAM-UBOOT.ini >/dev/null)
cp rkbin/hello-ram-uboot-loader.bin "$out/"
sha256sum "$out/hello-ram-uboot-loader.bin"
echo "Built $out/hello-ram-uboot-loader.bin"

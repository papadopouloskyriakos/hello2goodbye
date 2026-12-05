#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
#
# Build the HELLO bring-up kernel: Linux 6.18.60 with the cumulative patch and configuration of the
# Firefly-RK3288 Android port (https://github.com/hehuang139/android-firefly-rk3288), the HELLO
# device trees from kernel/dts, hello-test.config, and the self-recovering test system from
# kernel/test-initramfs built in. Nothing here writes to a device.
#
# Output (in the output directory): zImage, rk3288-hello.dtb, rk3288-hello-fbdebug.dtb.
# Needs: gcc-arm-linux-gnueabihf, g++-arm-linux-gnueabihf, make, bison, flex, bc, libssl-dev,
# device-tree-compiler, curl, git, meson, ninja.
#
# Usage: build-test-kernel.sh [--android] [output-directory]
#   --android: build the kernel for the Android product instead (no built-in test system;
#              copy zImage and rk3288-hello.dtb to android/device/solaborate/hello/prebuilts).
set -euo pipefail
flavor=test; [ "${1:-}" = --android ] && { flavor=android; shift; }
here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
suffix=""; [ "$flavor" = android ] && suffix=-android
out=$(realpath -m "${1:-$here/out$suffix}"); work="$out/work"; jobs=$(nproc)
linux=linux-6.18.60
linux_sha256=3c2f44ef6acc021a7ad444d9a2e6ec1ef488ff09368793d0004a6080f69d621e
firefly_commit=6c334b8
media_commit=d5c9a73c7fe96da01d9df3c82924aaf94adad08c
busybox=busybox-1.36.1
v4l_utils=v4l-utils-1.28.1
v4l_utils_sha256=0fa075ce59b6618847af6ea191b6155565ccaa44de0504581ddfed795a328a82
mkdir -p "$work"; cd "$work"

[ -d firefly ] || git clone -q https://github.com/hehuang139/android-firefly-rk3288.git firefly
git -C firefly checkout -q "$firefly_commit"
[ -d media ] || git clone -q https://github.com/ohayoyogi/rk3288-mainline-media.git media
git -C media checkout -q "$media_commit"
if [ ! -d "$linux" ]; then
    curl -fsSL -o "$linux.tar.xz" "https://cdn.kernel.org/pub/linux/kernel/v6.x/$linux.tar.xz"
    echo "$linux_sha256  $linux.tar.xz" | sha256sum -c -
    tar -xJf "$linux.tar.xz"
    (
        cd "$linux"
        patch -p1 -s < "$work/firefly/kernel/final/linux-6.18.60-firefly-final.patch"
        # RK3288 ISP (rkisp1) and D-PHY RX0 support; 0005 is for an HDMI bridge and not needed
        for p in 0002 0003 0004 0006 0007 0008; do
            patch -p1 -s < "$(ls "$work"/media/patches/camera/$p-*.patch)"
        done
        # H.264 encoding on the RK3288's Hantro H1 (RFC stateless encoder uAPI; 0001-0006 carry
        # the shared encoder code, 0012 and 0014 are debug only). Hunks that only add blank lines
        # are dropped: one of them (0002, rk3288_vpu_hw_init) clashes with the Firefly patch.
        for p in 0001 0002 0003 0004 0005 0006 0007 0008 0009 0010 0011 0013; do
            python3 - "$(ls "$work"/media/patches/h264enc/$p-*.patch)" <<'PY' | patch -p1 -s
import re, sys
out, hunk = [], None
def flush():
    if hunk is not None:
        added = [l for l in hunk[1:] if l.startswith("+")]
        removed = [l for l in hunk[1:] if l.startswith("-")]
        if removed or any(l.strip() != "+" for l in added):
            out.extend(hunk)
for line in open(sys.argv[1]).read().split("\n"):
    if line.startswith("@@ "):
        flush(); hunk = [line]
    elif hunk is not None and (line[:1] in (" ", "+", "-") or line == ""):
        if line.startswith("--- ") or line == "-- ":
            flush(); hunk = None; out.append(line)
        else:
            hunk.append(line)
    else:
        flush(); hunk = None; out.append(line)
flush()
sys.stdout.write("\n".join(out))
PY
        done
        for p in "$here"/patches/*.patch; do patch -p1 -s < "$p"; done
        echo 'obj-$(CONFIG_VIDEO_IMX317) += imx317.o' >> drivers/media/i2c/Makefile
        python3 - drivers/media/i2c/Kconfig <<'PY'
import sys
p = sys.argv[1]; t = open(p).read()
entry = """config VIDEO_IMX317
	tristate "Sony IMX317 sensor support"
	help
	  Sony IMX317 camera sensor, 2-lane MIPI CSI-2 (Solaborate HELLO).

"""
t = t.replace("config VIDEO_IMX319\n", entry + "config VIDEO_IMX319\n", 1)
open(p, "w").write(t)
PY
    )
fi

# out-of-tree driver: copied on every run, so edits reach an existing tree
cmp -s "$here/drivers/imx317.c" "$linux/drivers/media/i2c/imx317.c" || \
    cp "$here/drivers/imx317.c" "$linux/drivers/media/i2c/imx317.c"

# static busybox and the reboot helper for the test system
if [ ! -x busybox.bin ]; then
    curl -fsSL -o "$busybox.tar.bz2" "https://busybox.net/downloads/$busybox.tar.bz2"
    rm -rf bb && mkdir bb && tar -xjf "$busybox.tar.bz2" -C bb --strip-components=1
    make -C bb ARCH=arm CROSS_COMPILE=arm-linux-gnueabihf- defconfig >/dev/null
    sed -i 's/^# CONFIG_STATIC is not set/CONFIG_STATIC=y/; s/^CONFIG_TC=y/# CONFIG_TC is not set/' bb/.config
    (set +o pipefail; yes "" | make -C bb ARCH=arm CROSS_COMPILE=arm-linux-gnueabihf- oldconfig >/dev/null)
    make -C bb -j"$jobs" ARCH=arm CROSS_COMPILE=arm-linux-gnueabihf- busybox >/dev/null 2>&1
    cp bb/busybox busybox.bin
fi
arm-linux-gnueabihf-gcc -static -Os -o reboot-to "$here/test-initramfs/reboot-to.c"

# static media-ctl and v4l2-ctl for camera tests (needs meson and ninja)
if [ ! -x v4l2-ctl ]; then
    curl -fsSL -o "$v4l_utils.tar.xz" "https://linuxtv.org/downloads/v4l-utils/$v4l_utils.tar.xz"
    echo "$v4l_utils_sha256  $v4l_utils.tar.xz" | sha256sum -c -
    rm -rf "$v4l_utils" && tar -xJf "$v4l_utils.tar.xz"
    cat > v4l-cross.txt <<CROSS
[binaries]
c = 'arm-linux-gnueabihf-gcc'
cpp = 'arm-linux-gnueabihf-g++'
ar = 'arm-linux-gnueabihf-ar'
strip = 'arm-linux-gnueabihf-strip'
pkg-config = 'false'
[host_machine]
system = 'linux'
cpu_family = 'arm'
cpu = 'armv7'
endian = 'little'
[built-in options]
c_link_args = ['-static']
cpp_link_args = ['-static']
CROSS
    meson setup "$v4l_utils/build" "$v4l_utils" --cross-file v4l-cross.txt \
        -Ddefault_library=static -Dprefer_static=true -Dbpf=disabled -Dlibdvbv5=disabled \
        -Dv4l-plugins=false -Dv4l-wrappers=false -Dqv4l2=disabled -Dqvidcap=disabled \
        -Dgconv=disabled -Djpeg=disabled -Dudevdir=/tmp -Ddoxygen-doc=disabled \
        -Dv4l2-tracer=disabled >/dev/null
    ninja -C "$v4l_utils/build" utils/media-ctl/media-ctl utils/v4l2-ctl/v4l2-ctl >/dev/null 2>&1
    arm-linux-gnueabihf-strip -o media-ctl "$v4l_utils/build/utils/media-ctl/media-ctl"
    arm-linux-gnueabihf-strip -o v4l2-ctl "$v4l_utils/build/utils/v4l2-ctl/v4l2-ctl"
fi
cat > initramfs.list <<LIST
dir /dev 755 0 0
nod /dev/console 600 0 0 c 5 1
nod /dev/null 666 0 0 c 1 3
dir /bin 755 0 0
dir /proc 755 0 0
dir /sys 755 0 0
dir /tmp 1777 0 0
file /bin/busybox $work/busybox.bin 755 0 0
slink /bin/sh busybox 777 0 0
file /bin/reboot-to $work/reboot-to 755 0 0
file /bin/media-ctl $work/media-ctl 755 0 0
file /bin/v4l2-ctl $work/v4l2-ctl 755 0 0
file /init $here/test-initramfs/init 755 0 0
LIST
# Optional Wi-Fi firmware for the AP6356S (BCM4356), taken from your own stock backup: set
# HELLO_WIFI_FW to fw_bcm4356a2_ag.bin and HELLO_WIFI_NVRAM to nvram_ap6356.txt (both found in the
# stock /system/etc/firmware). They are not distributed with this repository.
if [ -n "${HELLO_WIFI_FW:-}" ] && [ -n "${HELLO_WIFI_NVRAM:-}" ]; then
    cat >> initramfs.list <<LIST
dir /lib 755 0 0
dir /lib/firmware 755 0 0
dir /lib/firmware/brcm 755 0 0
file /lib/firmware/brcm/brcmfmac4356-sdio.bin $HELLO_WIFI_FW 644 0 0
file /lib/firmware/brcm/brcmfmac4356-sdio.txt $HELLO_WIFI_NVRAM 644 0 0
LIST
fi

# device trees
cp "$here"/dts/*.dts "$here"/dts/*.dtsi "$linux/arch/arm/boot/dts/rockchip/"
grep -q rk3288-hello.dtb "$linux/arch/arm/boot/dts/rockchip/Makefile" || \
    sed -i 's/^\trk3288-firefly.dtb \\/\trk3288-firefly.dtb \\\n\trk3288-hello.dtb \\\n\trk3288-hello-fbdebug.dtb \\/' "$linux/arch/arm/boot/dts/rockchip/Makefile"

# boot logo of the Android kernel: the project's wordmark in place of the penguin (only rewritten
# when it changes, so an unchanged logo is not rebuilt)
if [ "$flavor" = android ]; then
    python3 -I "$here/logo/make-logo-ppm.py" "$here/../docs/brand/hello2goodbye-wordmark.png" logo.ppm >/dev/null
    cmp -s logo.ppm "$linux/drivers/video/logo/logo_linux_clut224.ppm" || \
        cp logo.ppm "$linux/drivers/video/logo/logo_linux_clut224.ppm"
fi

# configuration and build
mkdir -p build
cp firefly/kernel/final/firefly-rk3288-final.config build/.config
"$linux/scripts/kconfig/merge_config.sh" -m -O build build/.config "$here/hello-test.config" >/dev/null
[ "$flavor" = android ] && \
    "$linux/scripts/kconfig/merge_config.sh" -m -O build build/.config "$here/android-base.config" >/dev/null
if [ "$flavor" = test ]; then
    "$linux/scripts/config" --file build/.config --set-str INITRAMFS_SOURCE "$work/initramfs.list" \
        --disable KERNEL_GZIP --disable INITRAMFS_COMPRESSION_GZIP
else
    # no panic on slow I/O: a first Android boot from a microSD card can block tasks for a while
    "$linux/scripts/config" --file build/.config --set-str INITRAMFS_SOURCE "" --disable KERNEL_GZIP \
        --disable BOOTPARAM_HUNG_TASK_PANIC --disable BOOTPARAM_SOFTLOCKUP_PANIC
fi
# the version line (uname -v, /proc/version) names user@host of the build: keep the build machine's out
export KBUILD_BUILD_USER=builder KBUILD_BUILD_HOST=builder
make -C "$linux" ARCH=arm CROSS_COMPILE=arm-linux-gnueabihf- O="$work/build" olddefconfig >/dev/null
make -C "$linux" -j"$jobs" ARCH=arm CROSS_COMPILE=arm-linux-gnueabihf- O="$work/build" \
    zImage rockchip/rk3288-hello.dtb rockchip/rk3288-hello-fbdebug.dtb >/dev/null
cp build/arch/arm/boot/zImage build/arch/arm/boot/dts/rockchip/rk3288-hello*.dtb "$out/"
ls -l "$out"/zImage "$out"/*.dtb

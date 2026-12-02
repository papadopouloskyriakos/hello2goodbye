#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
#
# Build the HELLO bring-up kernel: Linux 6.18.60 with the cumulative patch and configuration of the
# Firefly-RK3288 Android port (https://github.com/hehuang139/android-firefly-rk3288), the HELLO
# device trees from kernel/dts, hello-test.config, and the self-recovering test system from
# kernel/test-initramfs built in. Nothing here writes to a device.
#
# Output (in the output directory): zImage, rk3288-hello.dtb, rk3288-hello-fbdebug.dtb.
# Needs: gcc-arm-linux-gnueabihf, make, bison, flex, bc, libssl-dev, device-tree-compiler, curl, git.
#
# Usage: build-test-kernel.sh [output-directory]
set -euo pipefail
here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
out=$(realpath -m "${1:-$here/out}"); work="$out/work"; jobs=$(nproc)
linux=linux-6.18.60
linux_sha256=3c2f44ef6acc021a7ad444d9a2e6ec1ef488ff09368793d0004a6080f69d621e
firefly_commit=6c334b8
busybox=busybox-1.36.1
mkdir -p "$work"; cd "$work"

[ -d firefly ] || git clone -q https://github.com/hehuang139/android-firefly-rk3288.git firefly
git -C firefly checkout -q "$firefly_commit"
if [ ! -d "$linux" ]; then
    curl -fsSL -o "$linux.tar.xz" "https://cdn.kernel.org/pub/linux/kernel/v6.x/$linux.tar.xz"
    echo "$linux_sha256  $linux.tar.xz" | sha256sum -c -
    tar -xJf "$linux.tar.xz"
    (cd "$linux" && patch -p1 -s < "$work/firefly/kernel/final/linux-6.18.60-firefly-final.patch")
fi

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
file /init $here/test-initramfs/init 755 0 0
LIST

# device trees
cp "$here"/dts/*.dts "$linux/arch/arm/boot/dts/rockchip/"
grep -q rk3288-hello.dtb "$linux/arch/arm/boot/dts/rockchip/Makefile" || \
    sed -i 's/^\trk3288-firefly.dtb \\/\trk3288-firefly.dtb \\\n\trk3288-hello.dtb \\\n\trk3288-hello-fbdebug.dtb \\/' "$linux/arch/arm/boot/dts/rockchip/Makefile"

# configuration and build
mkdir -p build
cp firefly/kernel/final/firefly-rk3288-final.config build/.config
"$linux/scripts/kconfig/merge_config.sh" -m -O build build/.config "$here/hello-test.config" >/dev/null
"$linux/scripts/config" --file build/.config --set-str INITRAMFS_SOURCE "$work/initramfs.list" \
    --disable KERNEL_GZIP --disable INITRAMFS_COMPRESSION_GZIP
make -C "$linux" ARCH=arm CROSS_COMPILE=arm-linux-gnueabihf- O="$work/build" olddefconfig >/dev/null
make -C "$linux" -j"$jobs" ARCH=arm CROSS_COMPILE=arm-linux-gnueabihf- O="$work/build" \
    zImage rockchip/rk3288-hello.dtb rockchip/rk3288-hello-fbdebug.dtb >/dev/null
cp build/arch/arm/boot/zImage build/arch/arm/boot/dts/rockchip/rk3288-hello*.dtb "$out/"
ls -l "$out"/zImage "$out"/*.dtb

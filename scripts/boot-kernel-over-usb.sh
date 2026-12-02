#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
#
# With the HELLO RAM bootloader waiting for fastboot (scripts/ram-boot-uboot.sh), upload a Linux
# zImage and a device tree into RAM and start the kernel. Nothing is written to any storage.
#
# Before starting the kernel the hardware watchdog is armed. A kernel that hangs hard resets the
# board, which then boots its stock system again. A kernel that runs takes the watchdog over
# (Linux dw_wdt driver) and keeps it fed.
#
# Usage: boot-kernel-over-usb.sh <zImage> <dtb> ["kernel command line"]
set -u
kernel=${1:?usage: boot-kernel-over-usb.sh <zImage> <dtb> ["cmdline"]}
dtb=${2:?usage: boot-kernel-over-usb.sh <zImage> <dtb> ["cmdline"]}
# watchdog.handle_boot_enabled=0: the kernel does not feed the running watchdog by itself, so a
# kernel that never reaches its userspace (which feeds it) is reset instead of hanging.
args="${3:-console=ttyS2,115200n8 console=tty1 loglevel=7} panic=5 watchdog.handle_boot_enabled=0"
buf=0x800800        # U-Boot fastboot buffer
dtb_at=0x01f00000
kernel_at=0x02000000
run(){ printf '%-60s ' "$1"; timeout 20 fastboot oem run:"$1" 2>&1 | grep -oE "OKAY|FAILED.*" | head -1; }
stage(){ timeout 120 fastboot stage "$1" 2>&1 | grep -E "OKAY|FAIL" | head -1; }
hex(){ printf '0x%x' "$(stat -c %s "$1")"; }

timeout 5 fastboot devices | grep -qi fastboot || { echo "No fastboot device." >&2; exit 1; }
run "setenv bootargs $args"
stage "$dtb" && run "cp.b $buf $dtb_at $(hex "$dtb")"
stage "$kernel" && run "cp.b $buf $kernel_at $(hex "$kernel")"
run "fdt addr $dtb_at"
# DesignWare watchdog at 0xff800000: longest timeout, then enable with reset on timeout
run "mw.l 0xff800004 0xf"
run "mw.l 0xff80000c 0x76"
run "mw.l 0xff800000 0x1"
echo "Starting the kernel; the fastboot connection ends here."
timeout 8 fastboot oem run:"bootz $kernel_at - $dtb_at" >/dev/null 2>&1
exit 0

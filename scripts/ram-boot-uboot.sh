#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
#
# Start the HELLO RAM bootloader (bootloader/build-ram-uboot.sh) on a HELLO connected over USB.
# It goes through the chip's mask ROM and runs entirely from RAM: nothing is written to the eMMC,
# and unplugging the power returns the device to the system on its eMMC.
#
# The HELLO must be in Rockchip loader mode or mask ROM mode first
# (see docs/hardware.md#flashing-mode), or running Android 17 from this project with USB adb (it is
# sent to mask ROM with `adb reboot maskrom`), or running the opened-up stock Android on the
# network (docs/stock-adb.md) with HELLO_ADB=<ip>:5555 set.
#
# Usage: ram-boot-uboot.sh <hello-ram-uboot-loader.bin>
# Environment: RKDEVELOPTOOL (default: rkdeveloptool from PATH), HELLO_ADB (optional)
set -u
loader=${1:?usage: ram-boot-uboot.sh <hello-ram-uboot-loader.bin>}
R=${RKDEVELOPTOOL:-rkdeveloptool}
mode(){ timeout 6 "$R" ld 2>/dev/null | grep -oE "Loader|Maskrom" | head -1; }
on_usb(){ lsusb -d 2207: >/dev/null 2>&1; }

if ! on_usb && [ -n "${HELLO_ADB:-}" ]; then
    adb connect "$HELLO_ADB" >/dev/null 2>&1
    adb -s "$HELLO_ADB" reboot loader
    for _ in $(seq 1 15); do on_usb && break; sleep 2; done
elif ! on_usb && [ "$(timeout 5 adb -d get-state 2>/dev/null)" = device ]; then
    echo "Android on USB adb: restarting it into mask ROM mode."
    timeout 15 adb -d reboot maskrom >/dev/null 2>&1
    for _ in $(seq 1 20); do on_usb && break; sleep 2; done
    sleep 2
fi
on_usb || { echo "No HELLO on USB. Put it in loader mode first." >&2; exit 1; }
if [ "$(mode)" = Loader ]; then
    timeout 15 "$R" reboot-maskrom >/dev/null 2>&1
    sleep 4
fi
[ "$(mode)" = Maskrom ] || { echo "Could not reach mask ROM mode (device reports: $(mode))." >&2; exit 1; }
timeout 60 "$R" db "$loader" || exit 1
# The fastboot builds wait for fastboot; the --sd-reader and --emmc-reader builds offer a disk
# that the PC lists as "UMS disk 0".
for _ in $(seq 1 30); do
    timeout 3 fastboot devices 2>/dev/null | grep -qi fastboot && { echo "U-Boot is running and waiting for fastboot."; exit 0; }
    for d in /sys/block/sd*; do
        [ -r "$d/device/model" ] || continue
        [ "$(tr -d ' ' < "$d/device/model")" = UMSdisk0 ] &&
            { echo "U-Boot offers the HELLO's storage as /dev/$(basename "$d")."; exit 0; }
    done
    sleep 1
done
echo "Loaded, but U-Boot appeared neither as a fastboot device nor as a USB disk." >&2
exit 1

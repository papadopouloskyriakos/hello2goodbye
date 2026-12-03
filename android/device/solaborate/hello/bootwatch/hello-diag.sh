#!/vendor/bin/sh
# SPDX-License-Identifier: Apache-2.0
#
# hello-diag (debug builds only): a flight recorder for bring-up. Each boot gets its own directory
# under /data/vendor/hello/diag (the newest 5 are kept); the files can be read with adb, or on a PC
# through the eMMC export of the RAM U-Boot when Android did not finish booting.
#
#   logcat.txt          all log buffers, written continuously (rotated at 8 MiB, 4 files)
#   dmesg-first.txt     kernel log as early as /data is writable (kernel boot from 0 s)
#   dmesg.txt           kernel log, refreshed every round
#   state-NNN.txt       display, GPU, USB gadget and service state, every 30 s for 20 minutes
#
# It also prints one short line per round to the kernel log, so a network console shows where
# Android is and which address the board has.

base=/data/vendor/hello/diag
mkdir -p $base
# Number this boot after the highest record and keep the newest 5 (this one included). A record
# holds up to 32 MiB of log; without a limit, a HELLO that is switched off every night would fill
# /data within months (99 records, 539 MiB, on 2026-12-04).
keep=5
boots() { ls $base | sed -n 's/^boot-\([0-9][0-9]*\)$/\1/p' | sort -n; }
last=$(boots | tail -n 1)
n=$(( ${last:-0} + 1 ))
for old in $(boots); do
    [ $old -le $((n - keep)) ] && rm -rf $base/boot-$old
done
d=$base/boot-$n
mkdir -p $d

kmsg() { echo "hello-diag: $*" > /dev/kmsg; }

[ -d /sys/kernel/debug/devices_deferred ] || [ -e /sys/kernel/debug/devices_deferred ] ||
    mount -t debugfs debugfs /sys/kernel/debug 2>/dev/null

cat /proc/sys/kernel/random/boot_id > $d/boot_id
cat /proc/cmdline > $d/cmdline
dmesg > $d/dmesg-first.txt
/system/bin/logcat -b all -v threadtime -f $d/logcat.txt -r 8192 -n 4 &

state() {
    echo "== uptime"; cat /proc/uptime
    echo "== /dev/dri"; ls -l /dev/dri
    echo "== /sys/class/drm"; ls /sys/class/drm
    for s in /sys/class/drm/card*-*/status; do [ -e "$s" ] && echo "$s: $(cat $s)"; done
    for n in /sys/class/drm/card*/device/driver; do [ -e "$n" ] && echo "$n -> $(readlink $n)"; done
    echo "== devices_deferred"; cat /sys/kernel/debug/devices_deferred
    echo "== /dev/dma_heap"; ls -l /dev/dma_heap
    echo "== usb"; ls /sys/class/udc
    for f in /sys/class/udc/*/state /sys/class/udc/*/function /sys/class/udc/*/current_speed; do
        [ -e "$f" ] && echo "$f: $(cat $f)"
    done
    echo "g1/UDC: $(cat /config/usb_gadget/g1/UDC)"
    echo "ffs.adb/ready: $(cat /config/usb_gadget/g1/functions/ffs.adb/ready)"
    ls -l /config/usb_gadget/g1/configs/b.1 /dev/usb-ffs/adb
    echo "== properties"; getprop
    echo "== processes"; ps -A -o PID,PPID,USER,STAT,NAME
    echo "== network"; ip addr; ip route
    echo "== memory"; head -5 /proc/meminfo
}

i=0
while [ $i -lt 40 ]; do
    i=$((i + 1))
    f=$(printf '%s/state-%03d.txt' $d $i)
    state > $f 2>&1
    dmesg > $d/dmesg.txt
    sync
    ip=$(ip -4 -o addr show eth0 2>/dev/null | awk '{print $4}')
    kmsg "boot-$n round $i eth0=${ip:-none} boot_completed=$(getprop sys.boot_completed) dri=$(ls /dev/dri 2>/dev/null | tr '\n' ' ')"
    sleep 30
done
kmsg "boot-$n recorder finished; logcat continues"

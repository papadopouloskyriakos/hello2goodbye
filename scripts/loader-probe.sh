#!/usr/bin/env bash
# Probe what the stock HELLO loader will start, without anyone touching the device.
#
# Each test image is written to the RECOVERY partition and the loader is told (through the misc
# partition) to boot recovery once. From the loader's source: if it cannot load that image it
# tries the "backup" partition and then drops into rockusb, which the PC can see. So there are
# three outcomes:
#   BOOTED   the device answers on the network (stock-kernel variants bring Android up)
#   REJECTED the device reappears in rockusb loader mode: the loader refused or failed to load it
#   SILENT   neither within the timeout: the kernel was entered and did not come up
# After each test the misc command is cleared. The stock boot partition is never touched.
#
# Usage: loader-probe.sh <rkdeveloptool> <device-ip> <stock-misc.img> <label> <image> [<label> <image> ...]
set -uo pipefail
R="$1"; IP="$2"; MISC_STOCK="$3"; shift 3
A="adb -s $IP:5555"
RECOVERY=$((0x26000)); MISC=$((0x4000))
T=$(mktemp -d)
# bootloader message: command field at byte 0x4000 of misc
python3 -I -c 'import sys; open(sys.argv[1],"wb").write(b"boot-recovery".ljust(32,b"\0")+b"\0"*32+b"recovery\n".ljust(1024,b"\0")+b"\0"*(2048-1088))' "$T/bcb.bin"
dd if="$MISC_STOCK" of="$T/bcb-clear.bin" bs=512 skip=32 count=4 status=none
say(){ echo "$(date +%T) $*"; }
in_loader(){ lsusb -d 2207: >/dev/null 2>&1; }
android_up(){ ping -c1 -W1 "$IP" >/dev/null 2>&1 && timeout 5 adb connect "$IP:5555" >/dev/null 2>&1 && [ "$($A shell getprop sys.boot_completed </dev/null 2>/dev/null | tr -d '\r')" = 1 ]; }
wait_for(){ local what=$1 secs=$2 i=0; while [ $i -lt $secs ]; do $what && return 0; sleep 2; i=$((i+2)); done; return 1; }
to_loader(){ in_loader && return 0; android_up || { say "device is neither in loader mode nor running Android"; return 1; }
  $A reboot loader </dev/null >/dev/null 2>&1; adb disconnect >/dev/null 2>&1; wait_for in_loader 30; }
clear_misc(){ timeout 60 "$R" wl $((MISC+32)) "$T/bcb-clear.bin" >/dev/null 2>&1; }

while [ $# -ge 2 ]; do
  label=$1; img=$2; shift 2
  say "=== $label ($(stat -c %s "$img") bytes)"
  to_loader || { say "RESULT $label: SKIPPED (cannot reach loader mode)"; break; }
  timeout 300 "$R" wl $RECOVERY "$img" >/dev/null 2>&1
  n=$(stat -c %s "$img"); timeout 120 "$R" rl $RECOVERY $n "$T/rb.bin" >/dev/null 2>&1
  cmp -s "$T/rb.bin" "$img" || { say "RESULT $label: write verification failed"; break; }
  timeout 60 "$R" wl $((MISC+32)) "$T/bcb.bin" >/dev/null 2>&1
  timeout 10 "$R" rd >/dev/null 2>&1; sleep 4
  outcome=SILENT; i=0
  while [ $i -lt 80 ]; do
    if in_loader; then outcome=REJECTED; break; fi
    if android_up; then outcome=BOOTED; break; fi
    sleep 3; i=$((i+3))
  done
  say "RESULT $label: $outcome after about $((i+4)) s"
  case $outcome in
    REJECTED) clear_misc; timeout 10 "$R" rd >/dev/null 2>&1; wait_for android_up 90 || say "note: Android did not return after clearing misc" ;;
    BOOTED)   to_loader && { clear_misc; timeout 10 "$R" rd >/dev/null 2>&1; wait_for android_up 90; } ;;
    SILENT)   say "device needs attention: it is running the test image without network; stopping"; break ;;
  esac
done
rm -rf "$T"; say "probe finished"

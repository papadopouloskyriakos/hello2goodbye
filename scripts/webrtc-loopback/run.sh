#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# WebRTC loopback in Chrome on the HELLO (camera -> encoder -> decoder, both peers on the device):
# run.sh <codec mime, e.g. video/VP8> <seconds>. Needs adb (one device), python3 and a debuggable
# build (Chrome reads its command-line file only there). No frames are saved. Restores Chrome's camera
# permission, removes the command-line file and the adb forward afterwards.
set -u; cd "$(dirname "$0")"; codec=$1; secs=$2
A(){ timeout 30 adb -d "$@" < /dev/null; }
URL=https://webrtc.github.io/samples/src/content/peerconnection/pc1/
before=$(A shell "dumpsys package com.android.chrome | grep -c 'android.permission.CAMERA: granted=true'" | tr -d '\r')
echo "$(date +%T) chrome camera granted before: $before"
A shell su 0 pm grant com.android.chrome android.permission.CAMERA
echo "_ --use-fake-ui-for-media-stream" > /tmp/chrome-command-line
A push /tmp/chrome-command-line /data/local/tmp/chrome-command-line > /dev/null
A shell am force-stop com.android.chrome
A shell am start -a android.intent.action.VIEW -d $URL -p com.android.chrome > /dev/null
sleep 10
A forward tcp:9224 localabstract:chrome_devtools_remote > /dev/null
timeout 60 python3 cdpu.py 9224 peerconnection/pc1 "window.__codec='$codec'; $(cat rtc-start.js)"
for i in $(seq 1 $((secs / 10))); do
    sleep 10
    t=$(A shell su 0 cat /sys/class/thermal/thermal_zone0/temp | tr -d '\r'); f=$(A shell cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq | tr -d '\r')
    echo "$(date +%T) $((t / 1000))C $((f / 1000))MHz $(timeout 30 python3 cdpu.py 9224 peerconnection/pc1 "$(cat rtc-stats.js)")"
done
timeout 30 python3 cdpu.py 9224 peerconnection/pc1 "$(cat rtc-stop.js)"
python3 - <<'PY'
import json, urllib.request
for p in json.load(urllib.request.urlopen("http://127.0.0.1:9224/json", timeout=10)):
    if "peerconnection/pc1" in p.get("url", ""):
        urllib.request.urlopen("http://127.0.0.1:9224/json/close/" + p["id"], timeout=10).read()
        print("tab closed")
PY
A forward --remove tcp:9224
A shell rm -f /data/local/tmp/chrome-command-line; rm -f /tmp/chrome-command-line
A shell am force-stop com.android.chrome
if [ "$before" = 0 ]; then
    A shell su 0 pm revoke com.android.chrome android.permission.CAMERA
    A shell su 0 pm clear-permission-flags com.android.chrome android.permission.CAMERA user-set user-fixed
fi
echo "$(date +%T) restored: camera granted $(A shell "dumpsys package com.android.chrome | grep -c 'android.permission.CAMERA: granted=true'" | tr -d '\r'), command line file $(A shell 'test -e /data/local/tmp/chrome-command-line && echo PRESENT || echo gone' | tr -d '\r')"

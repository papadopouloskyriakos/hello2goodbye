#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
#
# Copy what the last boot of the HELLO's Android left on its microSD card, read-only: the debug
# flight recorder (/data/vendor/hello), crash records (/data/tombstones, /data/anr), persisted
# logs (/data/misc/logd) and the boot partition's extlinux.conf. Use it before writing the card
# again. Nothing on the card is changed: ext4 is mounted with ro,noload (no journal replay).
#
# Usage: read-card-evidence.sh <card block device> <output dir>
# Needs: root
set -euo pipefail
dev=${1:?usage: read-card-evidence.sh <card block device> <output dir>}
out=${2:?usage: read-card-evidence.sh <card block device> <output dir>}
[ "$(id -u)" = 0 ] || { echo "run as root" >&2; exit 1; }
[ -b "$dev" ] || { echo "$dev is not a block device" >&2; exit 1; }
part(){ local n; n=$(lsblk -nro NAME,PARTLABEL "$dev" | awk -v l="$1" '$2==l{print $1}'); [ -n "$n" ] && echo "/dev/$n"; }
mkdir -p "$out"
t=$(mktemp -d)
trap 'umount "$t" 2>/dev/null || true; rmdir "$t"' EXIT

if p=$(part boot); then
    mount -o ro "$p" "$t"
    cp "$t/extlinux/extlinux.conf" "$out/" 2>/dev/null || true
    umount "$t"
fi
if p=$(part userdata); then
    mount -t ext4 -o ro,noload "$p" "$t"
    for d in vendor/hello tombstones anr misc/logd; do
        [ -d "$t/$d" ] && mkdir -p "$out/data/$d" && cp -a "$t/$d/." "$out/data/$d/"
    done
    umount "$t"
else
    echo "no userdata partition on $dev" >&2
fi
chmod -R a+rX "$out"
find "$out" -type f | sort

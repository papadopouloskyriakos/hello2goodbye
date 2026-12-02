#!/usr/bin/env bash
# Read-only backup of the HELLO's flash over Rockchip rockusb (loader mode).
# Issues only read commands (ld, rfi, rci, rl). Never writes to the device.
# rcb and ppt are deliberately not used: after they failed on this unit's old loader, it stopped answering until power-cycled.
# Usage: rk-backup.sh <path-to-rkdeveloptool> <output-dir>
set -euo pipefail
R="$1"; OUT="$2"; mkdir -p "$OUT"; cd "$OUT"
CHUNK=524288    # sectors per chunk (256 MiB at 512 B/sector)
# Verified on this unit with rkdeveloptool 1.32 (pine64): `rl <begin> <len> <file>` takes
# <begin> in 512-byte sectors but <len> in BYTES.

{ date -u; for c in ld rfi rci; do echo "== $c"; timeout 30 "$R" "$c" 2>&1 || true; done; } | tee info.txt

SECTORS=$(grep -oE '[0-9]+ Sectors' info.txt | grep -oE '[0-9]+' | head -1 || true)
[ -n "$SECTORS" ] || { echo "Could not read flash size; stopping." >&2; exit 1; }
echo "Flash: $SECTORS sectors ($((SECTORS/2048)) MiB)"

start=0; n=0
while [ "$start" -lt "$SECTORS" ]; do
  len=$(( SECTORS-start < CHUNK ? SECTORS-start : CHUNK ))
  f=$(printf 'flash-%03d.bin' "$n")
  if [ -f "$f" ] && [ "$(stat -c %s "$f")" -eq $((len*512)) ]; then echo "skip $f"; else
    echo "read $f: sectors $start +$len"; "$R" rl "$start" "$((len*512))" "$f" | tr "\r" "\n" | tail -1
    [ "$(stat -c %s "$f")" -eq $((len*512)) ] || { echo "short read on $f; stopping." >&2; exit 1; }; fi
  start=$((start+len)); n=$((n+1))
done
sha256sum flash-*.bin | tee SHA256SUMS
echo "Done: $n chunks in $OUT"

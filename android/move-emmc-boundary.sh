#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
#
# Move the boundary between the system and product partitions on the HELLO's installed eMMC
# (layout of write-emmc.sh), while the eMMC is exported to this PC by the RAM U-Boot
# (bootloader/build-ram-uboot.sh --emmc-reader). system gets the new size, system_ext moves with
# it, and product takes up the difference; product's end stays where it is, so boot, vendor,
# metadata and userdata keep their place, their content and their identifiers. Every partition
# and the disk keep their GPT identifiers (androidboot.boot_part_uuid stays valid).
#
# Because system_ext and product move, all three images are rewritten afterwards (with
# update-emmc-partitions.sh, which checks sizes and reads every image back).
#
# Usage: move-emmc-boundary.sh <block device> <system MiB> system=<img> system_ext=<img> product=<img>
#   e.g. 1024 to go from the old layout (system 1536 MiB, product 384 MiB) to the current one
#   (system 1024 MiB, product 896 MiB), or 1536 to go back.
# Environment: HELLO_EMMC_SECTORS (default 15269888) is the exact size the target must have;
#   HELLO_GPT_BACKUP (default ./gpt-before-<time>.txt) receives the old table (sfdisk -d format,
#   restore with: sfdisk <device> < file).
# Needs: root, sfdisk, python3, partprobe, udevadm, and update-emmc-partitions.sh next to it.
set -euo pipefail
dev=${1:?usage: move-emmc-boundary.sh <block device> <system MiB> system=<img> system_ext=<img> product=<img>}
mib=${2:?system size in MiB missing}; shift 2
want=${HELLO_EMMC_SECTORS:-15269888}
here=$(cd "$(dirname "$0")" && pwd)
[ "$(id -u)" = 0 ] || { echo "run as root" >&2; exit 1; }
[ -b "$dev" ] || { echo "$dev is not a block device" >&2; exit 1; }
name=$(basename "$dev")
[ "$(tr -d ' ' < /sys/block/$name/device/model 2>/dev/null)" = UMSdisk0 ] || { echo "$dev is not U-Boot's USB disk; refusing" >&2; exit 1; }
[ "$(cat /sys/block/$name/size)" = "$want" ] || { echo "$dev is not the HELLO eMMC ($want sectors); refusing" >&2; exit 1; }
[[ "$mib" =~ ^[0-9]+$ ]] || { echo "system size must be a number of MiB" >&2; exit 1; }
declare -A img=()
for a in "$@"; do
    p=${a%%=*}
    case "$p" in system|system_ext|product) img[$p]=${a#*=};; *) echo "only system, system_ext and product images are taken" >&2; exit 1;; esac
done
for p in system system_ext product; do
    [ -s "${img[$p]:-}" ] || { echo "image for $p missing: all three are rewritten" >&2; exit 1; }
done
[ -x "$here/update-emmc-partitions.sh" ] || [ -f "$here/update-emmc-partitions.sh" ] || { echo "update-emmc-partitions.sh not found next to this script" >&2; exit 1; }

old=$(sfdisk -d "$dev")
backup=${HELLO_GPT_BACKUP:-./gpt-before-$(date +%Y%m%d-%H%M%S).txt}
printf '%s\n' "$old" > "$backup"
echo "old table saved to $backup"

# Compute the new table: only the start/size of system, system_ext and product change.
new=$(printf '%s\n' "$old" | python3 -I -c '
import re, sys
mib = int(sys.argv[1]); sizes = {k: int(v) for k, v in (a.split("=") for a in sys.argv[2:])}
lines = sys.stdin.read().splitlines()
parts = {}
for i, l in enumerate(lines):
    m = re.match(r"^(\S+) : start=\s*(\d+), size=\s*(\d+),.*name=\"([^\"]*)\"", l)
    if m:
        parts[m.group(4)] = dict(line=i, dev=m.group(1), start=int(m.group(2)), size=int(m.group(3)))
order = ["boot", "system", "system_ext", "product", "vendor", "metadata", "userdata"]
if sorted(parts) != sorted(order):
    sys.exit("unexpected partitions: %s" % sorted(parts))
if [parts[n]["dev"] for n in order] != sorted((parts[n]["dev"] for n in order), key=lambda d: int(re.search(r"(\d+)$", d).group(1))):
    sys.exit("partitions are not numbered in the write-emmc.sh order")
s, e, p = parts["system"], parts["system_ext"], parts["product"]
if s["start"] + s["size"] != e["start"] or e["start"] + e["size"] != p["start"] or p["start"] + p["size"] != parts["vendor"]["start"]:
    sys.exit("system, system_ext, product and vendor are not contiguous")
new_sys = mib * 2048
end = p["start"] + p["size"]
ns_e = s["start"] + new_sys
ns_p = ns_e + e["size"]
np = end - ns_p
if new_sys <= 0 or np < 128 * 2048:
    sys.exit("system %d MiB leaves product only %d MiB" % (mib, np // 2048))
for n, sz in (("system", new_sys), ("system_ext", e["size"]), ("product", np)):
    if sizes[n] > sz * 512:
        sys.exit("%s image (%d bytes) larger than the new %s partition (%d bytes)" % (n, sizes[n], n, sz * 512))
def put(n, start, size):
    l = lines[parts[n]["line"]]
    l = re.sub(r"start=\s*\d+", "start=%12d" % start, l, count=1)
    lines[parts[n]["line"]] = re.sub(r"size=\s*\d+", "size=%12d" % size, l, count=1)
put("system", s["start"], new_sys); put("system_ext", ns_e, e["size"]); put("product", ns_p, np)
print("\n".join(lines))
sys.stderr.write("system %d -> %d MiB, system_ext moves %+d MiB, product %d -> %d MiB (end unchanged)\n" % (
    s["size"] // 2048, mib, (ns_e - e["start"]) // 2048, p["size"] // 2048, np // 2048))
' "$mib" system=$(stat -c %s "${img[system]}") system_ext=$(stat -c %s "${img[system_ext]}") product=$(stat -c %s "${img[product]}"))

# boot, vendor, metadata, userdata and the header lines must come out unchanged
norm(){ grep -v '^device:' | tr -s ' '; }
keep(){ grep -vE 'name="(system|system_ext|product)"' | norm; }
[ "$(printf '%s\n' "$old" | keep)" = "$(printf '%s\n' "$new" | keep)" ] || { echo "internal error: other entries would change" >&2; exit 1; }
if [ "$(printf '%s\n' "$old" | norm)" = "$(printf '%s\n' "$new" | norm)" ]; then echo "table already as requested"
else
    ! grep -q "^/dev/$name" /proc/mounts || { echo "a partition of $dev is mounted; unmount it first" >&2; exit 1; }
    printf '%s\n' "$new" | sfdisk -q --no-reread --no-tell-kernel "$dev"
    partprobe "$dev" 2>/dev/null || true
    udevadm settle --timeout=15 2>/dev/null || true
    [ "$(sfdisk -d "$dev" | norm)" = "$(printf '%s\n' "$new" | norm)" ] || { echo "table read back differs from the one written" >&2; exit 1; }
    echo "new table written and read back"
fi
bash "$here/update-emmc-partitions.sh" "$dev" system="${img[system]}" system_ext="${img[system_ext]}" product="${img[product]}"

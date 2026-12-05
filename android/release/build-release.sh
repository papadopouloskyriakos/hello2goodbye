#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
#
# Build a hello2goodbye release: the public variant of the images (HELLO_RELEASE=true, see
# device/solaborate/hello/aosp_hello.mk), signed with your own keys (make-release-keys.sh), and the
# bundle a HELLO owner downloads, whose install.sh adds the unit's own files and writes it.
# Run it after android/build-android.sh in the same work tree (it reuses that build), with the
# kernel and both bootloaders built (kernel/build-test-kernel.sh --android,
# bootloader/build-ram-uboot.sh --storage and --emmc-reader).
#
# Usage: build-release.sh <keys dir> <version> [jobs]
# Environment: WORK (default ~/hello-build), HELLO_UBOOT_STORAGE and HELLO_UBOOT_READER (default
# bootloader/out-storage and bootloader/out-emmc-reader), HELLO_KERNEL_OUT (default
# kernel/out-android).
# Output: $WORK/release/hello2goodbye-<version>.tar (+ .sha256) and the kernel and U-Boot source
# archives next to it.
set -euo pipefail
here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
repo=$(cd -- "$here/../.." && pwd)
keys=$(realpath "${1:?usage: build-release.sh <keys dir> <version> [jobs]}")
version=${2:?usage: build-release.sh <keys dir> <version> [jobs]}
jobs=${3:-12}
W=${WORK:-$HOME/hello-build}
A=$W/aosp
ubs=$(realpath "${HELLO_UBOOT_STORAGE:-$repo/bootloader/out-storage}")
ubr=$(realpath "${HELLO_UBOOT_READER:-$repo/bootloader/out-emmc-reader}")
kout=$(realpath "${HELLO_KERNEL_OUT:-$repo/kernel/out-android}")
image=firefly-android17-builder:20261104
rkbin_commit=3e288fe814e059dd06833495f845cab04ac20a5c
rel=$W/release
name=hello2goodbye-$version
stage() { echo "=== $(date -u +%FT%TZ) $*"; }
for f in releasekey platform shared media apex; do
    [ -s "$keys/$f.pk8" ] || { echo "no $f key in $keys (make-release-keys.sh)" >&2; exit 1; }
done
[ -s "$keys/apex_payload.pem" ] || { echo "no apex_payload.pem in $keys" >&2; exit 1; }
for f in "$ubs/idbloader.img" "$ubs/u-boot-dtb.img" "$ubr/hello-ram-uboot-loader.bin" \
         "$kout/zImage" "$kout/rk3288-hello.dtb"; do
    [ -s "$f" ] || { echo "missing $f" >&2; exit 1; }
done

in_builder() {
    docker run --rm --init --user "$(id -u):$(id -g)" --env HOME="$W/.home" \
        --volume /etc/passwd:/etc/passwd:ro --volume /etc/group:/etc/group:ro \
        --volume "$W:$W" --volume "$keys:$keys:ro" --workdir "$A" "$image" bash -c '
        set -eo pipefail
        export PATH='"$W"'/tools/mesa-native/install/bin:$PATH GOMAXPROCS='"$jobs"'
        export GOMEMLIMIT=18GiB SOONG_GOMEMLIMIT=24GiB SOONG_GOGC=50 SOONG_NINJA=ninja
        export BUILD_USERNAME=builder BUILD_HOSTNAME=builder HELLO_RELEASE=true
        source build/envsetup.sh >/dev/null
        export TARGET_PRODUCT=aosp_hello TARGET_RELEASE=aosp_current
        export TARGET_BUILD_VARIANT=userdebug TARGET_BUILD_TYPE=release TARGET_BUILD_APPS=
        '"$*"
}

stage "HELLO device configuration"
rsync -a --delete --exclude prebuilts "$repo/android/device/solaborate/hello/" "$A/device/solaborate/hello/"
cp "$kout/zImage" "$kout/rk3288-hello.dtb" "$A/device/solaborate/hello/prebuilts/"

stage "release build (HELLO_RELEASE=true): target files and signing tools"
in_builder "build/soong/soong_ui.bash --make-mode -j$jobs -k10 target-files-package otatools"
P=$A/out/target/product/hello
tf=$(ls -t "$P"/obj/PACKAGING/target_files_intermediates/aosp_hello-target_files*.zip | head -1)
# ro.debuggable must be 0 in whichever property file sets it, and 1 in none
dirs=()
for d in system system_ext product vendor odm ramdisk root; do
    if [ -d "$P/$d" ]; then dirs+=("$P/$d"); fi
done
props=$(find "${dirs[@]}" -name '*.prop')
[ -n "$props" ] || { echo "no property files under $P" >&2; exit 1; }
grep -h '^ro.debuggable=' $props | sort -u | grep -qx 'ro.debuggable=0' &&
    ! grep -qx 'ro.debuggable=1' $props ||
    { echo "not a release build: ro.debuggable is not 0 everywhere" >&2; exit 1; }

stage "signing with the keys in $keys"
mkdir -p "$rel/work"
python3 - "$tf" "$keys" > "$rel/work/sign-args" <<'PY'
import os, re, sys, zipfile
tf, keys = sys.argv[1:]
z = zipfile.ZipFile(tf)
args = ['-d', keys]
test = 'build/make/target/product/security/'
default = {'testkey', 'devkey', 'platform', 'shared', 'media'}
names = set()
for line in z.read('META/apkcerts.txt').decode().splitlines():
    cert = re.search(r'certificate="([^"]*)"', line).group(1)
    if cert in ('PRESIGNED', ''):
        continue
    if not cert.startswith(test):
        sys.exit('no key mapping for %s' % line)
    names.add(cert[len(test):].replace('.x509.pem', ''))
for n in sorted(names - default):
    if not os.path.exists(os.path.join(keys, n + '.pk8')):
        sys.exit('make a key named %s in %s' % (n, keys))
    args += ['-k', test + n + '=' + os.path.join(keys, n)]
for line in z.read('META/apexkeys.txt').decode().splitlines():
    f = dict(re.findall(r'(\w+)="([^"]*)"', line))
    if f.get('private_key') == 'PRESIGNED':
        continue
    args += ['-e', f['name'] + '=' + os.path.join(keys, 'apex'),
             '--extra_apex_payload_key', f['name'] + '=' + os.path.join(keys, 'apex_payload.pem')]
print('\n'.join(args))
PY
signed=$rel/work/$name-target_files-signed.zip
rm -f "$signed" "$rel/work/img.zip"
in_builder "export PATH=out/host/linux-x86/bin:\$PATH; mapfile -t a < $rel/work/sign-args;
    sign_target_files_apks -o \"\${a[@]}\" $tf $signed
    img_from_target_files $signed $rel/work/img.zip"

stage "checking the signatures"
python3 - "$signed" "$A/build/make/target/product/security" <<'PY'
import re, sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
bad = [l for l in z.read('META/apkcerts.txt').decode().splitlines()
       if 'build/make/target/product/security/' in l]
bad += [l for l in z.read('META/apexkeys.txt').decode().splitlines()
        if 'build/make/target/product/security/' in l or '.avbpubkey"' in l and 'testkey' in l]
tags = re.search(r'^ro\.build\.tags=(.*)$', z.read('SYSTEM/build.prop').decode(), re.M).group(1)
if bad or tags != 'release-keys':
    sys.exit('still signed with test keys (tags %s):\n%s' % (tags, '\n'.join(bad[:20])))
print('every app and APEX module is mapped to the release keys; build tags', tags)
PY
platform_test=$(openssl x509 -in "$A/build/make/target/product/security/platform.x509.pem" -noout -fingerprint -sha256)
unzip -p "$signed" SYSTEM/framework/framework-res.apk > "$rel/work/framework-res.apk"
certs=$(in_builder "out/host/linux-x86/bin/apksigner verify --print-certs $rel/work/framework-res.apk")
got=$(printf '%s\n' "$certs" | sed -n 's/.*certificate SHA-256 digest: //p' | sed -n 1p)
[ -n "$got" ] && ! echo "$platform_test" | tr -d ':' | grep -qi "$got" ||
    { echo "framework-res.apk is still signed with the test platform key" >&2; exit 1; }
echo "framework-res.apk certificate SHA-256 $got (not the test key)"

stage "bundle $name"
b=$rel/$name
rm -rf "$b"; mkdir -p "$b/images" "$b/boot" "$b/bootloader" "$b/files" "$b/licenses"
(cd "$rel/work" && rm -rf img && mkdir img && cd img && unzip -q ../img.zip)
for p in system system_ext product vendor; do
    i=$rel/work/img/$p.img
    if [ "$(head -c 4 "$i" | od -An -tx1 | tr -d ' ')" = 3aff26ed ]; then
        in_builder "out/host/linux-x86/bin/simg2img $i $i.raw" && mv "$i.raw" "$i"
    fi
    xz -T0 -6 -c "$i" > "$b/images/$p.img.xz"
done
# The signing tool leaves the boot ramdisk alone (no keys in it here): check, then take the build's
python3 - "$tf" "$signed" <<'PY'
import sys, zipfile
a, b = (zipfile.ZipFile(p) for p in sys.argv[1:])
ra = {i.filename: i.CRC for i in a.infolist() if i.filename.startswith('BOOT/RAMDISK/')}
rb = {i.filename: i.CRC for i in b.infolist() if i.filename.startswith('BOOT/RAMDISK/')}
sys.exit(0 if ra == rb else 'signing changed the ramdisk: build it from the signed target files')
PY
cp "$P/ramdisk.img" "$b/images/ramdisk.img"
cp "$kout/zImage" "$kout/rk3288-hello.dtb" "$b/boot/"
cp "$ubs/idbloader.img" "$ubs/u-boot-dtb.img" "$ubr/hello-ram-uboot-loader.bin" "$b/bootloader/"
cp "$here/bundle/install.sh" "$here/bundle/restore.sh" "$here/bundle/hello-release-tool.py" \
   "$here/bundle/README.md" "$b/"
cp "$repo/android/device/solaborate/hello/camera/make-camera-tuning.py" "$repo/android/write-emmc.sh" \
   "$repo/scripts/ram-boot-uboot.sh" "$b/"
cp "$repo/android/device/solaborate/hello/permissions/default-permissions-hello2goodbye-gapps.xml" \
   "$A/frameworks/native/data/etc/android.hardware.location.xml" "$b/files/"
cp "$repo/LICENSE" "$repo/NOTICE" "$b/licenses/"
# FFmpeg is built outside AOSP (android/build-android.sh): name its source as the port pins it
ffpy=$W/android-firefly-rk3288/device/firefly/rk3288/media/build-ffmpeg.py
ffrev=$(sed -n "s/^REVISION = '\([0-9a-f]*\)'.*/\1/p" "$ffpy")
ffurl=$(sed -n "s/^URL = '\([^']*\)'.*/\1/p" "$ffpy")
[ -n "$ffrev" ] && [ -n "$ffurl" ] || { echo "no FFmpeg revision in $ffpy" >&2; exit 1; }
curl -fsSL -o "$b/licenses/rockchip-rkbin-LICENSE" \
    "https://raw.githubusercontent.com/rockchip-linux/rkbin/$rkbin_commit/LICENSE"
cat > "$b/SOURCES.txt" <<TXT
hello2goodbye $version, built $(date -u +%F) from:
  hello2goodbye   $(git -C "$repo" rev-parse HEAD)  https://github.com/papadopouloskyriakos/hello2goodbye
  Firefly port    $(git -C "$W/android-firefly-rk3288" rev-parse HEAD)  https://github.com/hehuang139/android-firefly-rk3288
  AOSP            android-17.0.0_r1 with the Firefly port's pinned manifest (manifests/aosp-pinned.xml)
  Linux           6.18.60 + patches (kernel/build-test-kernel.sh); source: $name-kernel-source.tar.xz
  U-Boot          v2024.01 + patches (bootloader/build-ram-uboot.sh); source: $name-u-boot-source.tar.xz
  FFmpeg          $ffrev  $ffurl
                  + the Firefly port's media/patches/0001-android-ueventd-v4l2-request.patch (LGPL-2.1)
  Rockchip DDR init and USB loader: rkbin $rkbin_commit (licences/rockchip-rkbin-LICENSE)
Build fingerprint: $(unzip -p "$signed" SYSTEM/build.prop | sed -n 's/^ro.system.build.fingerprint=//p')
TXT
chmod +x "$b"/*.sh "$b"/*.py
(cd "$b" && find . -type f ! -name SHA256SUMS | sort | xargs sha256sum > SHA256SUMS)
(cd "$rel" && tar -cf "$name.tar" "$name" && sha256sum "$name.tar" > "$name.tar.sha256")

stage "source archives for the GPL parts"
# the patched trees the binaries were built from (both U-Boot builds use the same tree, with
# different configurations: bootloader/build-ram-uboot.sh)
tar -C "$kout/work" -cJf "$rel/$name-kernel-source.tar.xz" --exclude=.git --exclude=__pycache__ linux-6.18.60
tar -C "$ubs/work" -cJf "$rel/$name-u-boot-source.tar.xz" --exclude=.git --exclude=__pycache__ u-boot
cmp -s <(cd "$ubs/work/u-boot" && find . -path ./.git -prune -o -name __pycache__ -prune -o -type f -print0 | sort -z | xargs -0 sha256sum) \
       <(cd "$ubr/work/u-boot" && find . -path ./.git -prune -o -name __pycache__ -prune -o -type f -print0 | sort -z | xargs -0 sha256sum) ||
    { echo "the two U-Boot builds used different source trees: publish both" >&2; exit 1; }
ls -l "$rel"/$name*
stage "done"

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

# The keys directory is mounted writable, at /release-keys: when the signing tool puts the OTA
# certificate into the images, AOSP's zip helper briefly changes that file's mode and time stamp
# (and restores them), and it names the certificate in otacerts.zip by its path, which must not
# carry the build machine's user or folders.
in_builder() {
    docker run --rm --init --user "$(id -u):$(id -g)" --env HOME="$W/.home" \
        --volume /etc/passwd:/etc/passwd:ro --volume /etc/group:/etc/group:ro \
        --volume "$W:$W" --volume "$keys:/release-keys" --workdir "$A" "$image" bash -c '
        set -eo pipefail
        export PATH='"$W"'/tools/mesa-native/install/bin:$PATH GOMAXPROCS='"$jobs"'
        export GOMEMLIMIT=18GiB SOONG_GOMEMLIMIT=24GiB SOONG_GOGC=50 SOONG_NINJA=ninja
        export BUILD_USERNAME=builder BUILD_HOSTNAME=builder HELLO_RELEASE=true
        source build/envsetup.sh >/dev/null
        # java for the signing tools (the build itself sets up the same JDK on its own)
        export PATH=$PATH:'"$A"'/prebuilts/jdk/jdk21/linux-x86/bin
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
tf, hostkeys = sys.argv[1:]
keys = '/release-keys'  # where in_builder mounts them
z = zipfile.ZipFile(tf)
# -d maps AOSP's test keys (testkey, devkey, platform, shared, media, networkstack, sdk_sandbox)
args = ['-d', keys]
test = 'build/make/target/product/security/'
default = {'testkey', 'devkey', 'platform', 'shared', 'media', 'networkstack', 'sdk_sandbox'}
certs = set()
for line in z.read('META/apkcerts.txt').decode().splitlines():
    m = re.search(r'certificate="([^"]*)"', line)
    if not m or m.group(1) in ('PRESIGNED', ''):
        continue
    certs.add(re.sub(r'\.x509\.pem$', '', m.group(1)))
for c in sorted(certs):
    n = c[len(test):] if c.startswith(test) else None
    if n in default:
        continue
    if n and os.path.exists(os.path.join(hostkeys, n + '.pk8')):
        dest = os.path.join(keys, n)
    else:
        # A key kept in the AOSP source for one module (or a test app): public, so it is replaced
        # by the release key, as AOSP's signing guide does for the module APKs
        dest = os.path.join(keys, 'releasekey')
    args += ['-k', c + '=' + dest]
for line in z.read('META/apexkeys.txt').decode().splitlines():
    f = dict(re.findall(r'(\w+)="([^"]*)"', line))
    if not f or f.get('private_key') == 'PRESIGNED':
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
# the signing tool copies apkcerts.txt and apexkeys.txt unchanged: check the files themselves
rm -rf "$rel/work/check"; mkdir -p "$rel/work/check"
cp "$here/check-signatures.py" "$rel/work/"
in_builder "export PATH=out/host/linux-x86/bin:\$PATH;
    python3 $rel/work/check-signatures.py $signed /release-keys $rel/work/check"
rm -rf "$rel/work/check"
python3 - "$signed" <<'PY'
import io, sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
names = zipfile.ZipFile(io.BytesIO(z.read('SYSTEM/etc/security/otacerts.zip'))).namelist()
sys.exit(0 if names == ['release-keys/releasekey.x509.pem'] else 'otacerts.zip holds %s' % names)
PY

stage "bundle $name"
b=$rel/$name
rm -rf "$b"; mkdir -p "$b/images" "$b/boot" "$b/bootloader" "$b/files" "$b/licenses"
(cd "$rel/work" && rm -rf img && mkdir img && cd img && unzip -q ../img.zip)
for p in system system_ext product vendor; do
    i=$rel/work/img/$p.img
    if [ "$(head -c 4 "$i" | od -An -tx1 | tr -d ' ')" = 3aff26ed ]; then
        in_builder "out/host/linux-x86/bin/simg2img $i $i.raw" && mv "$i.raw" "$i"
    fi
    # nothing from the build machine's home folder (zip entry names drop the leading /)
    ! grep -qaF -e "${HOME#/}/" "$i" || { echo "$p.img contains the path ${HOME#/}/" >&2; exit 1; }
    xz -T0 -6 -c "$i" > "$b/images/$p.img.xz"
done
# The signing tool rewrites the build tags in the ramdisk's build.prop. Its boot.img leaves out the
# device nodes (AOSP passes META/ramdisk_node_list only to init_boot images), so make the ramdisk
# as the build's Makefile does, from the signed files, and check it against the build's.
rm -rf "$rel/work/rd"; mkdir -p "$rel/work/rd"
(cd "$rel/work/rd" && unzip -q "$signed" 'BOOT/RAMDISK/*' META/boot_filesystem_config.txt)
in_builder "out/host/linux-x86/bin/mkbootfs -n system/core/rootdir/ramdisk_node_list \
    -f $rel/work/rd/META/boot_filesystem_config.txt $rel/work/rd/BOOT/RAMDISK | gzip -9n \
    > $b/images/ramdisk.img"
python3 "$here/compare-ramdisk.py" "$P/ramdisk.img" "$b/images/ramdisk.img" system/etc/ramdisk/build.prop
grep -qx 'ro.bootimage.build.tags=release-keys' "$rel/work/rd/BOOT/RAMDISK/system/etc/ramdisk/build.prop" ||
    { echo "the ramdisk's build.prop is not tagged release-keys" >&2; exit 1; }
rm -rf "$rel/work/rd"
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
# owner root in the archives, not the build machine's user
own=(--owner=0 --group=0 --numeric-owner)
(cd "$rel" && tar "${own[@]}" -cf "$name.tar" "$name" && sha256sum "$name.tar" > "$name.tar.sha256")

stage "source archives for the GPL parts"
# the patched trees the binaries were built from (both U-Boot builds use the same tree, with
# different configurations: bootloader/build-ram-uboot.sh)
tar "${own[@]}" -C "$kout/work" -cJf "$rel/$name-kernel-source.tar.xz" --exclude=.git --exclude=__pycache__ linux-6.18.60
tar "${own[@]}" -C "$ubs/work" -cJf "$rel/$name-u-boot-source.tar.xz" --exclude=.git --exclude=__pycache__ u-boot
cmp -s <(cd "$ubs/work/u-boot" && find . -path ./.git -prune -o -name __pycache__ -prune -o -type f -print0 | sort -z | xargs -0 sha256sum) \
       <(cd "$ubr/work/u-boot" && find . -path ./.git -prune -o -name __pycache__ -prune -o -type f -print0 | sort -z | xargs -0 sha256sum) ||
    { echo "the two U-Boot builds used different source trees: publish both" >&2; exit 1; }
for a in "$rel/$name.tar" "$rel/$name-kernel-source.tar.xz" "$rel/$name-u-boot-source.tar.xz"; do
    [ -z "$(tar -tvf "$a" | awk '$2 != "0/0"' | head -1)" ] || { echo "$a: files not owned by 0/0" >&2; exit 1; }
done
ls -l "$rel"/$name*
stage "done"

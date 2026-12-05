#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
#
# Build Android 17 for the Solaborate HELLO. Unattended and restartable: each finished stage leaves
# a marker in the work directory and is skipped on the next run.
#
# Layout under WORK (default ~/hello-build), as the Firefly-RK3288 port expects it:
#   WORK/aosp                     AOSP 17 tree, synced with the port's pinned manifest
#   WORK/android-firefly-rk3288   the port (https://github.com/hehuang139/android-firefly-rk3288)
#
# Needs: docker (the port's builder image is built on first use), about 64 GB of RAM or plenty of
# swap, and 400 GB of disk. Run kernel/build-test-kernel.sh --android first; this script copies
# its zImage and rk3288-hello.dtb into the product. Run android/extract-files.sh for the Wi-Fi
# firmware (optional; Wi-Fi stays off without it).
#
# Usage: build-android.sh [jobs]   (default 12, right for 32 GB of RAM: the Java steps take about
#                                  2 GB each, and more jobs than memory allows makes it swap)
set -euo pipefail

here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
repo=$(cd -- "$here/.." && pwd)
W=${WORK:-$HOME/hello-build}
A=$W/aosp
P=$W/android-firefly-rk3288
jobs=${1:-12}
image=firefly-android17-builder:20261104
aospext_commit=8c3075ffb6005b1c317e69d4da4071dc2403e0f9
export PORT_ROOT=$P FIREFLY_WORK_ROOT=$W FIREFLY_ANDROID_BUILDER_IMAGE=$image
export FIREFLY_ANDROID_JOBS=$jobs MESA_NATIVE_JOBS=$jobs

stage() { echo "=== $(date -u +%FT%TZ) $*"; }
done_() { touch "$W/.hello-stage-$1"; }
has() { [ -f "$W/.hello-stage-$1" ]; }

# run a command in the builder container with the AOSP environment for a product
in_builder() {
    local product=$1; shift
    # the host's account files let tools inside resolve this user's home directory
    docker run --rm --init --user "$(id -u):$(id -g)" --env HOME="$W/.home" \
        --volume /etc/passwd:/etc/passwd:ro --volume /etc/group:/etc/group:ro \
        --volume "$W:$W" --workdir "$A" "$image" bash -c '
        set -eo pipefail
        export PATH='"$W"'/tools/mesa-native/install/bin:$PATH GOMAXPROCS='"$jobs"'
        export GOMEMLIMIT=18GiB SOONG_GOMEMLIMIT=24GiB SOONG_GOGC=50 SOONG_NINJA=ninja
        export BUILD_USERNAME=builder BUILD_HOSTNAME=builder
        source build/envsetup.sh >/dev/null
        export TARGET_PRODUCT='"$product"' TARGET_RELEASE=aosp_current
        export TARGET_BUILD_VARIANT=userdebug TARGET_BUILD_TYPE=release TARGET_BUILD_APPS=
        build/soong/soong_ui.bash --make-mode -j'"$jobs"' -k10 '"$*"
}

mkdir -p "$W/.home"
[ -d "$A/build" ] || { echo "No AOSP tree at $A"; exit 1; }
[ -d "$P/.git" ] || { echo "No Firefly port checkout at $P"; exit 1; }
# the port commit this project is built and tested with (as in kernel/build-test-kernel.sh)
firefly_commit=6c334b856efd4d76a4ae0588974f6e6225a3216e
[ "$(git -C "$P" rev-parse HEAD)" = "$firefly_commit" ] ||
    { echo "The Firefly port at $P is not at $firefly_commit: git -C $P checkout $firefly_commit"; exit 1; }

if ! has fixes; then
    stage "fixes to the Firefly port"
    # FFmpeg: accept the platform build of the C runtime start files
    git -C "$P" apply --check "$here/port-fixes/0001-build-ffmpeg-use-platform-crt-objects.patch" 2>/dev/null &&
        git -C "$P" apply "$here/port-fixes/0001-build-ffmpeg-use-platform-crt-objects.patch"
    # Codec2 service: the extended seccomp policy the port's Android.bp names but does not ship
    cp "$here/port-fixes/android.hardware.media.c2-firefly-extended-seccomp_policy" \
        "$P/device/firefly/rk3288/media/codec2/"
    # Mesa build glue: GloDroid aospext's cross file, missing from the port
    curl -fsSL -o "$P/graphics/aospext/tools/meson_aosp_cross.cfg" \
        "https://raw.githubusercontent.com/GloDroid/aospext/$aospext_commit/tools/meson_aosp_cross.cfg"
    done_ fixes
fi

if ! has mesa; then
    stage "native Mesa tools"
    bash "$P/graphics/host-tools/build.sh" "$A" "$W/tools/mesa-native"
    done_ mesa
fi

if ! has install; then
    stage "install the port into the AOSP tree"
    bash "$P/build.sh" install
    done_ install
fi

media=$A/device/firefly/rk3288/media
if ! has ndk; then
    stage "NDK sysroot and C runtime objects (needed by FFmpeg)"
    # the build graph names the FFmpeg libraries before they exist: use empty stand-ins
    mkdir -p "$media/prebuilts/arm"
    for l in libavcodec libavutil libswscale; do
        [ -e "$media/prebuilts/arm/$l.so" ] || : > "$media/prebuilts/arm/$l.so"
    done
    in_builder aosp_firefly_rk3288 ndk_sysroot crtbegin_so crtbegin_dynamic crtend_so crtend_android
    done_ ndk
fi

if ! has ffmpeg; then
    stage "FFmpeg with V4L2 request support"
    # FFmpeg keeps its configure line and some source paths in the libraries: build under a fixed
    # name (/hello-build) so that the images do not carry this machine's paths and user name
    rm -rf "$W/ffmpeg-release/build" "$W/ffmpeg-release/install" "$W/ffmpeg-release/crt"
    docker run --rm --init --user "$(id -u):$(id -g)" --env HOME=/hello-build/.home \
        --volume "$W:/hello-build" --workdir /hello-build/android-firefly-rk3288 "$image" \
        python3 /hello-build/android-firefly-rk3288/device/firefly/rk3288/media/build-ffmpeg.py \
        --aosp /hello-build/aosp --work /hello-build/ffmpeg-release
    # into the AOSP tree as the port's install step copies it (changed files get a new time stamp,
    # so the build sees them); not the install step itself, which refuses to run again once
    # aosp-patches/ has changed a file the port also patches (packages/modules/Connectivity)
    rsync -r --checksum "$P/device/firefly/rk3288/media/" "$media/"
    for l in libavcodec libavutil libswscale; do
        [ -s "$media/prebuilts/arm/$l.so" ] || { echo "FFmpeg did not produce $l.so"; exit 1; }
    done
    done_ ffmpeg
fi

# Our patches to AOSP (aosp-patches/<project>-NNNN-*.patch), in name order. They go on top of the
# port's own patches (connectivity-0001 needs the port's ARM32 BPF patch), so after its last install.
aosp_project() {
    case $1 in
    connectivity-*) echo packages/modules/Connectivity ;;
    drm_hwcomposer-*) echo external/drm_hwcomposer ;;
    frameworks-base-*) echo frameworks/base ;;
    hardware-interfaces-*) echo hardware/interfaces ;;
    wpa_supplicant-*) echo external/wpa_supplicant_8 ;;
    *) return 1 ;;
    esac
}
if ! has aosp-patches; then
    stage "HELLO patches to AOSP"
    projects=$(for p in "$here"/aosp-patches/*.patch; do
        aosp_project "$(basename "$p")" || { echo "No AOSP project known for $(basename "$p")" >&2; exit 1; }
    done | sort -u) || exit 1
    for d in $projects; do
        series=()
        for p in "$here"/aosp-patches/*.patch; do
            [ "$(aosp_project "$(basename "$p")")" = "$d" ] && series+=("$p")
        done
        # A project's patches are one series, applied in order. A later patch may change lines of an
        # earlier one, so the series counts as applied when its last patch can be reversed.
        if git -C "$A/$d" apply --check "${series[0]}" 2>/dev/null; then
            for p in "${series[@]}"; do
                git -C "$A/$d" apply "$p"
                echo "applied $(basename "$p") to $d"
            done
        elif git -C "$A/$d" apply --reverse --check "${series[-1]}" 2>/dev/null; then
            echo "already in $d: ${#series[@]} patch(es)"
        else
            echo "The patches for $d do not apply"; exit 1
        fi
    done
    done_ aosp-patches
fi

stage "HELLO device configuration"
mkdir -p "$A/device/solaborate"
rsync -a --delete --exclude prebuilts "$here/device/solaborate/hello/" "$A/device/solaborate/hello/"
mkdir -p "$A/device/solaborate/hello/prebuilts"
for f in zImage rk3288-hello.dtb; do
    cp "$repo/kernel/out-android/$f" "$A/device/solaborate/hello/prebuilts/" ||
        { echo "Build the kernel first: kernel/build-test-kernel.sh --android"; exit 1; }
done

stage "Android build (aosp_hello)"
in_builder aosp_hello droid
stage "done: $A/out/target/product/hello"

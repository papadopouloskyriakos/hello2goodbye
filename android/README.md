# HELLO Android 17 product

Device configuration for building Android 17 (AOSP) for the Solaborate HELLO on a mainline Linux
kernel. It reuses the graphics, media and audio parts of the
[Firefly-RK3288 Android port](https://github.com/hehuang139/android-firefly-rk3288), which must be
installed into the same AOSP tree; see [../docs/android-port.md](../docs/android-port.md).

Besides our own patches (`aosp-patches/`, named after the AOSP project they change and applied by
`build-android.sh` after the port's own), the Firefly port's install step changes four AOSP
projects (its `patches/` directory). Checked 2026-12-03: every source change in the author's AOSP
tree is one of these or one of ours.

- `system/core`: **an ad-blocking hosts file.** `/system/etc/hosts` sends 32 ad and tracking
  domains to 0.0.0.0 for every app (Google's ad servers under `doubleclick.net`,
  `googlesyndication.com` and `adservice.google.com`, and MoPub, InMobi, PubMatic, AdColony and
  Xiaomi's ad API), selected by the port from AdAway's list (CC BY 3.0). No failure on the HELLO
  has been traced to it so far (Google sign-in and the four meeting apps start). If an app or link misbehaves, this is
  a place to look; to drop it, leave the port's `0003-rootdir-adblock-hosts.patch` unapplied.
- `packages/modules/adb`: adbd no longer falls back to listening on the network when USB fails.
- `external/minigbm`: the graphics allocator gives up DRM master after opening the display, so
  the compositor can take it, and allows NV12 textures.
- `build/soong`: `SOONG_GOMEMLIMIT` and `SOONG_GOGC` limit the build's memory.

Status 2026-12-03: runs on the HELLO, installed on its eMMC; see
[../docs/verification.md](../docs/verification.md). The images on the HELLO come from this
configuration, built step by step in the author's AOSP tree (the first full build ran on
2026-12-02 with an earlier form of `build-android.sh`).

Verified 2026-12-05: a build from scratch on an empty disk, from public sources and these
scripts only, gives the installed system's files, apart from build dates and the build directory
inside FFmpeg and in build IDs ([../docs/logs/2026-12-05-clean-rebuild.md](../docs/logs/2026-12-05-clean-rebuild.md);
the download steps are in [../docs/flashing.md](../docs/flashing.md)). A downloadable, signed
release without any third-party files is made with `release/` (see
[release/README.md](release/README.md)).

Correction (2026-12-04): until this date `build-android.sh` did not apply `aosp-patches/`; the
author had applied them by hand. A build with the script alone would have lacked the camera
changes, the Wi-Fi change for the stock firmware and the ARM32 BPF change (without which Android
stops at boot). The script applies them now; on fresh copies of the five AOSP projects the result
is byte for byte the source the installed images were built from (checked 2026-12-04).

- `device/solaborate/hello/`: copy to `device/solaborate/hello` in the AOSP tree. Product
  `aosp_hello`: large-screen (tablet) profile, landscape, 240 dpi, no telephony.
- `build-android.sh`: the whole build, unattended and restartable, inside the Firefly port's
  builder container: fixes to the port, Mesa host tools, the port's install step, FFmpeg, then
  the `aosp_hello` product. `port-fixes/` holds the fixes it applies to the port.
- `extract-files.sh`: copies the Wi-Fi and Bluetooth firmware and the camera calibration from
  your own stock backup into `vendor/solaborate/hello`. These files are not distributed here.
- `write-sd-card.sh`: writes the built image to a microSD card, to boot it with the RAM
  bootloader (`bootloader/build-ram-uboot.sh --sd-boot`) without touching the eMMC.
- `write-emmc.sh`: installs the build and our U-Boot on the HELLO's eMMC (erases the stock
  system); `update-emmc-partitions.sh` updates single partitions of an installed system. Both
  need the eMMC exported by `bootloader/build-ram-uboot.sh --emmc-reader`; see
  [../docs/flashing.md](../docs/flashing.md).
- `move-emmc-boundary.sh`: moves the boundary between the system and product partitions of an
  installed system without touching the user data, e.g. from the first layout (system 1536 MiB,
  product 384 MiB) to the current one (system 1024 MiB, product 896 MiB), and back.

Google apps (optional, not distributed here): the build contains no Google Play services, and
some apps (Google Meet among them) do not start without them. To add them, put
[MindTheGapps](https://github.com/MindTheGapps/vendor_gapps)' build tree, branch `cinnamonbun`
(Android 17), at `vendor/gapps` in the AOSP tree; `device/solaborate/hello/gapps.mk` then takes
Google Play services, the Play Store and the calendar and contacts sync into the product
partition (`HELLO_GAPPS=false` builds without them). Google licenses these apps only to makers
of certified devices; whether a Google account can sign in on a HELLO is tested in
[../docs/logs/2026-12-03-google-apps.md](../docs/logs/2026-12-03-google-apps.md).

WebView: the image has AOSP's WebView, which never gets updates. With the Play Store, install
"Android System WebView" (`com.google.android.webview`) from it and choose it once in Developer
options > WebView implementation (or
`adb shell cmd webviewupdate set-webview-implementation com.google.android.webview`). The Play
Store keeps it up to date from then on; the built-in WebView stays the fallback
([../docs/logs/2026-12-03-webview.md](../docs/logs/2026-12-03-webview.md)).

The kernel and device tree for `device/solaborate/hello/prebuilts/` come from
`kernel/build-test-kernel.sh --android`.

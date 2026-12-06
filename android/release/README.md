# Making a release

A release is what a HELLO owner downloads: images that contain nothing that may not be
redistributed, and an installer that adds the rest from the owner's own unit. What the owner
reads is `bundle/README.md` (it goes into the release as its README).

## What differs from a build for your own unit

| | Own build (`android/build-android.sh`) | Release (`build-release.sh`) |
|---|---|---|
| Wi-Fi/BT firmware, Wi-Fi and camera calibration | from your stock backup (`extract-files.sh`) | added by `install.sh` from the unit it installs on |
| Google apps | built in when MindTheGapps is in `vendor/gapps` | optional: `install.sh --gapps <MindTheGapps zip>` |
| adb | on, with your PC's key, also over the network | off; `install.sh --adb-key <key>` switches it on for one PC |
| `ro.debuggable` | 1 (root adb, flight recorder, network adb at boot) | 0 (`PRODUCT_NOT_DEBUGGABLE_IN_USERDEBUG`); `su` is in the image, but refused over adb (seen 2026-12-06) |
| Signing | AOSP test keys | your release keys |

The switch is `HELLO_RELEASE=true` in the build environment (see
`device/solaborate/hello/aosp_hello.mk` and `device.mk`).

## Steps

1. Build everything once as described in `android/README.md` (kernel, both bootloaders,
   `build-android.sh`); the release build reuses that tree.
2. Once, ever: `make-release-keys.sh <keys dir> <aosp tree>`. Keep the directory private and
   backed up. A later release signed with other keys cannot update an installation's apps
   in place (not relevant while every install starts from an empty `/data`).
3. `WORK=<work tree> HELLO_UBOOT_STORAGE=<dir> HELLO_UBOOT_READER=<dir> HELLO_KERNEL_OUT=<dir>
   build-release.sh <keys dir> <version> [jobs]` (jobs: default 12; use 6 with 24 GiB of RAM,
   where twelve parallel R8 steps swapped for most of the time). It builds the release target
   files and signs them: AOSP's test keys and the keys AOSP keeps in its source for single
   modules (public, so not fit for a release) are all replaced by your keys, every APEX module
   gets your payload key. `check-signatures.py` then runs `apksigner` on every APK and APEX
   module in the images and fails unless all are signed with your keys; only what the build marks
   PRESIGNED keeps its signature (in this product: AOSP's CTS shim APEX). Signing changes the
   build tags in the ramdisk, so the ramdisk is made again from the signed files and
   `compare-ramdisk.py` checks it against the build's. The script then writes
   `<work tree>/release/hello2goodbye-<version>.tar` with its checksum, and the kernel and U-Boot
   source archives (owner 0/0; the script also checks that no path from the build machine's home
   folder is in the images).
4. Test the release on a unit with `install.sh --adb-key ...`, then put the unit back with
   `restore.sh`.
5. Publish the three files as a GitHub release, with `SOURCES.txt` in the release notes.

## How install.sh works

`bundle/hello-release-tool.py` does the image work on the installing PC:

- `layout` tells the stock system (Rockchip parameter table at sector 8192) from hello2goodbye
  (GPT with our partition names);
- `stock-files` cuts the stock `system` partition out of the eMMC copy and takes the four files
  from it, as `extract-files.sh` does;
- `installed-files` takes them from an installed hello2goodbye's `vendor` partition (for updates);
- `prepare` writes them into `vendor.img` and the boot ramdisk, and the optional Google apps
  into `product.img` and `system_ext.img`, with the owner, mode and SELinux label a full build
  gives them (`debugfs`; Android's images share blocks between files, so `e2fsck -E
  unshare_blocks` runs first and `e2fsck -fn` after). No verified boot here, so changed images
  need no new signature.

Checked on the build host (2026-12-05): with the files removed from copies of a full build's
images and added back by `prepare`, the file lists (path, type, mode, owner, SELinux label,
capabilities, size, SHA-256) of `vendor`, `product`, `system_ext` and the ramdisk equal the full
build's, except the three Google overlay packages: the build compiles them, the zip carries
prebuilt ones with the same resources and other version numbers. `stock-files` on the author's
stock backup gave byte-identical files to `extract-files.sh`.

Checked on the author's HELLO (2026-12-06): release 1.0 installed with `--gapps` and `--adb-key`,
checked, and the unit put back with `restore.sh` (read back identical, state unchanged):
[../../docs/logs/2026-12-06-release-1.0.md](../../docs/logs/2026-12-06-release-1.0.md). A test
run can add `HELLO_EXTRA_ARGS=androidboot.hello.trial=1` to `install.sh`'s environment: an
unconfirmed start then returns to mask ROM after 7 minutes. It cannot be confirmed over adb on a
release (no root there), so take the flag out of `extlinux.conf` through the eMMC reader
afterwards, as that test did.

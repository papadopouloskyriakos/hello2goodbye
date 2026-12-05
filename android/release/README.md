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
| `ro.debuggable` | 1 (root adb, flight recorder, network adb at boot) | 0 (`PRODUCT_NOT_DEBUGGABLE_IN_USERDEBUG`); `su` remains |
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
   build-release.sh <keys dir> <version>`. It builds the release target files, signs them,
   checks that nothing is left signed with a test key, and writes
   `<work tree>/release/hello2goodbye-<version>.tar` with its checksum, and the kernel and U-Boot
   source archives.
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

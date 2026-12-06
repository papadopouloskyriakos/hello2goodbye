# 2026-12-05: a clean build from the public sources, compared with the HELLO's system

Until today every image on the author's HELLO came from one long-lived build tree, changed step by
step over four days. Nothing showed that this repository alone gives the same system. This log
covers a build from scratch on an empty disk, using only public sources and the documented
scripts, and a file-by-file comparison with what is installed on the HELLO.

Evidence level: build and file comparison. The images of this build were not installed; the
release made from the same tree afterwards was ([2026-12-06-release-1.0.md](2026-12-06-release-1.0.md)).

## What was built, and how

On a new, empty 400 GB disk on the same build machine (32 cores, 32 GiB RAM at the start, see
below), as one unattended script:

1. `git clone` of this repository (commit 053e514) and of the
   [Firefly port](https://github.com/hehuang139/android-firefly-rk3288), checked out at 6c334b8.
2. AOSP as the port's `BUILD.md` describes it: `repo init` for `android-17.0.0_r1`, then the
   port's pinned manifest (`manifests/aosp-pinned.xml`), `repo sync -c --no-tags`; here with
   `--depth=1` and without `--reference`, so every pinned commit came from the public servers.
   24 minutes, 141 GB on disk (34 GB of it under `.repo`).
3. `kernel/build-test-kernel.sh --android`; `bootloader/build-ram-uboot.sh --storage` and
   `--emmc-reader`.
4. MindTheGapps (`vendor_gapps`, branch `cinnamonbun`) at `vendor/gapps`.
5. `android/extract-files.sh` with the author's stock system image and the author's adb key.
6. `android/build-android.sh` as it is in the repository (12 parallel jobs).

Nothing in the clone was changed.

The machine is a virtual machine. About 45 minutes into the Android build its host ran out of
memory and stopped it. It was restarted with 24 GiB of RAM (plus 32 GiB of swap). Files the build
had written in the seconds before the stop were empty on disk, and the resumed build failed on
them, so the Android build's output directory was deleted and that step ran again from the
start: 2 hours 39 minutes with 12 jobs, without a failure. At the times it was checked it used
up to 8 GB of swap.

## Android: the same files, apart from build dates and the build directory

The four partitions were compared file by file (path, type, mode, owner, SELinux label,
capabilities, size, SHA-256), the boot ramdisk entry by entry.

- Same file lists: system 2643 entries, system_ext 93, product 382, vendor 499; none only on one
  side.
- Every `build.prop`: only the build date lines differ.
- `system/etc/apexd/empty_erofs.img` (an empty 4 KB file system image): 6 bytes, its checksum
  and, from their position, a time stamp.
- `vendor/bin/hello-audio-route` and `vendor/lib/libgallium_dri.so` (Mesa): only the GNU build
  ID (16 and 20 bytes). The build ID is computed over the debug information, which contains the
  build directory; the code is identical.
- `vendor/lib/libavcodec.so`, `libavutil.so`, `libswscale.so` (FFmpeg): they contain FFmpeg's
  configure line and some source file paths, both with the build directory. The new directory's
  name is longer, so everything after these strings moved and the files are 80 to 128 bytes
  larger.
- `vendor/etc/audio_effects_config.xml`: a comment (the installed one carries an older wording).
- Ramdisk: same 31 entries; only the build date lines of its `build.prop` differ.

## Kernel and bootloaders: the same, apart from build dates

- Kernel: `.config` identical. The uncompressed kernel differs in 57 bytes: the version banner
  (build number and date, twice), the GNU build ID that is computed over it, and the time stamps
  of the kernel's small built-in file list (`/dev`, `/root`). The device tree is byte for byte
  the installed one.
- U-Boot (eMMC build): `.config` identical; `u-boot-dtb.img` differs only in its build date and
  the image header's time and checksum, the SPL only in its build date.
- U-Boot eMMC reader (RAM build): its payload differs only in the two build dates and the image
  header. (The loader file itself is scrambled by Rockchip's packing tool, so its differences are
  spread out.)
- The files `extract-files.sh` takes from the stock system (Wi-Fi and Bluetooth firmware, Wi-Fi
  calibration, camera calibration): identical.

The installed SPL (the first bootloader stage) is an older build of the same source with the
development network console configured, which the SPL does not use; it was compared with the
plain build of this recipe instead.

## Gaps found in the recipe, and what changed

- `build-android.sh` did not check out the Firefly port's commit; `kernel/build-test-kernel.sh`
  does (6c334b8). A clone of the port's newer state would have built something else. The script
  now stops when the port is at another commit.
- The kernel's version line (`uname -v`, `/proc/version`) named the user and host of the build
  machine, and the FFmpeg libraries contained the build directory, with the user's name in it.
  Found by searching all images for the build user's name; nothing else contained it (the only
  other hit was the author's own adb key, which a build for your own unit carries on purpose).
  The kernel is now built as `builder@builder` (as the Android build already was), and FFmpeg in
  a container where the work tree is `/hello-build`.
- Running the FFmpeg stage again (for the change above) would have failed: it ran the port's
  whole install step, which refuses to run once `aosp-patches/` has changed a file the port
  also patches (`packages/modules/Connectivity`). The stage now copies the port's media
  directory into the AOSP tree itself, as the install step does.
- The release build (`android/release/build-release.sh`) runs the Java optimiser (R8) again for
  many apps. With 12 jobs and 24 GiB of RAM, ten of them ran at once at up to 3.3 GB each and
  the machine spent most of its time swapping; with 6 jobs it did not.
- The AOSP download was documented only in the port's `BUILD.md`, and `docs/flashing.md` still
  told readers to apply `android/aosp-patches/` by hand, which `build-android.sh` has done since
  2026-12-04. Both now describe the steps above.
- The Mesa stage of `build-android.sh` rebuilds the port's builder image from its `Dockerfile`,
  which takes the Ubuntu packages from a mirror in China. It worked on 2026-12-05.

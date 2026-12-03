# HELLO Android 17 product

Device configuration for building Android 17 (AOSP) for the Solaborate HELLO on a mainline Linux
kernel. It reuses the graphics, media and audio parts of the
[Firefly-RK3288 Android port](https://github.com/hehuang139/android-firefly-rk3288), which must be
installed into the same AOSP tree; see [../docs/android-port.md](../docs/android-port.md).

Status 2026-12-03: runs on the HELLO, installed on its eMMC; see
[../docs/verification.md](../docs/verification.md).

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

The kernel and device tree for `device/solaborate/hello/prebuilts/` come from
`kernel/build-test-kernel.sh --android`.

# HELLO Android 17 product

Device configuration for building Android 17 (AOSP) for the Solaborate HELLO on a mainline Linux
kernel. It reuses the graphics, media and audio parts of the
[Firefly-RK3288 Android port](https://github.com/hehuang139/android-firefly-rk3288), which must be
installed into the same AOSP tree; see [../docs/android-port.md](../docs/android-port.md).

Status 2026-12-02: building. Not tested on the device.

- `device/solaborate/hello/`: copy to `device/solaborate/hello` in the AOSP tree. Product
  `aosp_hello`: large-screen (tablet) profile, landscape, 240 dpi, no telephony.
- `extract-files.sh`: copies the Wi-Fi firmware from your own stock backup into
  `vendor/solaborate/hello`. These files are not distributed here.
- `write-sd-card.sh`: writes the built image to a microSD card, to boot it with the RAM
  bootloader (`bootloader/build-ram-uboot.sh --sd-boot`) without touching the eMMC.

The kernel and device tree for `device/solaborate/hello/prebuilts/` come from
`kernel/build-test-kernel.sh --android`.

# The Android 17 port

Goal: turn the HELLO back into a meeting-room video call device with current apps (Google
Meet, Zoom, Microsoft Teams and similar) on its TV.

Status on 2026-12-02: the Android image is building; nothing to flash yet. Done so far:

- A current U-Boot and a mainline Linux 6.18 kernel start on the HELLO from RAM, over USB, with
  nothing written to the device ([ram-boot.md](ram-boot.md)). Working on that kernel: processor,
  memory, eMMC, microSD, Ethernet, HDMI output through the kernel's own display driver
  (1920x1080), temperature sensors, the sound card (codec and HDMI audio devices), Wi-Fi
  (interface up; not yet associated) and the camera (IMX317 streaming through the ISP, with
  automatic exposure and white balance from our own small daemon, `hello-camerad`).
- The board turns out to be a close relative of the Firefly-RK3288 reference design: the same
  ACT8846 and SYR827/SYR828 power chips and the same Ethernet wiring. The device tree
  ([../kernel/dts/rk3288-hello.dts](../kernel/dts/rk3288-hello.dts)) builds on the mainline
  Firefly one and changes what differs; [wiring.md](wiring.md) has the details.
- The Android 17 product for the HELLO ([../android/](../android/)) builds on the reference port
  of the Firefly-RK3288 and has been written to a microSD card; its first boot on the device is
  next. Apps will see the camera through AOSP's external camera service, patched for the ISP
  ([../android/aosp-patches/](../android/aosp-patches/)).

## Why not stay on the stock system

The stock system is Android 5.1.1. Current meeting apps need Android 7 to 9 at least, and the
minimum rises every year.

## Approach

Rockchip never released a recent Android for the RK3288, and the stock 3.10 kernel cannot
carry one. The route is plain AOSP on a mainline Linux kernel, following two community
projects that show it works on this chip:

- [android-firefly-rk3288](https://github.com/hehuang139/android-firefly-rk3288): AOSP
  (Android 17, 32-bit ARM) on a Firefly RK3288 with Linux 6.18, Panfrost graphics, hardware
  H.264 decoding, HDMI video and audio, eMMC boot and U-Boot.
- [rk3288-mainline-media](https://github.com/ohayoyogi/rk3288-mainline-media): patches for
  the same kernel that make the RK3288 camera interface (`rkisp1` over MIPI CSI-2) and the
  hardware H.264 encoder work.

Neither has been tested by this project yet.

## Per-component outlook

| Part | Situation on a mainline kernel | Work |
|---|---|---|
| SoC, eMMC, HDMI, Ethernet, USB | supported | a device tree for the HELLO, written from the stock one |
| GPU | Panfrost | follow the Firefly port |
| Wi-Fi and Bluetooth (AP6356S) | `brcmfmac` works (interface up), `hci_bcm` not tried | firmware and NVRAM from the owner's own stock image ([../android/extract-files.sh](../android/extract-files.sh)) |
| Audio codec (RT3261) | covered by the `rt5640` driver family | routing for the single microphone input, HDMI playback |
| Camera (IMX317) | driver ported ([../kernel/drivers/imx317.c](../kernel/drivers/imx317.c)), streams through `rkisp1`; exposure and white balance by `hello-camerad` | test in Android through the external camera service; colour tuning. Image quality will differ from stock, because the manufacturer's tuning does not carry over |
| H.264 encoding for calls | out-of-tree patches | integrate and expose to Android |
| H.264 decoding | available | as in the Firefly port |
| LED ring, accelerometer, IR remote | drivers exist for the chip families | low priority |
| Bootloader | the stock one cannot start a mainline kernel with its device tree | mainline U-Boot; runs from RAM today, eMMC installation later |

## Build profile

The HELLO always drives a TV, but the meeting apps are phone and tablet apps. The current
releases of Zoom, Teams and Meet were inspected on 2026-12-02 (`scripts/apkui.py`):

- none has an Android TV launcher entry, so an Android TV build would hide them;
- all are resizable and do not restrict screen size, and their main screens are not locked to
  portrait.

So the build is a large-screen (tablet) profile for a TV, not Android TV:

1. Landscape only, no telephony.
2. 1920x1080 at 240 dpi, which apps see as a 1280x720 dp tablet. A higher density would drop
   below the 600 dp tablet threshold and apps would use phone layouts.
3. A simple large-tile launcher usable with arrow keys or a pointer.
4. Pointer input expected: an air-mouse remote or a small keyboard with a touchpad. The
   original IR remote mapped to arrows, OK, Back and Home.
5. The camera reported as a fixed landscape camera.

How the apps actually look at this size on a TV is not tested yet.

## App compatibility on a 32-bit device

The RK3288 is 32-bit only, so an app must still ship 32-bit ARM libraries. Checked 2026-12-02
by inspecting the current release packages (`scripts/apkinfo.py`); nothing was installed.

| App | Version | 32-bit libraries | Minimum Android | Result |
|---|---|---|---|---|
| Zoom Workplace | 7.2.5 | yes | 9 | confirmed, from the vendor's own download |
| Microsoft Teams | 1416/1.0.0.2026202302 | yes | 9 | confirmed, from a third-party mirror |
| Google Meet | 385.0 | yes | 7 | confirmed, from a third-party mirror |
| Cisco Webex | 46.11 | package not obtained; one listing shows 64-bit only | five newest Android versions | at risk |

The real test is installing each app on the device once the new system runs. The fallback for
any app that does not install is its web client.

## Order of work

1. Build host and sources.
2. Serial console on the debug UART.
3. Prove recovery from mask ROM mode before the bootloader on the eMMC is ever touched.
4. Mainline kernel and a HELLO device tree, booted from microSD.
5. Camera, then the encoder, then audio.
6. Android on top, then the test matrix in [verification.md](verification.md).
7. Only then: an installer for the eMMC and a guide in [flashing.md](flashing.md).

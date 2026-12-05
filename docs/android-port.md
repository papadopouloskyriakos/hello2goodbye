# The Android 17 port

Goal: turn the HELLO back into a meeting-room video call device with current apps (Google
Meet, Zoom, Microsoft Teams and similar) on its TV.

Status on 2026-12-03: Android 17 runs on the HELLO from its own eMMC, started by our U-Boot
([flashing.md](flashing.md) for the installation, [verification.md](verification.md) for the
results per component). Working after boot, with no manual steps:

- HDMI video at 1920x1080 (kernel display driver, Mesa Panfrost for the GPU) on a PC monitor; on
  a 4K TV the kernel offers 1080p at most, so the TV scales it up (simulated with a TV's EDID,
  [logs/2026-12-03-hdmi-4k-tv.md](logs/2026-12-03-hdmi-4k-tv.md); HDMI mode registers checked,
  [logs/2026-12-04-hdmi-mode.md](logs/2026-12-04-hdmi-mode.md)); on the owner's 4K TV since
  2026-12-05, with sound ([logs/2026-12-05-first-call-on-a-tv.md](logs/2026-12-05-first-call-on-a-tv.md)).
- Camera: the IMX317 through the RK3288 ISP, presented to apps by AOSP's external camera service
  (patched for the ISP, [../android/aosp-patches/](../android/aosp-patches/)); exposure and white
  balance by our small daemon `hello-camerad`. 640x480, 1280x720 and 1920x1080; the Camera app
  records 720p video with sound at 30 frames per second on the hardware H.264 encoder. Hung upside down, the HELLO turns the picture by 180 degrees
  (accelerometer). The LED ring around the lens pulses while Android starts, lights while an app uses the camera and blinks while a call rings.
- Microphone and HDMI audio through AOSP's default audio HAL, at the same time. Two kernel patches
  were needed for the codec (0005: its clock comes from the I2S bit clock, 0006: no click at the
  start of a recording). Two patches to the HAL itself: AOSP 17 r1's version paced
  itself for the emulator and lost 1 microphone buffer in 8 (0005 reads ALSA directly, as r2
  does), and used the emulator's 85 ms buffers (0004: 20 ms). With a lower microphone gain and no
  automatic noise suppressor, WebRTC's echo canceller removes 56-58 dB of the TV's echo in
  recordings of test speech, 2 dB before ([logs/2026-12-05-echo.md](logs/2026-12-05-echo.md)).
- Ethernet with a fixed MAC address, a serial number (both derived from the SoC's eFuse by
  U-Boot), Wi-Fi and Bluetooth up at boot.
- Google Meet, Microsoft Teams, Zoom and Jitsi Meet install as 32-bit apps and start. Meet needs
  Google Play services, and Meet, Teams and Jitsi Meet came from the Play Store: Google's apps,
  which the owner adds to the build. Webex is 64-bit only.
- A home screen for a meeting room, made for the TV and the remote: the room's clock, a row of
  the installed video call apps with their names; today's meetings from the calendar that have a
  meeting link, each with Join; a field that joins a meeting from a link, a Google Meet code or a
  Zoom meeting ID; a light and a dark skin, on a background that follows the sun where the HELLO
  is (from its time zone). No navigation bar, taskbar or recent apps screen:
  the remote's Home and Back keys navigate
  ([logs/2026-12-03-home-screen.md](logs/2026-12-03-home-screen.md),
  [logs/2026-12-05-home-screen-redesign.md](logs/2026-12-05-home-screen-redesign.md)).
- SELinux enforcing from boot. Android 17's policy expects the kernel to label shared memory
  (`memfd`) itself, which arrived in Linux 6.19; kernel patch 0008 brings that change to 6.18
  ([logs/2026-12-03-selinux.md](logs/2026-12-03-selinux.md)).

Wi-Fi joins WPA2 networks on 2.4 and 5 GHz and Bluetooth pairs
([logs/2026-12-03-wifi.md](logs/2026-12-03-wifi.md),
[logs/2026-12-03-bluetooth-pairing.md](logs/2026-12-03-bluetooth-pairing.md)).

Not done yet: everything that needs a person at the device, listed at the end of the Android 17
results in [verification.md](verification.md#still-needing-a-person-android-17): above all a
call in Zoom, Teams and Jitsi Meet (Google Meet works on a TV), echo with a person talking and
the remote's buttons pressed by hand.

The board turns out to be a close relative of the Firefly-RK3288 reference design: the same
ACT8846 and SYR827/SYR828 power chips and the same Ethernet wiring. The device tree
([../kernel/dts/rk3288-hello.dts](../kernel/dts/rk3288-hello.dts)) builds on the mainline
Firefly one and changes what differs; [wiring.md](wiring.md) has the details.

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

This port builds on both: the Firefly port's kernel patch, device files and Codec2 decoder, and
the camera and H.264 encoder patches of the second (with this project's patches on top).

## Per-component outlook

| Part | Situation on a mainline kernel | Work |
|---|---|---|
| SoC, eMMC, HDMI, Ethernet, USB | supported | a device tree for the HELLO, written from the stock one |
| GPU | Panfrost | follow the Firefly port |
| Wi-Fi and Bluetooth (AP6356S) | `brcmfmac` and `hci_bcm` work: interface and adapter up at boot | firmware, NVRAM and Bluetooth patch file from the owner's own stock image ([../android/extract-files.sh](../android/extract-files.sh)); Wi-Fi joins a WPA2 network on 2.4 GHz, Bluetooth pairs |
| Audio codec (RT3261) | `rt5640` driver with patches 0005 and 0006 | done: microphone route set at boot, HDMI playback, both at once |
| Camera (IMX317) | driver ported ([../kernel/drivers/imx317.c](../kernel/drivers/imx317.c)), streams through `rkisp1`; exposure and white balance by `hello-camerad` | works in Android, with colour correction and lens shading from the module's own calibration ([logs/2026-12-03-camera-colour.md](logs/2026-12-03-camera-colour.md)) and noise reduction and sharpening by sensor gain ([logs/2026-12-03-camera-noise.md](logs/2026-12-03-camera-noise.md)); sharpness on a test target remains |
| H.264 encoding | out-of-tree patches (RFC interface) | done: the hardware encodes 1080p in 19 ms per frame ([logs/2026-12-03-h264-encode.md](logs/2026-12-03-h264-encode.md)); Codec2 encoder `c2.hello.h264.encoder` for apps, reading camera frames in place, passes VTS and the CTS bitrate and quality limits ([logs/2026-12-03-codec2-encoder.md](logs/2026-12-03-codec2-encoder.md)). Used by Chrome for H.264 calls and by video recording; Meet, Zoom and Teams encode with their own software codecs |
| H.264 decoding | works: Codec2 decoder from the Firefly port on the `hantro-vpu` driver | done: 1080p at 44 frames per second ([logs/2026-12-03-video-decode.md](logs/2026-12-03-video-decode.md)); apps decoding to the screen need an SELinux rule for the codec service, added ([logs/2026-12-03-webrtc-loopback.md](logs/2026-12-03-webrtc-loopback.md)) |
| IR remote, case buttons | `gpio-ir-recv` with the stock key table as kernel map `rc-hello` (patch 0007); both case buttons in `gpio-keys` | the power button puts Android in standby (display and HDMI off, system running); pressing the buttons by hand remains |
| Accelerometer (MMA8452) | `mma8452` IIO driver | done for the camera: `hello-camerad` reads it and the camera HAL turns the picture when the HELLO hangs upside down (AOSP patch 0003) |
| LED ring (SN3731, 24 RGB LEDs) | no mainline driver; power on GPIO7_B1 | done: a light HAL (`lights/`) drives it over I2C: camera-in-use light in white, a white pulse while Android starts, and colours and effects for apps through `LightsManager`; the home app blinks it while a call rings |
| Bootloader | the stock one cannot start a mainline kernel with its device tree | done: mainline U-Boot installed on the eMMC |
| SELinux | Android 17 labels shared memory with the `memfd_file` class, a Linux 6.19 feature | done: patch 0008 and the device policy; enforcing from boot |

## Build profile

The HELLO always drives a TV, but the meeting apps are phone and tablet apps. The current
releases of Zoom, Teams and Meet were inspected on 2026-12-02 (`scripts/apkui.py`):

- none has an Android TV launcher entry, so an Android TV build would hide them;
- all are resizable and do not restrict screen size, and their main screens are not locked to
  portrait.

So the build is a large-screen (tablet) profile for a TV, not Android TV:

1. Landscape only, no telephony.
2. 1920x1080 at 240 dpi, which apps see as a 1280x720 dp tablet. A higher density would drop
   below the 600 dp tablet threshold and apps would use phone layouts. The kernel offers HDMI
   modes up to 1080p only (patch 0009), so a 4K TV gets 1920x1080 at 60 Hz too.
3. A simple home screen with large tiles, usable with arrow keys or a pointer.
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
| Cisco Webex | 46.11 | no: the Play Store reports it as not compatible with the HELLO (2026-12-03) | five newest Android versions | not available; web client only |

The real test is installing each app on the device. Done so far (2026-12-03): Zoom 7.2.5,
installed from Zoom's own download, runs as a 32-bit app and opens in its tablet layout; no call
made yet. Google Meet does need Google Play services: without them it closes after a second
(tested 2026-12-03). The build contains no Google apps; with MindTheGapps' build tree added by the
owner (see [../android/README.md](../android/README.md)), Google Play services, the Play Store and
a Google sign-in work on the HELLO, and Meet installs from the Play Store and starts
([logs/2026-12-03-google-apps.md](logs/2026-12-03-google-apps.md)); no call made yet. Teams
installs from the Play Store as a 32-bit app and starts (no call yet). The fallback for any app that does not
work is its web client.

Web pages inside apps (sign-in screens, help pages) use WebView. AOSP's built-in WebView is
frozen at the version in the image; with the Play Store, Google's WebView can be installed and
chosen instead, and then updates like any app (verified 2026-12-03, version 158:
[logs/2026-12-03-webview.md](logs/2026-12-03-webview.md)).

## Decided not to do

Decided with the owner on 2026-12-03:

- **4K.** The hardware encoder stops at 1920x1088, so there is no 4K video. 4K still photos
  would be possible through the sensor's 3840x2160 mode, but have no use in a meeting room.
- **Motion detection.** A feature of the stock app and its cloud.
- **USB audio devices** (speakerphones, headsets). Not wanted; and Android would prefer any USB
  microphone, such as one on an air-mouse dongle, over the room microphone in calls.
- **Single microphones for apps.** The voice DSP can pass one unprocessed microphone
  ([logs/2026-12-03-microphone-dsp.md](logs/2026-12-03-microphone-dsp.md)), but calls want its
  processed output; switching is a root-only diagnostic.
- **A rescue microSD card.** U-Boot would boot a card first, but recovery already works over
  USB from a PC (mask ROM, then the eMMC export), so a card would only add recovery without a PC.
- **A `user` build.** The build stays `userdebug`, like the Firefly port: the update and
  diagnostic steps in these documents use adb with root. adb only accepts the PC whose key is
  built into the image. It listens on USB and on the network (TCP port 5555, set for every
  debuggable build in `bootwatch/hello-bootwatch.rc`), so that PC can also work over Wi-Fi with
  `adb connect <address>:5555` (verified 2026-12-05). Another computer on the network gets
  nothing without the key; if the image has no key built in, Android asks on the screen
  instead, and an unknown computer must never be allowed there.
- **Later Android 17 releases.** The build stays on the release it was made from. Google's
  WebView, the Play Store's apps and Google Play services update themselves where installed.

## Order of work

How the work went, in the order planned at the start:

1. Build host and sources.
2. Serial console on the debug UART: skipped, the case stayed closed. Boot messages came from
   U-Boot's network console during bring-up and from the kernel's crash log (pstore) since.
3. Prove recovery from mask ROM mode before the bootloader on the eMMC is ever touched.
4. Mainline kernel and a HELLO device tree, booted from microSD.
5. Camera, then the encoder, then audio.
6. Android on top, then the test matrix in [verification.md](verification.md).
7. An installer for the eMMC and a guide in [flashing.md](flashing.md).

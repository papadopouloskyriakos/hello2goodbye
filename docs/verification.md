# Hardware verification matrix

## Image: Android 17 (AOSP) on mainline Linux 6.18.60, installed on the eMMC with our U-Boot

Tested 2026-12-03 on the HELLO, booted from its own eMMC. Most boots in these tests followed a reset
or a reboot; one followed a power cycle (see "CPU under load"). Details and command output in
`docs/logs/2026-12-03-*.md`.

Where the results were measured: on the bench, with a PC monitor (its HDMI input runs the link in
DVI mode: no audio, no TV picture settings) and the author's network. "Simulated" marks a result
where a signal was produced in software, "injected" a key press that was not made by hand. No
result comes from a meeting room with a TV yet; those are listed at the end.

| Component | Result | Evidence |
|---|---|---|
| Boot | **Pass** | Boot ROM -> Rockchip DDR blob + our SPL -> U-Boot -> Android 17 from the eMMC; `sys.boot_completed=1` 51-56 s after a reboot (U-Boot without network console since 2026-12-03; before that 5 of 5 reboots with one kernel start each). The boot disk is named by partition UUID: before that, 9 of 10 boots without the author's debug settings restarted ([logs/2026-12-03-boot-race.md](logs/2026-12-03-boot-race.md)) |
| CPU under load | **Pass** | Four cores busy for 5 minutes: 1.608 GHz for the first 140 s, then the thermal governor held the CPU at 68-71 C (trip point 70 C) at 1.2-1.512 GHz; no resets, no kernel errors. Since 2026-12-03 the limits are 75/80 C as on stock. After a power cycle (power-on reset, regulator registers read back as set): 1.608 GHz at 1.35 V for about 4 minutes up to 75 C, then 1.416-1.512 GHz, no reset. With these limits 15 minutes of 720p recording stay at 1.608 GHz, 73-75 C, 27 fps ([logs/2026-12-03-load-and-memory.md](logs/2026-12-03-load-and-memory.md)) |
| Serial number | **Pass** | From the SoC's eFuse CPU ID via U-Boot: device tree `/serial-number`, `ro.serialno`, adb serial |
| HDMI video | **Pass** (owner's 4K TV) | On the owner's 4K TV (2026-12-05): HDMI mode, 1920x1080 at 60 Hz (video code 16), limited-range RGB, only 1080p modes offered to Android; the owner found the picture fine, black level and edges not checked with a test pattern ([logs/2026-12-05-first-call-on-a-tv.md](logs/2026-12-05-first-call-on-a-tv.md)). Before: 1920x1080 on a DELL E2414H monitor through the kernel display driver and drm_hwcomposer, with the link in DVI mode. With a TV's EDID (bench) the driver switches to HDMI mode and sets limited-range RGB, the AVI InfoFrame (video code 16, 16:9, underscan) and 48 kHz audio as the HDMI specification asks, read from its registers ([logs/2026-12-04-hdmi-mode.md](logs/2026-12-04-hdmi-mode.md)). On a 4K TV the kernel offers modes up to 1080p only (patch 0009), so Android drives 1920x1080 at 60 Hz and the TV scales it up ([logs/2026-12-03-hdmi-4k-tv.md](logs/2026-12-03-hdmi-4k-tv.md)) |
| TV off and on | **Simulated** | A TV that keeps the hot-plug signal high in standby or on another input (most do) changes nothing: the driver keeps the output on while it is high (from the driver code, [logs/2026-12-04-hdmi-mode.md](logs/2026-12-04-hdmi-mode.md)). A TV that drops it was simulated by forcing the connector off and on: Android stays at 1920x1080 at 60 Hz with no configuration change, since the composer keeps the last mode as Android's rule asks (patch drm_hwcomposer-0001; before it, apps saw a 1024x768 placeholder); started with no TV, Android also comes up at 1920x1080; no crash ([logs/2026-12-04-tv-off-and-on.md](logs/2026-12-04-tv-off-and-on.md)). Not yet with a real TV |
| HDMI CEC | **Not tested** | The CEC adapter is registered (`/dev/cec0`) and since 2026-12-04 its pin (GPIO7_C0, as in the stock device tree) is connected; `cec-ctl` from v4l-utils runs on the HELLO. The bench monitor has no CEC, so waking the TV and switching its input need a TV with CEC switched on ([logs/2026-12-04-hdmi-mode.md](logs/2026-12-04-hdmi-mode.md)) |
| HDMI audio | **Pass** (owner's TV) | The owner heard the far end of a Google Meet call on the TV (2026-12-05; the TV reports two-channel LPCM up to 96 kHz). On the first try nothing played after a start from cold power: the codec missed its probe and the whole sound card was missing; fixed in the device tree, then checked after a cold start and a warm restart ([logs/2026-12-05-first-call-on-a-tv.md](logs/2026-12-05-first-call-on-a-tv.md)). Bench before: Android's audio HAL plays to PCM 1 at 48 kHz, a 4 s test tone takes 4.08 s, also while the microphone records. The bench link runs in DVI mode, which carries no audio; with a TV's EDID the driver sets the audio clock (N 6144) and channel status (48 kHz, 16 bit) while a stream plays ([logs/2026-12-04-hdmi-mode.md](logs/2026-12-04-hdmi-mode.md)) |
| Microphone | **Pass** | The far end of a Google Meet call on the TV heard the room (2026-12-05), also after a start from cold power since the codec fix ([logs/2026-12-05-first-call-on-a-tv.md](logs/2026-12-05-first-call-on-a-tv.md)). Codec IN2 through the AOSP audio HAL: Camera video carries room sound; quiet room about -59 dBFS at the gain set since 2026-12-05 (IN2 boost 1; -49 dBFS at the earlier boost 4). No click at the start of a recording (patch 0006) |
| Microphone continuity and echo | **Pass** (TV, test speech, no person) | Before 2026-12-05 every recording through Android lost 1 buffer in 8 to digital silence (AOSP 17 r1's default HAL paces itself for the emulator), and the TV's echo clipped the microphone. With HAL patches 0004/0005, a deeper ALSA ring, a lower gain and no automatic noise suppressor: no lost audio in any run, no ALSA restarts, and WebRTC's echo canceller, run on recordings of test speech played through the TV, removes 56-58 dB of echo (2 dB before) and leaves the rest at the room's noise. Android's HAL test suite, microphone side: 29 passed, 0 failed. A loud far end still clips about 0.1% of samples at the owner's TV volume ([logs/2026-12-05-echo.md](logs/2026-12-05-echo.md)) |
| Microphone array | **Partial** | Not visible to Android: a voice DSP (Conexant CX2092x family, I2C4 0x41) sends one processed signal to the codec. Its output routing can be switched to one unprocessed microphone (two inputs found) and back; both reach Android, far louder than the processed signal ([logs/2026-12-03-microphone-dsp.md](logs/2026-12-03-microphone-dsp.md)). Which capsule is which, and how many there are, needs a tap test; the build leaves the processed output on |
| Camera | **Pass** | IMX317 through the RK3288 ISP: 640x480, 1280x720 and 1920x1080 advertised; preview; Camera app records 1280x720 H.264 with AAC sound, since 2026-12-03 on the hardware encoder at 29.7 fps (software encoder before: about 27 fps, CPU throttling). Starting and stopping a recording: 13 times without an error, including the first recording after a boot (AOSP patch 0002). Defect pixel correction on: fixed hot pixels in the dark at full gain 70-76 -> 24 ([logs/2026-12-03-camera-dpcc.md](logs/2026-12-03-camera-dpcc.md)); colour correction and lens shading from the module's own calibration ([logs/2026-12-03-camera-colour.md](logs/2026-12-03-camera-colour.md)); noise reduction: luma noise -60 %, colour noise -44 to -49 % at 16x gain ([logs/2026-12-03-camera-noise.md](logs/2026-12-03-camera-noise.md)). 4K: not offered. Video cannot be encoded above 1920x1088 by the hardware; 4K still photos were left out by decision (no use in a meeting room) |
| Ethernet | **Pass** | DHCP and internet access; MAC fixed (derived from the CPU ID), same after two reboots |
| Wi-Fi | **Pass** | Stock AP6356S firmware loaded at boot; a scan found 21 networks on 2.4 GHz and 36 on 5 GHz, strongest -38 dBm. Associated with a WPA2 hotspot on 2.4 GHz, DHCP, ping, validated, after a supplicant fix for access points that offer PSK-SHA256 ([logs/2026-12-03-wifi.md](logs/2026-12-03-wifi.md)). On 5 GHz: joined a home router's WPA2 network on 5680 MHz (channel 136) at -43 dBm, 360-400 Mbit/s link rate, DHCP, validated. While Ethernet is connected, Android does not use Wi-Fi |
| Bluetooth | **Pass (scan, pair)** | Adapter on at boot (BCM4356A2 patch file loaded); discovery from the pairing screen found nearby devices; pairing with a PC (numeric comparison) succeeded and was removed again ([logs/2026-12-03-bluetooth-pairing.md](logs/2026-12-03-bluetooth-pairing.md)). No Bluetooth keyboard, mouse or remote tried yet |
| USB device (adb) | **Pass** | adb over the OTG port in every test |
| USB host | **Pass** | Non-OTG port (DWC2 host controller, bus 1): a wireless keyboard and mouse receiver enumerates at 12 Mbit/s and Android lists it as keyboard, mouse, media-key and system-control inputs. Typing not checked |
| Accelerometer | **Partial** | MMA8452 reads -1 g on Z standing. `hello-camerad` turns the camera picture by 180 degrees when it reads +1 g; verified with the override property (sensor hot pixels moved to the 180-degree positions, 32 of 40), not yet by turning the HELLO over ([logs/2026-12-03-camera-mount.md](logs/2026-12-03-camera-mount.md)). No Android sensor HAL: apps see no accelerometer, so nothing rotates the TV picture |
| IR remote | **Partial** | Receiver on GPIO7_A0 decodes NEC with the HELLO remote's stock key table (kernel map `rc-hello`, patch 0007); Android loads the key layout. Power button: KEY_POWER injected into the remote's input device puts Android to sleep and wakes it again ([logs/2026-12-03-buttons-standby-swap.md](logs/2026-12-03-buttons-standby-swap.md)). No button pressed by hand yet |
| LED ring | **Pass** | SN3731 powered (GPIO7_B1 low); a light HAL owns it ([logs/2026-12-03-led-ring.md](logs/2026-12-03-led-ring.md)). Steady white while the camera streams (`hello-camerad` reports it from the ISP), dark 1.5 s after; register state checked, and in a dark room the ring blinking during a recording modulated the picture's brightness. Seen by the owner: even, and white after colour balancing. While Android starts it pulses white until the boot completes (the chip's own frame play with breathing; register state checked, not yet seen). Apps with `CONTROL_DEVICE_LIGHTS` can set colours and colour sequences through `LightsManager`; the camera light keeps priority. The home app blinks the ring white while a call rings (checked with a simulated incoming-call notification; no real call yet). The ring has 24 RGB LEDs; their channels were decoded from the stock kernel driver |
| Case buttons | **Partial** | Power key (GPIO0_A5, POWER) and the stock tree's second button (GPIO7_B2, F13) in `gpio-keys`; both read "not pressed" at rest. Not pressed by hand; where the second button sits is unknown |
| Standby | **Pass** | POWER puts Android to sleep and turns the HDMI output off (`dpms Off`); the system does not suspend (a kernel wakelock until suspend is tested), adb keeps working, a wake key restores the 1080p picture. Injected key presses |
| Keyboards | **Pass** | Keys typed on a keyboard no longer reach a shell on the HDMI text console, and Ctrl+Alt+Del no longer resets the board (injected key presses; [logs/2026-12-03-boot-race.md](logs/2026-12-03-boot-race.md)) |
| Home screen | **Pass** (on the owner's TV; focus checked with injected keys) | Own home app for a meeting room ([logs/2026-12-05-home-screen-redesign.md](logs/2026-12-05-home-screen-redesign.md)): the room's clock leads; a row of the installed video call apps (Google Meet, Jitsi Meet, Microsoft Teams, Zoom; also Nextcloud Talk, Webex, Slack, RingCentral when installed), each with its name under the icon, the remote's focus a ring and a brighter name; today's meetings with a meeting link from the synced calendar, each with Join, and how soon one within the hour starts; a field that joins from a link, a Meet code, a Zoom meeting ID or a Teams meeting ID with passcode; network state; buttons for the browser, all apps, Settings and a light/dark switch that changes the system theme, so the call apps follow. OK opens, MENU opens an app's Settings page, Back closes the all-apps view, Home returns to the start. No navigation bar, no taskbar and no recent apps screen (Launcher3 is left out of the build). A real Google Meet event was listed and opened Meet's pre-join screen. Not yet checked: the light skin of this version, the owner's judgement of it. Launcher3's home screen could not be used with D-pad keys at all ([logs/2026-12-03-home-screen.md](logs/2026-12-03-home-screen.md)). No Phone or Messaging apps (no telephony). Fresh installs keep the screen on for 30 minutes without input (AOSP: 1 minute) |
| Release 1.0 install and way back | **Pass** (author's unit, bench) | `install.sh` with Google apps and an adb key on a unit running hello2goodbye: eMMC copy read twice and equal, the unit's own firmware and calibration files added, written and read back identical; the release started with `ro.debuggable` 0, release keys, SELinux enforcing, Wi-Fi scan, Bluetooth, camera, Google apps, no crashes. `restore.sh` wrote the copy back, read back identical, and the previous system started with its state unchanged ([logs/2026-12-06-release-1.0.md](logs/2026-12-06-release-1.0.md)). From a stock system: checked on a copy of the eMMC only |
| Fresh install | **Pass** | First boot on empty data partitions: 4 min 18 s, own home screen without a setup wizard, call light allowed, 30-minute screen timeout, no lock screen, built-in WebView, enforcing without denials or crashes; Wi-Fi now on from the first boot ([logs/2026-12-03-fresh-install.md](logs/2026-12-03-fresh-install.md)) |
| Camera in a web page | **Pass** | WebRTC `getUserMedia` in the built-in WebView browser: permission prompt, 640x480 at 29.6 frames per second shown, none dropped; playback needs a user gesture in this browser ([logs/2026-12-03-web-camera.md](logs/2026-12-03-web-camera.md)). No meeting service's web client tried |
| H.264 decoding | **Pass** | RK3288 video decoder through Codec2 (`c2.firefly.h264.decoder`, first choice for H.264): 1080p at 44 frames per second into buffers, 720p at 90; the decoder interrupt counts one per frame ([logs/2026-12-03-video-decode.md](logs/2026-12-03-video-decode.md)). Apps decoding to the screen failed on the first frame until an SELinux rule let the codec service use the app's shared memory; since then Chrome's WebRTC decodes incoming H.264 on it at up to 1280x720 ([logs/2026-12-03-webrtc-loopback.md](logs/2026-12-03-webrtc-loopback.md)) |
| H.264 encoding (hardware) | **Pass** | Kernel: the RK3288's H1 encodes 720p in 8.8 ms and 1080p in 19 ms per frame ([logs/2026-12-03-h264-encode.md](logs/2026-12-03-h264-encode.md)). Android: Codec2 encoder `c2.hello.h264.encoder`, first for H.264; reads camera and decoder frames in place (same stream as when copied); VTS 19 + 13 + 7 tests passed; CTS bitrate limits met on the CTS clips at 5-25 Mbit/s (largest one-second window 1.08 times the bitrate for CBR), quality limits met (lowest frame 34.7 dB); Camera app records 720p at 29.7 fps with the encoder at 2.7 % CPU ([logs/2026-12-03-codec2-encoder.md](logs/2026-12-03-codec2-encoder.md)). Meet, Zoom and Teams do not use it |
| Video call load (browser) | **Pass** | Chrome sending the camera to itself over WebRTC (encoder and decoder of a 1:1 call, both on the HELLO): VP8 settles at 960x540, 20 frames per second, limited by the CPU ([logs/2026-12-03-webrtc-loopback.md](logs/2026-12-03-webrtc-loopback.md)). H.264 with the hardware encoder and decoder: 960x540 at 27-29 frames per second, limited by bandwidth, 0 frames dropped (before, with Android's software encoder: 480x270-640x360) ([logs/2026-12-03-codec2-encoder.md](logs/2026-12-03-codec2-encoder.md)). A call between two people not tried yet |
| Boot logo | **Pass** | The project's wordmark, centred, from about 1 s after the kernel starts until Android's boot animation (also the wordmark) takes over at 16 s; seen in the framebuffer dump ([logs/2026-12-03-boot-logo.md](logs/2026-12-03-boot-logo.md)) |
| Watchdog | **Pass** | Hardware watchdog (armed by our SPL) is fed by the kernel; when feeding stops it resets the board after 89 s and Android boots again by itself ([logs/2026-12-03-watchdog.md](logs/2026-12-03-watchdog.md)) |
| Swap | **Pass** | 512 MiB zram swap active at boot under enforcing |
| Google apps (optional) | **Pass** | With MindTheGapps' core (owner-supplied, not distributed): Google Play services 26.11 starts from its APEX, check-in with Google succeeds, a Google account with 2-Step Verification signs in, the Play Store installs an app ([logs/2026-12-03-google-apps.md](logs/2026-12-03-google-apps.md)) |
| Google Meet 385.0 | **Partial** | Installed from the Play Store as a 32-bit app, starts and stays open (without Google Play services it closed after a second); no call made yet |
| Microsoft Teams | **Partial** | Installed from the Play Store (2026203802, 32-bit) once the build declared portrait and location like an AOSP tablet; starts on its welcome screen; no sign-in or call yet |
| Jitsi Meet 26.4.0 | **Partial** | Installed from the Play Store (32-bit), starts; no call yet |
| Cisco Webex | **Fail** | The Play Store reports it as not compatible: current releases are 64-bit only. Its web client in Chrome (installed from the Play Store) remains |
| Zoom Workplace 7.2.5 | **Partial** | Installs as a 32-bit app (`armeabi-v7a`) and opens in its tablet layout, landscape; no call made yet |
| microSD | **Pass** | The port ran from a microSD card before the eMMC install; U-Boot tries a card first. A rescue card with the current system: not made, by decision (recovery works over USB from a PC, see [flashing.md](flashing.md#ways-back)) |
| USB audio devices | **Not supported** (decided) | The kernel's USB audio driver is only configured as a module, and the build ships no kernel modules. A USB speakerphone was not wanted, and Android would prefer any USB microphone (some air-mouse dongles carry one) over the room microphone for calls |
| Speaker, lens tilt | **None** | No speaker (sound goes to the TV over HDMI); the lens is tilted by hand |
| Motion detection | **Not done** (decided) | A feature of the stock app and its cloud; not part of a meeting-room build |
| SELinux enforcing | **Pass** | Enforcing from boot (no `androidboot.selinux` argument). Settings, a Camera app recording with sound, a Wi-Fi scan, Bluetooth discovery, Zoom's start and an adb root shell work, with no denial while they ran. Denials left at boot are in AOSP's own domains ([logs/2026-12-03-selinux.md](logs/2026-12-03-selinux.md)) |

### Still needing a person (Android 17)

- A call in Zoom, Teams and Jitsi Meet (Google Meet done on a TV, 2026-12-05), echo with a person
  talking at the same time as the far end (the echo with test speech is measured, see
  [logs/2026-12-05-echo.md](logs/2026-12-05-echo.md)), and an H.264 call between two people (Chrome or Jitsi Meet); whether each app's incoming call
  makes the LED ring blink.
- The TV's black level and edges with a test pattern; how the apps look on the TV from a sofa;
  the TV switched off, to another input and back, and the HELLO started while the TV is off; CEC
  with the TV.
- The IR remote and the case buttons pressed by hand; an air mouse or a Bluetooth remote.
- The LED ring's start-up pulse and call blink seen by eye.
- The HELLO turned upside down (picture turn).
- A tap on each microphone while recording (which capsule is which).
- The camera in daylight and on a test chart (sharpness).

## Image: mainline Linux 6.18.60 test kernel, started from RAM (no Android yet)

Tested 2026-12-02 with `kernel/build-test-kernel.sh` and `rk3288-hello.dtb`, booted through
[ram-boot.md](ram-boot.md). Four boot configurations (with and without the kernel's own display
driver, with and without `clk_ignore_unused pd_ignore_unused`) each ran for more than 200 s.

| Component | Result | Evidence |
|---|---|---|
| CPU, RAM | **Pass** | 4 cores, 1.98 GB usable |
| Power (ACT8846, SYR827/828) | **Pass** | rails at the stock HELLO voltages; board stays up |
| Temperature sensors | **Pass** | CPU and GPU zones read about 42-44 C |
| HDMI video | **Pass** | kernel display driver: `HDMI-A-1 connected 1920x1080` |
| HDMI audio | **Partial** | ALSA device present; nothing played |
| Ethernet | **Pass** | DHCP, HTTP and telnet to the test system |
| Wi-Fi | **Partial** | `brcmfmac` loads the stock firmware and NVRAM, `wlan0` comes up; not associated |
| Bluetooth | **Not tested** | |
| Camera | **Pass** | IMX317 found at I2C3 0x1a; 1920x1080 at 30 fps through the TX1RX1 D-PHY, ISP and main path. With `hello-camerad` running (automatic exposure, gray-world white balance, black level, gamma) colours and exposure look natural; contrast is still a little flat. 4K mode not tried |
| Microphone | **Partial** | codec registered, capture device present; nothing recorded yet |
| Accelerometer | **Partial** | MMA8452 driver bound; values not read |
| eMMC, microSD | **Pass** | both detected (read only; nothing written) |
| LED ring, IR remote | **Not tested** | |

## Image: stock Android 5.1.1 + system edit of 2026-12-02 (network ADB, Solaborate launcher removed)

Tested 2026-12-02 01:10-02:00 CET over network ADB as root. Raw evidence on the owner's laptop under `~/hello2goodbye/logs-live/`.

| Component | Result | Evidence |
|---|---|---|
| HDMI video | **Pass** | `/sys/class/display/HDMI`: connected, enabled, `1920x1080p-60`; modes offered: 1080p60, 720p60, 480p60. UI screenshots are 1920x1080. No 4K mode offered on this display. |
| HDMI audio | **Not tested** | ALSA card `RK-HDMI-I2S` present; the HAL opened an output stream for a system sound. Nobody listened. |
| Ethernet | **Pass** | DHCP lease, ping, ADB session carried over it all night. |
| Wi-Fi 2.4 GHz | **Pass (scan)** | AP6356S firmware `fw_bcm4356a2_ag.bin` + `nvram_ap6356.txt` loaded; 42 networks seen, strongest -38 dBm. Not associated (saved networks belong to a previous router). |
| Wi-Fi 5 GHz | **Pass (scan)** | 22 networks seen, strongest -49 dBm. Not associated. |
| Bluetooth | **Partial** | Adapter enabled (`state: 12` = ON). No scan or pairing done. |
| Camera | **Partial** | Stock Camera2 app previewed and recorded: IMX317 streaming at 29.7 fps, auto-exposure and white balance running, output 1920x1080 H.264 ~30 fps (8.7 s, 4.2 MB). **Lens was covered by the desk**, so image content, focus, colour and 4K capture are unverified. |
| Microphone | **Pass, with caveats** | One live analog input: codec **IN2 (differential) -> BST2 -> RECMIXR -> mono ADC -> IF2**, captured on `pcmC0D0c` (stereo device, same signal copied to both channels). Level scales with `IN2 Boost` (-70 / -42 / -20 dBFS at 0 / 4 / 8) and the spectrogram shows broadband transients consistent with taps/typing. IN1 and IN3 are dead (-90 dBFS). Both DMIC inputs give no signal. Not verified with a known sound source. |
| "4-microphone array" | **Not reproduced** | Android only ever sees **one mono channel**. The Hello app uses plain Android/WebRTC audio (`VOICE_COMMUNICATION`), no private device node. If there are four capsules they are combined before the codec; there is no per-microphone access. |
| Stock recording level | **Fail / too low** | Audio in the Camera2 recording: mono AAC, RMS -87 dBFS, peak -51 dBFS. The default route leaves `IN2 Boost` at 0. Usable level needs boost about  4. |
| Speaker | **N/A** | Owner recalls none; codec speaker outputs exist but nothing is known to be connected. |
| Lens tilt | **N/A (manual)** | Owner: manual only. No motor driver found. |
| Accelerometer | **Pass** | MMA8452 delivers X/Y/Z events on `event2`; Z about  -1 g with the unit lying as it was. |
| Gyro / compass / light / proximity / pressure | **Not present** | Listed by the sensor HAL but no chips on I2C. |
| LED ring | **Not tested** | SN3731 present on I2C-1 @0x74; control is via `libLedsFrameJNI.so`. Needs someone looking at the device, or a camera pointed at it. |
| IR remote | **Not tested** | Receiver driver loaded (`ff680000.pwm`); needs a button press. |
| USB host | **Pass** | Owner's keyboard worked (Alt+Tab, Win+Enter) earlier in the session. |
| USB OTG device mode / USB ADB | **Not confirmed** | Port switched to device mode at runtime; no cable was attached (`vbus_status` 0). |
| microSD | **Not tested** | No card inserted. |
| Internal storage | **Pass** | `/data` 2.8 GB, internal "SD" 2.5 GB, both mounted and writable. |
| Motion detection | **Not tested** | Was a feature of the Hello app and its cloud. |

### Still needing a person or a prop

Uncover the lens (camera image, 4K); make a known sound (mic level and quality); look at the LED ring; press a remote button; listen to HDMI audio; insert a microSD card; plug the A-to-A cable for USB ADB.

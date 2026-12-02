# 2026-12-02 01:05 CET - live hardware and driver inventory (stock 5.1.1, edited system image)

Read over network ADB with root. Raw captures (`dmesg`, `getprop`, `lsmod`, input/ALSA/I2C lists, `cam_board.xml`, camera and sensor dumps) are on the owner's laptop in `~/hello2goodbye/logs-live/`; they contain serials and MAC addresses and are kept out of git.

| Function | Part / driver | Evidence |
|---|---|---|
| SoC | Rockchip RK3288, device-tree boot | `/proc/cpuinfo` |
| RAM | 2 GB | `MemTotal: 2060724 kB` |
| Kernel | Linux 3.10.0, `solaborate@soldev-build05`, built 2017-11-03 | `/proc/version` |
| Wi-Fi / BT | **AMPAK AP6356S** (Broadcom BCM4356), `bcmdhd` driver 1.363.59.144.7, interface `wlan0`; BT over HCI UART (H4) | dmesg `wifi_chip_type = ap6356s`; `/sys/class/rkwifi/chip` |
| Camera | **Sony IMX317**, MIPI CSI 2-lane, RAW10, on the RK3288 ISP through Rockchip **CamSys** v0.32 (userspace sensor driver + `/system/etc/IMX317.xml` tuning). One camera, reported as FRONT, HAL device version 1.0 | `/system/etc/cam_board.xml`; dmesg; `dumpsys media.camera` |
| Audio codec | **Realtek RT3261** on I2C-2 @0x1c; ALSA card 0 `RK_RT3224` (2 PCMs, playback + capture each) | `/proc/asound`, I2C name |
| HDMI / SPDIF audio | ALSA card 1 `RK-HDMI-I2S`, card 2 `RK-SPDIF-CARD` | `/proc/asound` |
| LED ring | **SN3731** matrix LED driver on I2C-1 @0x74; driven from userspace by `libLedsFrameJNI.so` (in the Hello app and in `TestingApp` = `com.android.ledscolortool`) | I2C name; app native libs |
| Accelerometer | Freescale **MMA8452** on I2C-4 @0x1d (`gsensor` input device). The HAL also lists gyro/compass/light/proximity/pressure, but no such chips were found on I2C - likely stock HAL placeholders | I2C name; `dumpsys sensorservice` |
| IR remote | Rockchip `pwm remotectl` on `ff680000.pwm` (input `event0`) | dmesg, `/proc/bus/input/devices` |
| Buttons | `rk29-keypad` (input `event1`); headset detect `rockchip_headset` | input devices |
| RTC | HYM8563 (I2C-0 @0x51), PCF8563 (I2C-1 @0x51) | I2C names |
| Power | SYR82x x2 (CPU/GPU rails) and ACT8846 PMIC; an `rk808` probe fails (not fitted) | I2C names, dmesg |
| TV encoder | RK1000 control/TVE present on I2C-4 (composite/audio; audio card probe deferred) | I2C names |
| Debug UART | `ttyFIQ0` console (kernel cmdline); `ttyS0` at `ff180000` | dmesg |
| GPIO | `gpio169` exported, output, value 1 - purpose unknown | `/sys/class/gpio` |
| Voice wake word | `libSnsr.so` (Sensory) inside the Hello app | app native libs |
| Video calls | WebRTC (`libjingle_peerconnection_so.so`) inside the Hello app | app native libs |

Still open:
- **Microphone array**: how the 4 mics reach the SoC (through RT3261 inputs/DMIC or another path). `tinymix` gave no capture controls by name; needs `mixer_paths.xml` and a recording test.
- **Lens tilt**: no motor driver, stepper or servo showed up in dmesg, I2C or PWM. The tilt may be purely mechanical (hand-adjusted). To be confirmed on the unit.
- **Speaker**: not yet identified; RT3261 has speaker outputs.

## Changes made in this session (reversible)

- `pm disable com.solaborate.helloappsupdater` and `pm disable com.solaborate.hello.install_apk_silently`, both force-stopped. Undo with `pm enable <package>`.
- `echo 2 > /sys/bus/platform/drivers/usb20_otg/force_usb_mode` (OTG port to device mode) - runtime only, reverts to host on reboot.

Running after the changes: `com.solaborate.hello` (main Hello app) and `com.waxrain.airplaydmr` (AirPlay receiver with a watchdog process).

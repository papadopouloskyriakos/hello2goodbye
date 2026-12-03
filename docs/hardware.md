# Hardware

Everything below was read from one unit (board `vBox_Hello_Ver1.1`, dated 2016.12.27) and from
the public FCC filing. "Verified" means seen on that unit on the date given.

## Summary

| Part | What it is | Source |
|---|---|---|
| SoC | Rockchip RK3288, quad-core Cortex-A17, Mali-T760 | USB ID `2207:320a`, `/proc/cpuinfo`. Verified 2026-12-01 |
| RAM | 2 GB | `MemTotal`. Verified 2026-12-02 |
| Storage | 8 GB Samsung eMMC (15,269,888 sectors) | `rkdeveloptool rfi`. Verified 2026-12-01 |
| Camera | Sony IMX317, MIPI CSI-2, 2 lanes, RAW10, on the RK3288 ISP | stock camera configuration and kernel log. Verified 2026-12-02 |
| Wi-Fi and Bluetooth | AMPAK AP6356S (Broadcom BCM4356), 802.11a/b/g/n/ac | kernel log, FCC test reports |
| Audio codec | Realtek RT3261 family on I2C | kernel log, ALSA |
| Microphone | one mono analog channel on codec input IN2 | see [logs/2026-12-02-microphone-path.md](logs/2026-12-02-microphone-path.md) |
| LED ring | 24 RGB LEDs on an SN3731 LED driver (I2C), driven from user space | I2C device name; stock app and kernel driver ([logs/2026-12-03-led-ring.md](logs/2026-12-03-led-ring.md)) |
| Accelerometer | MMA8452 | I2C device name, input events |
| IR receiver | Rockchip PWM remote receiver | kernel log |
| Power | DC 5 V, 2.5 A, barrel jack | FCC test reports |
| Manufacturer | Shenzhen Jinjiutianshi Industry Co., Ltd. | FCC test reports |
| FCC ID | 2ALUI-HELLO | see [fcc/README.md](fcc/README.md) |

There is no speaker (sound goes out over HDMI) and no battery. The lens tilt is manual.

The "array of four microphones" from the marketing is not visible to Android as such: it sees a
single mono channel. Between the microphones and the codec sits a Conexant CX2092x-family voice
DSP (I2C4, address 0x41) that sends its processed signal on; it can be switched to pass one
unprocessed microphone instead (two inputs found), which is how single microphones can be
recorded for tests ([logs/2026-12-03-microphone-dsp.md](logs/2026-12-03-microphone-dsp.md),
[wiring.md](wiring.md#audio)).

For buses, GPIO assignments and power rails see [wiring.md](wiring.md).

## Rear panel

Left to right: USB-A, RES pinhole, USB-A, HDMI, DC IN, Ethernet, microSD slot, power button.

One of the two USB-A ports is the OTG port. It is the only one that works for flashing mode.
On the stock system it is forced to host mode, so it behaves like an ordinary USB port.

## Stock software

- Android 5.1.1 (LMY49F), Rockchip product `rk3288_box`, built 2017-11-24.
- Linux 3.10.0.
- Build type `userdebug` with test keys, `ro.adb.secure=0`, SELinux permissive, `su` present.
- No verified boot on the system partition.

## Flashing mode

The stock bootloader has a Rockchip USB mode ("rockusb", loader mode). In it a PC can read and
write the eMMC with `rkdeveloptool`. Verified 2026-12-01.

You need a USB-A to USB-A data cable. Charge-only cables do not work.

1. Connect the cable from the HELLO's OTG port to the PC.
2. Unplug the HELLO's power.
3. Press and hold RES with a paperclip.
4. Plug the power in while holding. Keep holding about five seconds, then release.
5. On the PC, `lsusb` shows `2207:320a` and `rkdeveloptool ld` shows `Loader`.

Notes from doing this many times:

- It does not always work first time. If nothing appears, repeat from step 2, and try the other
  USB port.
- The HDMI output stays dark in this mode.
- To leave the mode, unplug the power and plug it back in without touching RES.
- Unplug the USB cable before a normal boot. In normal boot the port is a USB host and puts
  5 V on the cable. Two hosts on one cable is outside the USB specification.

On Linux the device node belongs to root. Either run the tool with `sudo`, or add a udev rule:

    SUBSYSTEM=="usb", ATTRS{idVendor}=="2207", MODE="0660", GROUP="plugdev"

## Quirks of the stock loader

Verified 2026-12-01 with `rkdeveloptool` 1.32:

- `rl <begin> <length> <file>` takes `<begin>` in 512-byte sectors and `<length>` in bytes.
- `rcb` and `ppt` are not supported. After them the loader stops answering until the device is
  power-cycled into flashing mode again. Use only `ld`, `rfi`, `rci`, `rl` and `wl`.
- In loader mode, address 0 is raw eMMC sector 0x2000. The first 4 MiB of the eMMC, which hold
  the first-stage loader, cannot be read or written this way.
- One transient read error was seen in four full passes. Always read twice and compare.

## Partition table

Legacy Rockchip `parameter` layout, no GPT. Offsets and sizes in 512-byte sectors, as seen in
loader mode.

| Partition | Offset | Size | Content |
|---|---|---|---|
| parameter | 0x0 | 0x2000 | Rockchip parameter block, several copies |
| uboot | 0x2000 | 0x2000 | |
| misc | 0x4000 | 0x2000 | |
| resource | 0x6000 | 0x8000 | device tree and logos |
| kernel | 0xE000 | 0x8000 | |
| boot | 0x16000 | 0x10000 | Android boot image |
| recovery | 0x26000 | 0x10000 | Android boot image |
| backup | 0x36000 | 0x1A000 | |
| cache | 0x50000 | 0x40000 | ext4 |
| kpanic | 0x90000 | 0x2000 | |
| system | 0x92000 | 0x300000 | ext4, 1.5 GiB |
| metadata | 0x392000 | 0x8000 | ext4 |
| userdata | 0x39A000 | 0x5DC000 | ext4, 2.9 GiB, not encrypted |
| radical_update | 0x976000 | 0x20000 | ext4 |
| user | 0x996000 | to the end | FAT, 2.5 GiB |

Check your own `parameter` block before relying on these numbers; see [backup.md](backup.md).

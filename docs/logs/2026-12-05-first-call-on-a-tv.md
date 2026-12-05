# 2026-12-05: first call on a TV; no sound after a start from cold power, fixed

The HELLO was moved from the bench monitor to the owner's 4K TV and used for a real Google Meet
call with a person on another device. Evidence level: room (a person on each end, a real TV).

## What the TV link runs

Read from the HDMI controller's registers and the TV's EDID with the session kit (`s.sh tv`):

- HDMI mode (not DVI as on the bench monitor), video code 16 = 1920x1080 at 60 Hz, limited-range
  RGB, AVI InfoFrame as on the bench with a TV's EDID
  ([2026-12-04-hdmi-mode.md](2026-12-04-hdmi-mode.md)).
- The kernel offers only 1920x1080 modes to Android although the TV is a 4K set (patch 0009).
- The TV reports two-channel LPCM up to 96 kHz (plus AC-3 and DTS), a video latency of 80 ms, and
  CEC physical address 4.0.0.0 (HDMI input 4).
- `PHY_STAT0` reads 0xf3 on the TV (receiver sense set), 0x03 on the bench monitor. The driver
  ignores receiver sense while the hot-plug line is high, so this changes nothing in how a TV in
  standby is handled.

The owner found the picture fine. Black level and edges were not checked with a test pattern.

## First call: no sound in either direction

The far end heard nothing (not even a knock on the HELLO), and the TV played nothing, with the
volumes of the TV and the HELLO high. The kernel log of that boot:

```
[    0.914727] rt5640 2-001c: Device with ID register 0x0 is not rt5640/39
[    2.329737] No soundcards found.
[   12.518180] platform sound: deferred probe pending: asoc-simple-card: parse error
```

The audio codec did not answer when its driver read the chip ID, so the sound card, which carries
both the codec link and HDMI audio, never appeared. The audio HAL's streams went to an error state
(AudioFlinger: `read failed: framesRead=-38`, `Error while writing data to HAL: -38`), and the
start-up service that sets the microphone route (`hello-audio-route`) ran without a card, which
left the input gain at 0.

The HELLO had been unplugged for the move: **a start from cold power**. Every boot with a sound
check before had been a warm restart (`reboot`), during which the codec stays powered. The cold
start check of 2026-12-03 covered the power rails and CPU load, not sound.

Recovered during the call without a restart: binding the codec driver again (`echo 2-001c >
/sys/bus/i2c/drivers/rt5640/bind`) brought the card up, a restart of `audioserver` (the audio HAL
restarts with it) gave Android new streams, and starting `vendor.hello-audio-route` set the
microphone route. The owner then had sound both ways in the same call.

## Fix

The codec's enable line (GPIO0_B3, `codec-en-gpio` in the stock device tree) was a GPIO hog: set
high early, with no wait before the driver read the chip. The mainline driver has its own handling
for this line, `realtek,ldo1-en-gpios`: it drives it high and waits 400 ms before reading the ID
(`sound/soc/codecs/rt5640.c`, `rt5640_i2c_probe`). The device tree now gives the line to the
codec node and drops the hog; nothing else changed in the compiled tree.

The new device tree was written to the boot partition from Android as root over Wi-Fi, the same
steps as `android/update-emmc-partitions.sh` (old file kept as `.prev`, read back identical).

## Result

- Start from cold power (owner unplugged the HELLO; reset status register `GLB_RST_ST` 0 =
  power-on): no codec error, sound card present, microphone route set, no audio HAL error. The
  owner joined the call again and had sound both ways at once.
- Warm restart afterwards (`GLB_RST_ST` 1 = soft reset): the same.

## Not yet tested

- The echo tests of the session sheet (far end on a headset, double talk, a louder TV).
- Calls in Zoom, Teams and Jitsi Meet on the TV.
- CEC with this TV.

# 2026-12-03: the microphone front end is a voice DSP that can pass raw microphones

Device: Android 17 from eMMC, mainline Linux 6.18, as root over USB adb. Nothing was opened.

## Question

Android sees one mono microphone signal on codec input IN2
([2026-12-02-microphone-path.md](2026-12-02-microphone-path.md)), while the HELLO was sold with a
microphone array. Can the separate microphones be reached without opening the case?

## What answers on the bus

On I2C4 (the accelerometer's bus), `i2cdetect` over 0x40-0x48 gets an answer at **0x41** only.
The stock system ships a command-line tool for a Conexant (now Synaptics) CX2092x-family voice
DSP that talks to this address. The DSP runs its own firmware and sends its output to the codec.
Whether the stock tree's "XFM" enable and reset lines belong to it is open: holding the reset
line (GPIO5_B1) low for 200 ms did not reset it (it kept answering, mailbox unchanged).

The stock tool itself fails on the new kernel (it never sees a reply). Its command mailbox works
when driven with plain `i2ctransfer`:

- registers are 16-bit addresses, data 32-bit little-endian words;
- a command writes its module id and arguments from register 0x0004, then the command word
  `(command << 16) | argument count` to 0x0000 (a "get" command has bit 8 set and asks for up to
  13 words back);
- the firmware sets bit 31 of 0x0000 when done, with the reply's word count in bits 15:0 and the
  reply from 0x0008.

Firmware version (control command 0x103): **6.120.0.0**, answered at once.

## Output routing

Module 0xD308632C chooses what the DSP sends out, one value per output slot: command 0x140 reads
it, 0x40 sets it.

| Value | Signal |
|---|---|
| `c0` | the DSP's processed output (the default: `c0 c0`) |
| `1c0`, `1c1` | microphone 0, microphone 1, unprocessed |
| `2c0`, `2c1` | the reference (playback) inputs |

Setting `1c0 1c0`, `1c1 1c1` and mixed pairs read back as set; `c0 c0` was restored and read back
at the end. Recorded from the codec (4 s each, `tinycap` on card 0, device 0):

- processed: about -42 dBFS in a quiet room;
- microphone 0 unprocessed: about -17 dBFS, mostly 1-4 kHz; microphone 1: about -21 dBFS, broader;
  both clip at times (the unprocessed signal is far hotter than the codec's input gain expects);
- with a different value per slot, the recording followed the second (right) slot. This rests on
  two sequential recordings in a room that was not quiet throughout, so it is a weak result.

So the unprocessed microphones reach Android through the same codec input, one at a time.

## Not established

- How many capsules there are: only microphone inputs 0 and 1 were tried.
- Which capsule is which: needs someone tapping each one while recording.
- Whether a routing change survives a restart (expected not: the firmware starts with `c0 c0`).
- What the processing does (beamforming, noise suppression, echo cancellation) and how well.

## What the build does

Nothing: the DSP stays at its default processed output, which is what a call should use. Per-
microphone recording needs root and the routing commands above, so it is a diagnostic, not a
feature. The DSP's firmware update commands were never used: there is no backup of its flash.

Verified 2026-12-03.

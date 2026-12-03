# 2026-12-03: HDMI playback and microphone capture at the same time

Device: Android 17 from eMMC, kernel 6.18.60 with patches 0001-0005. Sound card "HELLO"
(simple-audio-card): PCM 0 = RK3288 I2S0 + codec (microphone), PCM 1 = the same I2S0 + HDMI.
Tools: AOSP `tinyplay`, `tinycap`; test tone `tone1k.wav` (1 kHz, 4.0 s, 48 kHz stereo 16 bit).
Durations measured with `date +%s.%N` around each command.

## Before: one stream re-clocks the other

Device tree as of patch 0005: codec node with `clocks = <&cru SCLK_I2S0_OUT>`, `mclk-fs` 256 on
the codec link and 512 on the HDMI link.

| Test | Expected | Measured |
|---|---|---|
| tone on PCM 1 alone | 4.0 s | 4067 ms |
| 3 s capture on PCM 0 alone | 144,000 frames | 143,360 frames |
| tone on PCM 1 while PCM 0 captures | 4.0 s | 2111 ms (double speed) |
| 2 s capture on PCM 0 while PCM 1 plays | 96,000 frames | 49,152 frames (half rate) |

The kernel logged `rt5640 2-001c: ASoC error (-22): at snd_soc_dai_set_sysclk() on rt5640-aif1`
whenever the codec link opened during HDMI playback. Through Android the HDMI stream failed
(`AHAL_StreamAlsaMonoPipe: Error writing into ALSA: -1`) after a recording stopped.

Cause: both links drive the one I2S controller, but each asked simple-audio-card for its own
master clock rate (256 fs and 512 fs), so the stream that opened second changed the clock under
the first. In addition the codec link set the I2S0 output clock on every open, and to rate 0 on
every close (`simple_util_shutdown`), because the codec node named it as its MCLK. The codec does
not use MCLK (it runs from the bit clock through its PLL, patch 0005).

## Change

Codec node without `clocks`/`clock-names` (rt5640 takes the clock as optional), and
`mclk-fs = <512>` on both links.

## After (boot of 2026-12-03 03:07 CET)

| Test | Expected | Measured |
|---|---|---|
| tone on PCM 1 alone | 4.0 s | 4079 ms |
| tone on PCM 1 while PCM 0 captures | 4.0 s | 4076 ms |
| 6 s capture on PCM 0 while PCM 1 plays | 6 s | 6.06 s of frames |
| 2 s capture on PCM 0 while PCM 1 plays | 2 s | 2.05 s of frames |

No ASoC errors. The capture taken during the tone holds room sound (-49.6 dBFS in quiet seconds);
the 1 kHz test tone appears in it only at -65 to -80 dBFS, so HDMI audio does not leak into the
microphone signal. A touch sound played through Android's audio HAL opened PCM 1 at 48 kHz,
16 bit, stereo, with no write errors. Not yet heard: the bench display has no speakers.

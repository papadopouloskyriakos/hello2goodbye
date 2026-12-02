# 2026-12-02 - microphone path investigation

Tooling: the stock image has no `tinymix`/`tinycap`, so `scripts/alsatool/` (Go, static, arm32) was written to list/set ALSA mixer controls and capture PCM with raw ioctls. Pushed to `/data/local/tmp/alsatool` on the device.

## Findings

1. **Sound hardware**: ALSA card 0 `RK_RT3224` (Realtek RT3261-family codec, "rt3224, no dsp" per the driver) on the RK3288 I2S. Two capture devices (`pcmC0D0c`, `pcmC0D1c`), both stereo-only, 8-96 kHz.
2. **Route Android actually uses** (captured from the mixer while the stock Camera2 app was recording): `RECMIXR BST2 Switch`=1, `Mono ADC MIXR ADC1 Switch`=1, `IF2 ADC R Mux`=`Mono ADC MIXR`, `ADC IF2 Data Switch`=`right copy to left`, `Mono ADC Capture Volume`=60, plus the driver's power switches (`BT voip PM1/PM3`, `BT INCALL PM1 1/5`, `PM2 2`). Capture is on `pcmC0D0c` at 48 kHz stereo. That is: **analog input IN2 (differential) -> one ADC channel -> duplicated to L and R**.
3. **Direct captures with that route**: IN2 is live and scales with `IN2 Boost`: -70.3 dBFS (boost 0), -41.8 (4), -19.7 (8). At boost 4 the short-time level swings between -44 and -30 dBFS and the spectrogram shows broadband click/tap transients over a low-frequency floor - real acoustic or mechanical pickup, not a floating pin.
4. **Other inputs**: IN1 and IN3 at maximum boost: -91 / -90 dBFS, flat (nothing connected). DMIC1 and DMIC2: no signal (an earlier "signal" there was only a start-of-capture DC transient; later windows were digital zero).
5. **The Hello app** records through standard Android APIs (WebRTC `AudioSource`, `USAGE_VOICE_COMMUNICATION`); its dex files reference no audio device nodes. Wake-word detection is `libSnsr.so` (Sensory) in software on the same stream.
6. **Stock level is very low**: the Camera2 test recording's audio track is -87 dBFS RMS because the route leaves `IN2 Boost` at 0.

## Conclusion

From software there is exactly one microphone channel. The advertised four-microphone array is not exposed as four signals; any combining happens in hardware ahead of the codec's IN2 pins (the FCC photos show a separate shielded sub-circuit with its own ICs at the Ethernet end of the board, which is a candidate, unconfirmed). A clean image needs: the RT3261 codec driver, the IN2->mono-ADC route above, and a sensible default boost.

To do: confirm with a known sound source; find a boost value that neither clips nor hisses; check whether the `VOICE_COMMUNICATION` route sets a different gain from the camcorder route.

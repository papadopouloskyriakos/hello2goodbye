# 2026-12-03: microphone capture is silent until the codec is clocked from BCLK

Device state: Android 17 from eMMC, kernel with patches 0001-0004 (no codec change yet),
simple-audio-card "HELLO" (rk3288-hello.dts): dai-link 0 = RK3288 I2S0 + codec (driver
`rt5640`, stock name RT3261), dai-link 1 = I2S0 + HDMI. Tools: AOSP `tinymix`, `tinycap`,
`tinyplay`, toybox `i2ctransfer`, `devmem`. All mixer and register changes below are volatile.

## 1. Every capture is exact digital zero

Route set to the path the stock system used for the same microphone (IN2, differential):

```
tinymix -D 0 "RECMIXL BST2 Switch" 1; tinymix -D 0 "RECMIXR BST2 Switch" 1
tinymix -D 0 "Stereo ADC MIXL ADC1 Switch" 1; tinymix -D 0 "Stereo ADC MIXR ADC1 Switch" 1
tinymix -D 0 "IN2 Boost" 4
tinycap on4.wav -D 0 -d 0 -c 2 -r 48000 -b 16 -T 3
-> both channels: peak 0, no non-zero sample
```

Also all zero: with the mono ADC path (`Mono ADC MIXL/R ADC1 Switch`, `Mono ADC Capture Switch`),
with `DAI select` = `1:2|2:1` and `1:1|2:1`, with `SDI select` = `IF2`, while playing on the same
PCM, and with a codec-internal DAC -> `DIG MIX` -> `Stereo ADC1 Mux` loopback of a 1 kHz tone.

## 2. What is running during a capture

Codec DAPM (`/sys/kernel/debug/asoc/HELLO/rt5640.2-001c/dapm`): IN2P, BST2, RECMIXL/R, ADC L/R,
Stereo ADC MIXL/R, Stereo Filter, IF1 ADC, AIF1TX, I2S1 all On.

Codec registers (regmap debugfs): 0x0e=0x0440 (IN2 differential, boost 4), 0x1c=0x2f2f (ADC 0 dB,
unmuted), 0x61=0x8006, 0x62=0x8000, 0x64=0x1000, 0x65=0x0c00 (path powered), 0x70=0x8000 (I2S1
slave, I2S, 16 bit), 0x80=0x0000 (system clock = MCLK), 0xfa=0x3f01.

SoC I2S0 (`devmem`): XFER=0x3 (TX and RX started), CKR=0x00033f3f (master, MCLK/4 = 64 fs BCLK),
RXCR=0xf (16 bit), FIFOLR receive level 10..15 and moving. Clock tree: `i2s0_clkout` enabled,
12288000 Hz, parent `i2s_pre`. Pins GPIO6_A0..A4 and B0 muxed to i2s0.

So frames arrive at the SoC, but the codec puts out zeros.

## 3. MCLK detection off (stock value): still zero

Stock writes 0xfa = 0x3701 (MCLK detection off); mainline sets bit 11.

```
i2ctransfer -f -y 2 w3@0x1c 0xfa 0x37 0x01
tinycap ... -> all zero
```

## 4. Codec clocked from BCLK1 through PLL1: signal

During a running 5 s capture: PLL1 from BCLK1 (3.072 MHz) to 24.576 MHz, system clock from PLL1,
I2S pre-divider 2:

```
i2ctransfer -f -y 2 w3@0x1c 0x82 0x08 0x00   # PLL M bypass
i2ctransfer -f -y 2 w3@0x1c 0x81 0x0f 0x02   # N=30, K=2
i2ctransfer -f -y 2 w3@0x1c 0x64 0x12 0x00   # + PLL power
i2ctransfer -f -y 2 w3@0x1c 0x73 0x11 0x14   # pre-dividers /2
i2ctransfer -f -y 2 w3@0x1c 0x80 0x50 0x00   # sysclk = PLL1, PLL1 source = BCLK1
```

Per second of the capture: 0 s digital zero; 1 s switching transient; 2-4 s -41 to -47 dBFS on
both channels, 47,900 of 48,000 samples non-zero. The stock system measured -41.8 dBFS on the same
input at boost 4 (`2026-12-02-microphone-path.md`).

Conclusion: the codec has no usable MCLK on this board (whether the pin is unconnected or something
else is not known); BCLK through the codec's PLL works.

## 5. Fix

Kernel patch `0005-ASoC-rt5640-optional-system-clock-from-BCLK1.patch` and
`realtek,bclk1-pll-fs = <64>` on the codec node: AIF1 hw_params runs PLL1 from BCLK1 to 512 fs.
The capture route is set at boot by `hello-audio-route` (Android).

## 6. Verified from a boot of the patched kernel (2026-12-03 02:34 CET)

Kernel `#4 SMP PREEMPT Thu Dec 3 01:16:23 UTC 2026` (patches 0001-0005), started from eMMC through
our U-Boot; route set with the `tinymix` commands of section 1 plus `Stereo ADC1 Mux` = `ADC`,
`ADC Capture Switch` on and `ADC Capture Volume` 47, no register writes:

```
tinycap micD.wav -D 0 -d 0 -c 2 -r 48000 -b 16 -T 5
sec 0  -26.2 dBFS (start-up click, see below)
sec 1  -41.6 dBFS   peak 1943   47,890 of 48,000 samples non-zero
sec 2  -46.4 dBFS   peak  790
sec 3  -43.1 dBFS   peak 1610
sec 4  -47.2 dBFS   peak 1105
```

Both channels carry the same signal. The first 40 ms of every capture hold a click that reaches
full scale and settles by 50 ms (10 ms windows: -6, -22, -30, -38, -42, -45 dBFS); after that the
level matches the stock system's. Not yet addressed.

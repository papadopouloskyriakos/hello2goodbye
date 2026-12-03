# 2026-12-03: click at the start of every recording

Device: Android 17 from eMMC, kernel 6.18.60. Captures with `tinycap -D 0 -d 0 -c 2 -r 48000 -b 16`.

## Before

Every capture began with the same transient (left channel, minimum/maximum per 4 ms):

| Time | micJ | micK |
|---|---|---|
| 0-4 ms | -32768 / 10405 | -32768 / 8842 |
| 4-8 ms | -6683 / 17712 | -10573 / 17798 |
| 8-12 ms | 4290 / 16239 | 7588 / 18322 |
| 12-16 ms | -610 / 4368 | -16 / 7397 |
| 20-24 ms | -1914 / -1102 | -2108 / -1412 |
| 40-44 ms | -490 / 73 | -534 / 72 |
| 60-64 ms | -339 / 258 | -370 / 226 |

Full scale for the first 4 ms, an overshoot to +18000, then a DC offset decaying to zero by about
50 ms: the analog input stage settling after DAPM powers it for the stream. In a call it is a
click whenever an app opens the microphone.

## Change

Kernel patch 0006: with the device-tree flag `realtek,in2-capture-always-on` the codec driver
keeps LDO2, boost stage 2, both record mixers and both ADCs powered from probe on (the digital
filters and the I2S interface still follow the stream).

## After (boot of 2026-12-03 03:34 CET)

Two fresh 2 s captures, minimum/maximum per 8 ms over the first 80 ms:

```
micH1: -1827..1901 -1827..2747 -3422..3282 -2763..2643 -1880..1786 -2041..3151 -2643..2456 -2832..2631 -1925..2284 -2036..2300
micH2: -367..287 -419..259 -448..291 -372..222 -338..315 -407..279 -336..279 -389..301 -473..285 -492..285
```

No full-scale step and no DC tail; micH1 was taken while the room was louder (its remaining
1.5 s: -34.4 dBFS). An 8 s capture measured -48.5 to -49.4 dBFS in its quiet seconds, the same as
before the change. HDMI playback during a capture still runs at the right speed (4 s tone in
4078 ms). Not measured: the DAPM widget states themselves (debugfs is not reachable from the
adb shell on this build).

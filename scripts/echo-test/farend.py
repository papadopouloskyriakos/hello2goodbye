#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""farend.py <out.raw> [level dBFS, default -24] [48]: deterministic speech-like far-end test
signal, mono int16 raw, 16 kHz (or 48 kHz with the third argument, upsampled in the frequency
domain, as EchoProbe plays it).
Layout: 2 s silence, then 8 x (3 s talk + 2 s silence), 2 s tail = 44 s. Talk = syllables 80-300 ms,
gaps 40-160 ms; each syllable voiced (harmonics of 100-220 Hz with -6 dB/octave tilt and two formant
peaks) or unvoiced (speech-shaped noise). Active-speech RMS set to LEVEL dBFS (default -24)."""
import sys
import numpy as np

SR = 16000
LEVEL = float(sys.argv[2]) if len(sys.argv) > 2 else -24.0
rng = np.random.default_rng(20261205)


def syllable(n, voiced):
    t = np.arange(n) / SR
    if voiced:
        f0 = rng.uniform(100, 220) * (1 + 0.08 * np.sin(2 * np.pi * rng.uniform(1, 4) * t))
        ph = 2 * np.pi * np.cumsum(f0) / SR
        x = np.zeros(n)
        f1, f2 = rng.uniform(300, 900), rng.uniform(900, 2500)
        for k in range(1, 40):
            fk = k * f0.mean()
            if fk > 7000:
                break
            amp = (1 / k) * (1 + 3 * np.exp(-((fk - f1) / 150) ** 2) + 2 * np.exp(-((fk - f2) / 250) ** 2))
            x += amp * np.sin(k * ph)
    else:
        w = rng.standard_normal(n)
        spec = np.fft.rfft(w)
        f = np.fft.rfftfreq(n, 1 / SR)
        shape = np.where(f < 200, 0.1, 1.0) * np.where(f > 500, (500 / np.maximum(f, 1)) ** 0.5, 1.0)
        x = np.fft.irfft(spec * shape, n)
    env = np.sin(np.pi * np.arange(n) / n) ** 0.6
    return x * env


def talk(seconds):
    out = np.zeros(int(seconds * SR))
    i = 0
    while True:
        n = int(rng.uniform(0.08, 0.30) * SR)
        if i + n > len(out):
            break
        out[i:i + n] = syllable(n, rng.random() < 0.7)
        i += n + int(rng.uniform(0.04, 0.16) * SR)
    return out


parts = [np.zeros(2 * SR)]
for _ in range(8):
    parts += [talk(3.0), np.zeros(2 * SR)]
parts.append(np.zeros(2 * SR))
sig = np.concatenate(parts)
active = np.abs(sig) > 1e-6
rms = np.sqrt(np.mean(sig[active] ** 2))
sig *= 10 ** (LEVEL / 20) / rms
peak = 20 * np.log10(np.max(np.abs(sig)))
sys.stderr.write(f"far end: {len(sig) / SR:.1f} s, active RMS {LEVEL:.1f} dBFS, peak {peak:.1f} dBFS\n")
out16 = np.clip(np.round(sig * 32767), -32768, 32767)
if len(sys.argv) > 3 and sys.argv[3] == "48":
    X = np.fft.rfft(out16)
    out16 = np.clip(np.round(np.fft.irfft(np.r_[X, np.zeros(len(out16) * 3 // 2 + 1 - len(X))],
                                          len(out16) * 3) * 3), -32768, 32767)
open(sys.argv[1], "wb").write(out16.astype("<i2").tobytes())

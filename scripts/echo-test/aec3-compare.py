#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""aec3-compare.py <farend48.raw> <tag> [<tag> ...]: for each tag, raw capture data/ep-<tag>.rec.wav and the
canceller outputs out/<tag>.<mode>.raw; levels in the far end's talk segments (echo, after the canceller
residual echo) and pauses (noise), segments 2-8, aligned by cross-correlation."""
import sys
import numpy as np
SR = 48000
def db(x): return 20 * np.log10(max(float(x), 1e-9))
def rms(x): return float(np.sqrt(np.mean(x ** 2))) if len(x) else 0.0
far = np.frombuffer(open(sys.argv[1], "rb").read(), "<i2").astype(float) / 32768
for tag in sys.argv[2:]:
    cap = np.frombuffer(open(f"data/ep-{tag}.rec.wav", "rb").read()[44:], "<i2").astype(float) / 32768
    n = 1 << (len(cap) + len(far)).bit_length()
    c = np.abs(np.fft.irfft(np.fft.rfft(cap, n) * np.conj(np.fft.rfft(far, n)), n))
    lags = np.arange(int(0.2 * SR), int(1.2 * SR))
    D = int(lags[np.argmax(c[lags])])
    rows = {}
    for mode in ("raw", "aec", "call"):
        x = cap if mode == "raw" else np.frombuffer(open(f"out/{tag}.{mode}.raw", "rb").read(), "<i2").astype(float) / 32768
        t, q = [], []
        for k in range(1, 8):  # segments 2-8; segment 1 left out (TV fade-in, canceller start)
            s = D + (2 + 5 * k) * SR
            t.append(db(rms(x[s + SR // 10: s + 3 * SR])))
            q.append(db(rms(x[s + int(3.6 * SR): s + 5 * SR - SR // 10])))
        rows[mode] = (np.array(t), np.array(q))
    rt, rq = rows["raw"]
    print(f"== {tag}: echo lag in the recording {D / SR * 1000:.0f} ms (includes EchoProbe's 0.3 s start offset); raw: echo {np.mean(rt):.1f} dBFS, noise {np.mean(rq):.1f} dBFS")
    for mode in ("aec", "call"):
        t, q = rows[mode]
        print(f"   {mode:4s}: residual {np.mean(t):6.1f} dBFS (worst segment {np.max(t):6.1f}), noise {np.mean(q):6.1f} dBFS, "
              f"residual above noise {np.mean(t - q):5.1f} dB (worst {np.max(t - q):5.1f}), echo removed {np.mean(rt - t):5.1f} dB")

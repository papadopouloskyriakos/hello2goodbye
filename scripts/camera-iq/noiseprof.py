#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""noiseprof.py <raw files...>: temporal noise against signal per Bayer channel from raw RGGB10
frame stacks (1920x1080) as rawcap.sh writes them from the RK3288 ISP main path: 10-bit samples
MSB-aligned in big-endian 16-bit words. Prints only numbers.

Level changes between frames are removed per row (mains flicker reaches a rolling shutter as
moving horizontal bands): each frame's row is scaled to the stack's mean of that row. The variance
in a signal bin is the median of the pixel variances divided by the median of a chi-square
distribution with n-1 degrees of freedom over n-1, so pixels that moved barely count. At the end a
model var = a*g*(mu - 50) + b*g^2 + c is fitted over all files (g = analogue gain, 50 = black)."""
import re, sys
import numpy as np
W, H, BLACK = 1920, 1080, 50.0
CH = {"R": (0, 0), "Gr": (0, 1), "Gb": (1, 0), "B": (1, 1)}
pts = {k: [] for k in CH}
for path in sys.argv[1:]:
    m = re.search(r"_e(\d+)_g(\d+)", path)
    e, g = int(m.group(1)), int(m.group(2)) / 128.0
    le = np.fromfile(path, dtype="<u2")
    n = le.size // (W * H)
    le = le[: n * W * H].reshape(n, H, W)
    assert np.all(((le >> 8) & 0x3F) == 0), "not MSB-aligned big-endian"
    a = (((le.astype(np.int32) & 0xFF) << 2) | (le >> 14)).astype(np.float64)
    fmeans = a.mean(axis=(1, 2))
    CHI2MED = np.median(np.random.default_rng(1).chisquare(n - 1, 200000)) / (n - 1)
    print("%s: %d frames, exposure %d, gain %.2f, frame means %.1f..%.1f" % (
        path.rsplit("/", 1)[-1], n, e, g, fmeans.min(), fmeans.max()))
    for name, (y, x) in CH.items():
        c = a[:, y::2, x::2]
        rm = c.mean(axis=2)
        c = c * (rm.mean(axis=0)[None, :] / rm)[:, :, None]
        mu = c.mean(axis=0).ravel()
        var = c.var(axis=0, ddof=1).ravel()
        ok = (mu < 1000) & (c.max(axis=0).ravel() < 1023)
        mu, var = mu[ok], var[ok]
        edges = np.unique(np.quantile(mu, np.linspace(0, 1, 11)))
        rows = []
        for lo, hi in zip(edges[:-1], edges[1:]):
            s = (mu >= lo) & (mu < hi)
            if s.sum() < 2000:
                continue
            v = np.median(var[s]) / CHI2MED
            rows.append("%.0f:%.1f" % (mu[s].mean(), v))
            pts[name].append((g, mu[s].mean(), v))
        print("  %-2s mean:var %s" % (name, " ".join(rows)))
print("fit var = a*g*(mu-%d) + b*g^2 + c" % BLACK)
for name, p in pts.items():
    p = np.array(p)
    g, mu, v = p[:, 0], p[:, 1], p[:, 2]
    A = np.stack([g * (mu - BLACK), g * g, np.ones_like(g)], axis=1)
    coef, *_ = np.linalg.lstsq(A / v[:, None], np.ones_like(v), rcond=None)  # relative error
    rel = (A @ coef) / v - 1
    print("  %-2s a %.4f  b %.4f  c %.4f  (rel. error rms %.1f%%, max %.1f%%)" % (
        name, *coef, 100 * np.sqrt(np.mean(rel ** 2)), 100 * np.abs(rel).max()))

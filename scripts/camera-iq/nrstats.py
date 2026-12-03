#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""nrstats.py <ref.nv12> <file.nv12>...: noise and detail of NV12 1920x1080 frame stacks of a
static scene. Prints numbers only.
  noise: per-pixel temporal standard deviation of Y, Cb, Cr; median over flat areas
  detail: gradient energy of the stack mean in textured areas, relative to the reference
  motion: share of flat pixels whose temporal std exceeds 5x the median (a moving person/screen)
Flat and textured areas are defined once, from the reference's mean image."""
import sys
import numpy as np
W, H = 1920, 1080
def load(p):
    a = np.fromfile(p, dtype=np.uint8)
    n = a.size // (W * H * 3 // 2)
    a = a[: n * W * H * 3 // 2].reshape(n, W * H * 3 // 2)
    y = a[:, : W * H].reshape(n, H, W).astype(np.float32)
    uv = a[:, W * H:].reshape(n, H // 2, W // 2, 2).astype(np.float32)
    return y, uv[..., 0], uv[..., 1]
def grad(m):
    gx = np.zeros_like(m); gy = np.zeros_like(m)
    gx[:, 1:-1] = m[:, 2:] - m[:, :-2]; gy[1:-1, :] = m[2:, :] - m[:-2, :]
    return np.hypot(gx, gy)
ry, ru, rv = load(sys.argv[1])
rm = ry.mean(0); g = grad(rm)
ok = (rm > 30) & (rm < 220)
ok[:8] = ok[-8:] = False; ok[:, :8] = ok[:, -8:] = False
flat = ok & (g < np.quantile(g[ok], 0.3))
tex = ok & (g > np.quantile(g[ok], 0.8))
flat_c = flat[::2, ::2]
ref_detail = None
print("flat %.1f%% textured %.1f%% of the frame" % (100 * flat.mean(), 100 * tex.mean()))
for p in sys.argv[1:]:
    y, u, v = load(p)
    sy, su, sv = y.std(0, ddof=1), u.std(0, ddof=1), v.std(0, ddof=1)
    ny, nu, nv = np.median(sy[flat]), np.median(su[flat_c]), np.median(sv[flat_c])
    motion = np.mean(sy[flat] > 5 * ny)
    detail = grad(y.mean(0))[tex].mean()
    if ref_detail is None:
        ref_detail = detail
    print("%-22s n %2d  Y mean %5.1f  noise Y %.2f Cb %.2f Cr %.2f  detail %.3f  motion %.2f%%" % (
        p.rsplit("/", 1)[-1], y.shape[0], y.mean(), ny, nu, nv, detail / ref_detail, 100 * motion))

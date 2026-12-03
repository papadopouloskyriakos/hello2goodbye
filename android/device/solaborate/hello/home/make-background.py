#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Make the home screen background from the project banner (docs/img/banner.png).

The banner is 2:1, the TV 16:9. A centred crop would cut into the wordmark at the left edge, so
the 16:9 area is taken from the left and the strip given up is on the right (orange glow only).
Output: res/drawable-nodpi/home_background.jpg, 1920x1080, the TV's resolution.

Usage: make-background.py <banner.png> <output.jpg>   (needs Pillow)
"""
import sys

from PIL import Image

src, dst = sys.argv[1], sys.argv[2]
banner = Image.open(src).convert("RGB")
w, h = banner.size
crop_w = round(h * 16 / 9)
if crop_w > w:
    sys.exit(f"banner {w}x{h} is narrower than 16:9")
banner.crop((0, 0, crop_w, h)).resize((1920, 1080), Image.LANCZOS).save(
    dst, "JPEG", quality=88, optimize=True, progressive=False)
print(f"{dst}: from {w}x{h}, crop {crop_w}x{h} at the left, 1920x1080")

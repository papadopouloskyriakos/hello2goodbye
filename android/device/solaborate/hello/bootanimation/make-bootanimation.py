#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""
Build the hello2goodbye boot animation (bootanimation.zip, format in AOSP
frameworks/base/cmds/bootanimation/FORMAT.md) and a still wordmark PNG.

The wordmark "hello2goodbye" is set in Roboto (AOSP external/roboto-fonts, Apache-2.0):
"hello" near-white, "2" in the accent colour, "goodbye" soft grey, on black.
part0 plays once: the wordmark fades in. part1 loops until Android has booted: a thin accent
line sweeps under the wordmark.

Usage: make-bootanimation.py <Roboto-Regular.ttf (variable)> <output dir>
Needs: Python 3 with Pillow.
"""
import io
import math
import os
import sys
import zipfile

from PIL import Image, ImageDraw, ImageFont

W, H, FPS = 1280, 360, 30
BG = (0, 0, 0)
WHITE = (245, 245, 245)
ACCENT = (255, 138, 61)
GREY = (154, 160, 166)
SIZE = 132


def font(path, weight):
    f = ImageFont.truetype(path, SIZE)
    f.set_variation_by_axes([weight, 100, 0])
    return f


def layout(fonts):
    parts = [("hello", fonts["text"], WHITE), ("2", fonts["two"], ACCENT), ("goodbye", fonts["text"], GREY)]
    widths = [f.getlength(t) for t, f, _ in parts]
    total = sum(widths)
    x = (W - total) / 2
    out = []
    for (t, f, c), w in zip(parts, widths):
        out.append((x, t, f, c))
        x += w
    return out, (W - total) / 2, total


def wordmark(fonts, alpha=1.0, dy=0.0):
    img = Image.new("RGB", (W, H), BG)
    d = ImageDraw.Draw(img)
    items, _, _ = layout(fonts)
    ascent, descent = fonts["text"].getmetrics()
    y = (H - (ascent + descent)) / 2 - 24 + dy
    for x, t, f, c in items:
        col = tuple(int(BG[i] + (c[i] - BG[i]) * alpha) for i in range(3))
        d.text((x, y), t, font=f, fill=col)
    return img


def sweep(fonts, phase):
    img = wordmark(fonts)
    d = ImageDraw.Draw(img)
    _, x0, total = layout(fonts)
    y = H - 92
    d.rectangle([x0, y, x0 + total, y + 3], fill=(28, 28, 28))
    seg = total * 0.22
    c = x0 - seg + (total + seg) * phase
    for i in range(int(seg)):
        x = c + i
        if x0 <= x <= x0 + total:
            k = math.sin(math.pi * i / seg)
            col = tuple(int(28 + (ACCENT[j] - 28) * k) for j in range(3))
            d.line([(x, y), (x, y + 3)], fill=col)
    return img


def png(img):
    b = io.BytesIO()
    img.save(b, format="PNG", optimize=True)
    return b.getvalue()


def main():
    ttf, out = sys.argv[1], sys.argv[2]
    os.makedirs(out, exist_ok=True)
    fonts = {"text": font(ttf, 500), "two": font(ttf, 700)}
    frames0 = []
    for i in range(24):
        t = (i + 1) / 24
        e = 1 - (1 - t) ** 3
        frames0.append(png(wordmark(fonts, alpha=e, dy=10 * (1 - e))))
    frames1 = [png(sweep(fonts, i / 45)) for i in range(45)]
    desc = "%d %d %d\nc 1 6 part0 0 #000000\np 0 0 part1 0 #000000\n" % (W, H, FPS)
    zpath = os.path.join(out, "bootanimation.zip")
    with zipfile.ZipFile(zpath, "w", zipfile.ZIP_STORED) as z:
        z.writestr("desc.txt", desc)
        for i, f in enumerate(frames0):
            z.writestr("part0/%03d.png" % i, f)
        for i, f in enumerate(frames1):
            z.writestr("part1/%03d.png" % i, f)
    wordmark(fonts).save(os.path.join(out, "hello2goodbye-wordmark.png"), optimize=True)
    print(zpath, os.path.getsize(zpath), "bytes,", len(frames0) + len(frames1), "frames")


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""
Turn a PNG into the kernel's boot logo source: an ASCII PPM ("P3") with at most 224 colours, the
format drivers/video/logo/pnmtologo reads for LOGO_LINUX_CLUT224 (it rejects binary PPM, and the
first 32 of the 256 palette entries belong to the console).

Used by build-test-kernel.sh --android with docs/brand/hello2goodbye-wordmark.png (the still frame
of the boot animation, 1280x360), so the kernel logo and the boot animation sit in the same place
when both are centred on a 1920x1080 screen.

Colours are reduced by dropping low bits per channel until at most 224 remain; each reduced colour
is the mean of the colours it replaces. Only 8-bit, non-interlaced RGB or RGBA PNGs are read
(alpha is ignored). Standard library only.

Usage: make-logo-ppm.py <input.png> <output.ppm>
"""
import struct
import sys
import zlib

MAX_COLOURS = 224


def read_png(path):
    with open(path, "rb") as f:
        data = f.read()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        sys.exit(f"{path}: not a PNG")
    pos, idat, hdr = 8, [], None
    while pos < len(data):
        length, kind = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + length]
        if kind == b"IHDR":
            hdr = struct.unpack(">IIBBBBB", body)
        elif kind == b"IDAT":
            idat.append(body)
        elif kind == b"IEND":
            break
        pos += 12 + length
    width, height, depth, ctype, _, _, interlace = hdr
    if depth != 8 or ctype not in (2, 6) or interlace:
        sys.exit(f"{path}: only 8-bit non-interlaced RGB/RGBA is supported")
    bpp = 3 if ctype == 2 else 4
    raw = zlib.decompress(b"".join(idat))
    stride = width * bpp
    prev = bytearray(stride)
    pixels = []
    for y in range(height):
        start = y * (stride + 1)
        ftype, line = raw[start], bytearray(raw[start + 1:start + 1 + stride])
        for i in range(stride):
            a = line[i - bpp] if i >= bpp else 0
            b = prev[i]
            c = prev[i - bpp] if i >= bpp else 0
            if ftype == 1:
                line[i] = (line[i] + a) & 0xFF
            elif ftype == 2:
                line[i] = (line[i] + b) & 0xFF
            elif ftype == 3:
                line[i] = (line[i] + (a + b) // 2) & 0xFF
            elif ftype == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                pred = a if pa <= pb and pa <= pc else (b if pb <= pc else c)
                line[i] = (line[i] + pred) & 0xFF
            elif ftype != 0:
                sys.exit(f"{path}: bad filter type {ftype}")
        pixels.extend(tuple(line[x * bpp:x * bpp + 3]) for x in range(width))
        prev = line
    return width, height, pixels


def reduce_colours(pixels):
    counts = {}
    for p in pixels:
        counts[p] = counts.get(p, 0) + 1
    for shift in range(8):
        buckets = {}
        for c, n in counts.items():
            key = (c[0] >> shift, c[1] >> shift, c[2] >> shift)
            s = buckets.setdefault(key, [0, 0, 0, 0])
            s[0] += c[0] * n
            s[1] += c[1] * n
            s[2] += c[2] * n
            s[3] += n
        if len(buckets) <= MAX_COLOURS:
            break
    mean = {k: tuple(round(v / s[3]) for v in s[:3]) for k, s in buckets.items()}
    mapping = {c: mean[(c[0] >> shift, c[1] >> shift, c[2] >> shift)] for c in counts}
    return [mapping[p] for p in pixels], len(counts), len(buckets)


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__.strip().splitlines()[-1])
    width, height, pixels = read_png(sys.argv[1])
    pixels, before, after = reduce_colours(pixels)
    with open(sys.argv[2], "w") as out:
        out.write(f"P3\n# {sys.argv[1].rsplit('/', 1)[-1]}\n{width} {height}\n255\n")
        for y in range(height):
            row = pixels[y * width:(y + 1) * width]
            out.write(" ".join(f"{r} {g} {b}" for r, g, b in row))
            out.write("\n")
    print(f"{sys.argv[2]}: {width}x{height}, {before} colours reduced to {after}")


if __name__ == "__main__":
    main()

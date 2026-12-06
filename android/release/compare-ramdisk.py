#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Compare two gzip'd cpio (newc) ramdisks entry by entry: name, mode, owner, content.

Usage: compare-ramdisk.py <build ramdisk.img> <signed ramdisk> [allowed differing entry ...]

Exits non-zero when an entry is only in one, or differs and is not in the allowed list.
"""
import gzip
import sys


def entries(path):
    data = gzip.open(path).read()
    out = {}
    pos = 0
    while True:
        h = data[pos:pos + 110]
        if h[:6] not in (b'070701', b'070702'):
            sys.exit('%s: no cpio header at %d' % (path, pos))
        f = [int(h[6 + 8 * i:14 + 8 * i], 16) for i in range(13)]
        mode, uid, gid, size, namesize = f[1], f[2], f[3], f[6], f[11]
        name = data[pos + 110:pos + 110 + namesize - 1].decode()
        pos = (pos + 110 + namesize + 3) & ~3
        body = data[pos:pos + size]
        pos = (pos + size + 3) & ~3
        if name == 'TRAILER!!!':
            return out
        out[name] = (mode, uid, gid, body)


a, b = entries(sys.argv[1]), entries(sys.argv[2])
allowed = set(sys.argv[3:])
bad = []
for n in sorted(set(a) | set(b)):
    if n not in a or n not in b:
        bad.append('%s: only in %s' % (n, 'the signed one' if n in b else 'the build'))
    elif a[n] != b[n]:
        what = 'content' if a[n][3] != b[n][3] else 'mode/owner'
        (print if n in allowed and what == 'content' else bad.append)('%s: %s differs' % (n, what))
print('%d entries in both' % len(set(a) & set(b)))
if bad:
    sys.exit('ramdisks differ:\n' + '\n'.join(bad))

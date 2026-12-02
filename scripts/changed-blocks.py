#!/usr/bin/env python3
"""List the 4 KiB blocks that differ between two images of the same size.

Usage: changed-blocks.py <original.img> <modified.img>
Prints one block number per line. Used to write only the changed blocks of
an edited partition back to the device.
"""
import sys

BS = 4096
a = open(sys.argv[1], "rb")
b = open(sys.argv[2], "rb")
n = 0
while True:
    x = a.read(BS * 256)
    y = b.read(BS * 256)
    if not x and not y:
        break
    if len(x) != len(y):
        sys.exit("images differ in size")
    if x != y:
        for i in range(0, len(x), BS):
            if x[i:i + BS] != y[i:i + BS]:
                print(n + i // BS)
    n += len(x) // BS

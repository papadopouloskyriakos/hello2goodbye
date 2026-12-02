#!/usr/bin/env python3
"""Replace the kernel inside an Android boot image (header version 0), keeping
everything else: ramdisk, second stage, load addresses, name and command line.

The stock HELLO boot partition is such an image; its "second stage" holds the
Rockchip resource blob that the stock loader wants to find. This tool makes a
test image that the stock loader will start with a different kernel.

Usage:
    repack-bootimg.py info   <boot.img>
    repack-bootimg.py repack <stock-boot.img> <new-kernel> <out.img> [--max-size BYTES]
"""
import hashlib
import struct
import sys

MAGIC = b"ANDROID!"
FMT = "<8s10I16s512s32s"  # magic, 10 words, name, cmdline, id


def pad(n, page):
    return (n + page - 1) // page * page


def read(path):
    d = open(path, "rb").read()
    if d[:8] != MAGIC:
        sys.exit(f"{path}: not an Android boot image")
    (_, ksz, kaddr, rsz, raddr, ssz, saddr, tags, page, w8, w9,
     name, cmdline, ident) = struct.unpack_from(FMT, d, 0)
    off = page
    kernel = d[off:off + ksz]
    off += pad(ksz, page)
    ramdisk = d[off:off + rsz]
    off += pad(rsz, page)
    second = d[off:off + ssz]
    return dict(kaddr=kaddr, raddr=raddr, saddr=saddr, tags=tags, page=page,
                w8=w8, w9=w9, name=name, cmdline=cmdline, ident=ident,
                kernel=kernel, ramdisk=ramdisk, second=second,
                header=d[:page])


def hash_parts(b, kernel):
    """The sequence the Rockchip boot image tools hash. Verified against the
    stock HELLO boot and recovery images: SHA-1 of this sequence is the id
    field, SHA-256 of it sits at header offset 0x270."""
    u32 = lambda v: struct.pack("<I", v)
    return (kernel, u32(len(kernel)), b["ramdisk"], u32(len(b["ramdisk"])),
            b["second"], u32(len(b["second"])), u32(b["tags"]), u32(b["page"]),
            struct.pack("<II", b["w8"], b["w9"]), b["name"], b["cmdline"])


def digest(algo, parts):
    h = hashlib.new(algo)
    for part in parts:
        h.update(part)
    return h.digest()


SHA256_OFFSET = 0x270


def info(path):
    b = read(path)
    print(f"page size      {b['page']}")
    print(f"kernel         {len(b['kernel'])} bytes at 0x{b['kaddr']:08x}")
    print(f"ramdisk        {len(b['ramdisk'])} bytes at 0x{b['raddr']:08x}")
    print(f"second         {len(b['second'])} bytes at 0x{b['saddr']:08x}")
    print(f"tags           0x{b['tags']:08x}")
    print(f"words 8, 9     0x{b['w8']:08x} 0x{b['w9']:08x}")
    print(f"name           {b['name'].rstrip(bytes(1))!r}")
    print(f"cmdline        {b['cmdline'].rstrip(bytes(1))!r}")
    parts = hash_parts(b, b["kernel"])
    stored = b["ident"][:20]
    print(f"id (sha1)      {stored.hex()} ({'ok' if stored == digest('sha1', parts) else 'MISMATCH'})")
    stored256 = b["header"][SHA256_OFFSET:SHA256_OFFSET + 32]
    print(f"sha256 @0x270  {stored256.hex()} ({'ok' if stored256 == digest('sha256', parts) else 'MISMATCH'})")
    print(f"kernel magic   {'zImage' if b['kernel'][0x24:0x28] == bytes.fromhex('18286f01') else 'not a zImage'}")
    print(f"second magic   {b['second'][:4]!r}")


def repack(stock, new_kernel, out, max_size=None):
    b = read(stock)
    kernel = open(new_kernel, "rb").read()
    if kernel[0x24:0x28] != bytes.fromhex("18286f01"):
        sys.exit("new kernel is not an ARM zImage")
    page = b["page"]
    parts = hash_parts(b, kernel)
    ident = digest("sha1", parts).ljust(32, bytes(1))
    header = bytearray(b["header"])
    struct.pack_into(FMT, header, 0, MAGIC, len(kernel), b["kaddr"],
                     len(b["ramdisk"]), b["raddr"], len(b["second"]), b["saddr"],
                     b["tags"], page, b["w8"], b["w9"], b["name"], b["cmdline"], ident)
    header[SHA256_OFFSET:SHA256_OFFSET + 32] = digest("sha256", parts)
    img = bytes(header)
    for part in (kernel, b["ramdisk"], b["second"]):
        img += part + bytes(pad(len(part), page) - len(part))
    if max_size and len(img) > max_size:
        sys.exit(f"image is {len(img)} bytes, larger than the partition ({max_size})")
    open(out, "wb").write(img)
    print(f"wrote {out}: {len(img)} bytes, kernel {len(kernel)} bytes")


if __name__ == "__main__":
    a = sys.argv
    if len(a) == 3 and a[1] == "info":
        info(a[2])
    elif len(a) >= 5 and a[1] == "repack":
        ms = int(a[a.index("--max-size") + 1], 0) if "--max-size" in a else None
        repack(a[2], a[3], a[4], ms)
    else:
        sys.exit(__doc__)

#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Image work for the hello2goodbye release installer (install.sh). Runs on the installing PC.

The release images contain nothing that may not be redistributed. This tool adds, on the PC that
installs them, the files that belong to the HELLO's makers (Wi-Fi and Bluetooth firmware, the Wi-Fi
calibration, the camera module's calibration), taken from the unit's own system, and optionally
Google's apps from a MindTheGapps zip the user downloaded. Files get the owner, mode and SELinux
label a full build gives them.

  layout <disk or image>                       "stock", "hello2goodbye" or "unknown"
  stock-files <disk or image> <out dir>        manufacturer files from the stock system (Rockchip
                                               parameter table, partition "system")
  installed-files <vendor partition> <out dir> the same files from an installed hello2goodbye
  prepare <work dir> <files dir> [--gapps ZIP] [--adb-key FILE]
                                               add them to vendor.img, ramdisk.img (and Google apps
                                               to product.img and system_ext.img; an adb key)
Needs: python3, debugfs and e2fsck (e2fsprogs 1.44 or newer).
"""
import argparse
import gzip
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import zipfile
from itertools import count

SECTOR = 512
PARAM_SECTOR = 8192  # stock: Rockchip parameter block; its partition offsets count from here
HERE = os.path.dirname(os.path.abspath(__file__))

# The manufacturer files: name in the HELLO's system -> where the stock system and an installed
# hello2goodbye keep them (android/extract-files.sh does the same for a build).
FIRMWARE = {
    'brcmfmac4356-sdio.bin': ('/etc/firmware/fw_bcm4356a2_ag.bin', '/firmware/brcm/brcmfmac4356-sdio.bin'),
    'brcmfmac4356-sdio.txt': ('/etc/firmware/nvram_ap6356.txt', '/firmware/brcm/brcmfmac4356-sdio.txt'),
    'BCM4356A2.hcd': ('/vendor/firmware/bcm4356a2.hcd', '/firmware/brcm/BCM4356A2.hcd'),
}
CAMERA_XML = '/etc/IMX317.xml'
TUNING = 'hello-camera-tuning.txt'

# Google apps: the same set as a build with device/solaborate/hello/gapps.mk (Google Play
# services, Services Framework, Play Store, calendar and contacts sync, partner setup), as paths
# in MindTheGapps' zip
GAPPS = [
    'system/product/apex/com.google.android.gmssystem.prodvic.apex',
    'system/product/app/GoogleCalendarSyncAdapter/GoogleCalendarSyncAdapter.apk',
    'system/product/app/GoogleContactsSyncAdapter/GoogleContactsSyncAdapter.apk',
    'system/product/priv-app/GooglePartnerSetup/GooglePartnerSetup.apk',
    'system/product/priv-app/Phonesky/Phonesky.apk',
    'system/product/etc/default-permissions/default-permissions-google.xml',
    'system/product/etc/default-permissions/default-permissions-mtg.xml',
    'system/product/etc/init/gapps.rc',
    'system/product/etc/permissions/privapp-permissions-google-product.xml',
    'system/product/etc/permissions/privapp-permissions-mtg.xml',
    'system/product/etc/security/fsverity/gms_fsverity_cert.der',
    'system/product/etc/sysconfig/allowed_apex_com.google.android.gmssystem.xml',
    'system/product/etc/sysconfig/google-hiddenapi-package-allowlist.xml',
    'system/product/etc/sysconfig/google.xml',
    'system/product/etc/sysconfig/sysconfig-mtg.xml',
    'system/product/overlay/GmsOverlay.apk',
    'system/product/overlay/GmsSettingsOverlay.apk',
    'system/product/overlay/GmsSettingsProviderOverlay.apk',
    'system/system_ext/priv-app/GoogleServicesFramework/GoogleServicesFramework.apk',
    'system/system_ext/etc/permissions/privapp-permissions-google-system_ext.xml',
]
VENDOR_FILE = 'u:object_r:vendor_file:s0'
VENDOR_CONFIGS = 'u:object_r:vendor_configs_file:s0'
SYSTEM_FILE = 'u:object_r:system_file:s0'
LABELS = count()  # names of the files debugfs reads labels from, unique per run


def die(msg):
    sys.exit('hello-release-tool: ' + msg)


def read_at(path, sector, count):
    with open(path, 'rb') as f:
        f.seek(sector * SECTOR)
        return f.read(count * SECTOR)


# ---------------------------------------------------------------- disk layouts

def gpt_names(path):
    hdr = read_at(path, 1, 1)
    if hdr[:8] != b'EFI PART':
        return None
    lba, count, size = struct.unpack_from('<QII', hdr, 72)
    raw = read_at(path, lba, (count * size + SECTOR - 1) // SECTOR)
    names = {}
    for i in range(count):
        e = raw[i * size:(i + 1) * size]
        if e[:16] == bytes(16):
            continue
        first, last = struct.unpack_from('<QQ', e, 32)
        names[e[56:128].decode('utf-16-le').rstrip('\0')] = (first, last - first + 1)
    return names


def stock_partitions(path):
    """Partitions of a stock HELLO eMMC from its Rockchip parameter block: name -> (start, size)
    in 512-byte sectors of the whole eMMC."""
    blk = read_at(path, PARAM_SECTOR, 8)
    if blk[:4] != b'PARM':
        return None
    (length,) = struct.unpack_from('<I', blk, 4)
    if length + 8 > len(blk):
        if length > 64 * 1024:
            return None
        blk = read_at(path, PARAM_SECTOR, (length + 8 + SECTOR - 1) // SECTOR)
    text = blk[8:8 + length].decode('ascii', 'replace')
    for word in text.split():
        if word.startswith('mtdparts='):
            spec = word.split(':', 1)[1]
            break
    else:
        return None
    parts = {}
    for item in spec.split(','):
        size, rest = item.split('@')
        offset, name = rest.rstrip(')').split('(')
        parts[name] = (PARAM_SECTOR + int(offset, 16), None if size == '-' else int(size, 16))
    return parts


def layout(path):
    names = gpt_names(path)
    if names is not None:
        want = {'boot', 'system', 'system_ext', 'product', 'vendor', 'metadata', 'userdata'}
        return 'hello2goodbye' if want <= set(names) else 'unknown'
    return 'stock' if stock_partitions(path) else 'unknown'


# ---------------------------------------------------------------- ext4 with debugfs

def debugfs(img, cmds, write=False):
    p = subprocess.run(['debugfs'] + (['-w'] if write else []) + ['-f', '-', img],
                       input='\n'.join(cmds) + '\n', text=True, capture_output=True)
    errors = [l for l in p.stderr.splitlines() if l.strip() and not l.startswith('debugfs ')]
    if p.returncode or errors:
        die('debugfs on %s: %s' % (img, '; '.join(errors[:5]) or 'exit %d' % p.returncode))
    return p.stdout


def exists(img, path):
    p = subprocess.run(['debugfs', '-R', 'stat "%s"' % path, img], capture_output=True, text=True)
    return 'Inode:' in p.stdout


def dump(img, path, dst):
    debugfs(img, ['dump "%s" "%s"' % (path, dst)])
    if not os.path.getsize(dst):
        die('%s: %s is missing or empty' % (img, path))


def unshare(img):
    # Android builds share identical blocks between files (ext4 feature shared_blocks), which makes
    # an image read-only for every tool; e2fsck copies them apart (upstream e2fsprogs since 1.44).
    r = subprocess.run(['e2fsck', '-fy', '-E', 'unshare_blocks', img], capture_output=True, text=True)
    if r.returncode > 1:
        die('e2fsck could not prepare %s:\n%s' % (img, r.stdout + r.stderr))


def check(img):
    r = subprocess.run(['e2fsck', '-fn', img], capture_output=True, text=True)
    if r.returncode:
        die('%s fails its check after the changes:\n%s' % (img, r.stdout + r.stderr))


class Ext4Edit:
    """Collects debugfs commands that add files with owner, mode and SELinux label."""

    def __init__(self, img, tmp):
        self.img, self.tmp, self.cmds, self.dirs = img, tmp, [], set()

    def _label(self, label):
        f = os.path.join(self.tmp, 'label-%d' % next(LABELS))
        with open(f, 'wb') as out:
            out.write(label.encode() + b'\0')  # stored with its NUL, as the build does
        return f

    def mkdirs(self, path, gid, label):
        parts = path.strip('/').split('/')
        for i in range(len(parts)):
            d = '/' + '/'.join(parts[:i + 1])
            if d in self.dirs or exists(self.img, d):
                continue
            parent = os.path.dirname(d)
            self.cmds += ['cd "%s"' % parent, 'mkdir "%s"' % parts[i],
                          'sif "%s" mode 040755' % parts[i], 'sif "%s" uid 0' % parts[i],
                          'sif "%s" gid %d' % (parts[i], gid),
                          'ea_set -f "%s" "%s" security.selinux' % (self._label(label), parts[i])]
            self.dirs.add(d)

    def put(self, src, path, label, mode=0o644, dir_gid=0, dir_label=None):
        parent, name = os.path.split(path)
        self.mkdirs(parent, dir_gid, dir_label or label)
        if exists(self.img, path):
            self.cmds += ['cd "%s"' % parent, 'rm "%s"' % name]
        self.cmds += ['cd "%s"' % parent, 'write "%s" "%s"' % (src, name),
                      'sif "%s" mode 0%o' % (name, 0o100000 | mode), 'sif "%s" uid 0' % name,
                      'sif "%s" gid 0' % name,
                      'ea_set -f "%s" "%s" security.selinux' % (self._label(label), name)]

    def commit(self):
        if self.cmds:
            unshare(self.img)
            debugfs(self.img, self.cmds, write=True)
            check(self.img)


# ---------------------------------------------------------------- ramdisk (gzip'd newc cpio)

def cpio_entries(data):
    out, pos = [], 0
    while True:
        if data[pos:pos + 6] != b'070701':
            die('ramdisk.img: not a newc cpio archive at byte %d' % pos)
        f = [int(data[pos + 6 + 8 * i:pos + 14 + 8 * i], 16) for i in range(13)]
        namesize, filesize = f[11], f[6]
        name = data[pos + 110:pos + 110 + namesize - 1].decode()
        start = (pos + 110 + namesize + 3) & ~3
        end = (start + filesize + 3) & ~3
        if name == 'TRAILER!!!':
            return out
        out.append((name, f, data[start:start + filesize]))
        pos = end


def cpio_record(name, mode, body, ino):
    nm = name.encode() + b'\0'
    hdr = b'070701' + b''.join(b'%08X' % v for v in (
        ino, mode, 0, 0, 2 if mode & 0o040000 else 1, 0, len(body), 0, 0, 0, 0, len(nm), 0))
    rec = hdr + nm
    rec += b'\0' * (-len(rec) % 4)
    rec += body + b'\0' * (-len(body) % 4)
    return rec


def ramdisk_add(path, files):
    """Add files (path in the ramdisk -> local file) to a gzip'd newc ramdisk, with their parent
    directories; mode 0644, directories 0755, owner root."""
    with gzip.open(path, 'rb') as f:
        entries = cpio_entries(f.read())
    names = {e[0] for e in entries}
    ino = max(e[1][0] for e in entries) + 1
    add = []
    for target in sorted(files):
        parts = target.split('/')
        for i in range(1, len(parts)):
            d = '/'.join(parts[:i])
            if d not in names:
                add.append((d, 0o040755, b''))
                names.add(d)
        with open(files[target], 'rb') as src:
            add.append((target, 0o100644, src.read()))
        names.add(target)
    entries = [e for e in entries if e[0] not in files]
    blob = b''
    for name, f, body in entries:
        blob += _keep(name, f, body)
    for name, mode, body in add:
        blob += cpio_record(name, mode, body, ino)
        ino += 1
    blob += cpio_record('TRAILER!!!', 0, b'', 0)
    blob += b'\0' * (-len(blob) % 512)
    with gzip.GzipFile(path + '.new', 'wb', compresslevel=9, mtime=0) as f:
        f.write(blob)
    os.replace(path + '.new', path)


def _keep(name, f, body):
    # re-emit an existing entry with its own header fields
    nm = name.encode() + b'\0'
    f = list(f)
    f[11] = len(nm)
    f[6] = len(body)
    rec = b'070701' + b''.join(b'%08X' % v for v in f) + nm
    rec += b'\0' * (-len(rec) % 4)
    return rec + body + b'\0' * (-len(body) % 4)


# ---------------------------------------------------------------- commands

def cmd_layout(a):
    print(layout(a.disk))


def cmd_stock_files(a):
    parts = stock_partitions(a.disk)
    if not parts or 'system' not in parts:
        die('%s has no stock parameter table with a system partition' % a.disk)
    start, size = parts['system']
    os.makedirs(a.out, exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        img = os.path.join(tmp, 'system.img')
        with open(a.disk, 'rb') as src, open(img, 'wb') as dst:
            src.seek(start * SECTOR)
            left = size * SECTOR
            while left:
                chunk = src.read(min(left, 4 << 20))
                if not chunk:
                    die('%s ends inside the system partition' % a.disk)
                dst.write(chunk)
                left -= len(chunk)
        if read_at(img, 2, 1)[56:58] != b'\x53\xef':
            die('the stock system partition is not an ext4 file system')
        for name, (stock, _) in FIRMWARE.items():
            dump(img, stock, os.path.join(a.out, name))
        xml = os.path.join(tmp, 'IMX317.xml')
        dump(img, CAMERA_XML, xml)
        subprocess.run([sys.executable, os.path.join(HERE, 'make-camera-tuning.py'), xml,
                        os.path.join(a.out, TUNING)], check=True)
    print('manufacturer files from the stock system in %s' % a.out)


def cmd_installed_files(a):
    os.makedirs(a.out, exist_ok=True)
    for name, (_, installed) in FIRMWARE.items():
        dump(a.vendor, installed, os.path.join(a.out, name))
    dump(a.vendor, '/etc/' + TUNING, os.path.join(a.out, TUNING))
    print('manufacturer files from the installed system in %s' % a.out)


def cmd_prepare(a):
    w, files = a.work, a.files
    for name in list(FIRMWARE) + [TUNING]:
        if not os.path.getsize(os.path.join(files, name)):
            die('%s/%s is missing' % (files, name))
    with tempfile.TemporaryDirectory() as tmp:
        vendor = Ext4Edit(os.path.join(w, 'vendor.img'), tmp)
        for name in FIRMWARE:
            vendor.put(os.path.join(files, name), '/firmware/brcm/' + name, VENDOR_FILE,
                       dir_gid=2000)
        vendor.put(os.path.join(files, TUNING), '/etc/' + TUNING, VENDOR_CONFIGS, dir_gid=2000)
        product = Ext4Edit(os.path.join(w, 'product.img'), tmp)
        system_ext = Ext4Edit(os.path.join(w, 'system_ext.img'), tmp)
        if a.gapps:
            z = zipfile.ZipFile(a.gapps)
            info = dict(l.split('=', 1) for l in z.read('build.prop').decode().split() if '=' in l)
            if info.get('arch') != 'arm' or not info.get('version_nice', '').startswith('17.'):
                die('%s is not MindTheGapps for Android 17 ARM (32-bit)' % a.gapps)
            for entry in GAPPS:
                src = os.path.join(tmp, 'gapps', entry)
                os.makedirs(os.path.dirname(src), exist_ok=True)
                with z.open(entry) as i, open(src, 'wb') as o:
                    shutil.copyfileobj(i, o)
                _, part, rest = entry.split('/', 2)
                (product if part == 'product' else system_ext).put(src, '/' + rest, SYSTEM_FILE)
            product.put(os.path.join(HERE, 'files', 'default-permissions-hello2goodbye-gapps.xml'),
                        '/etc/default-permissions/default-permissions-hello2goodbye-gapps.xml',
                        SYSTEM_FILE)
            vendor.put(os.path.join(HERE, 'files', 'android.hardware.location.xml'),
                       '/etc/permissions/android.hardware.location.xml', VENDOR_CONFIGS,
                       dir_gid=2000)
        if a.adb_key:
            product.put(a.adb_key, '/etc/security/adb_keys', 'u:object_r:adb_keys_file:s0',
                        dir_label=SYSTEM_FILE)
            prop = os.path.join(tmp, 'build.prop')
            debugfs(product.img, ['dump /etc/build.prop "%s"' % prop])
            with open(prop, 'a') as f:
                f.write('\n# hello2goodbye installer --adb-key: adb on, also over the network\n'
                        'persist.sys.usb.config=adb\npersist.adb.tcp.port=5555\n')
            product.put(prop, '/etc/build.prop', SYSTEM_FILE, mode=0o600)
        for e in (vendor, product, system_ext):
            e.commit()
    ramdisk_add(os.path.join(w, 'ramdisk.img'),
                {'lib/firmware/brcm/' + n: os.path.join(files, n) for n in FIRMWARE})
    print('images in %s now carry the unit\'s own files%s' % (w, ' and Google apps' if a.gapps else ''))


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    s = p.add_subparsers(dest='cmd', required=True)
    c = s.add_parser('layout')
    c.add_argument('disk')
    c.set_defaults(fn=cmd_layout)
    c = s.add_parser('stock-files')
    c.add_argument('disk')
    c.add_argument('out')
    c.set_defaults(fn=cmd_stock_files)
    c = s.add_parser('installed-files')
    c.add_argument('vendor')
    c.add_argument('out')
    c.set_defaults(fn=cmd_installed_files)
    c = s.add_parser('prepare')
    c.add_argument('work')
    c.add_argument('files')
    c.add_argument('--gapps')
    c.add_argument('--adb-key')
    c.set_defaults(fn=cmd_prepare)
    a = p.parse_args()
    a.fn(a)


if __name__ == '__main__':
    main()

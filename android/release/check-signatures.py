#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Check a signed target-files zip: every APK and APEX module in the images is signed with the
release keys, and the build is tagged release-keys.

Usage (in the builder, with out/host/linux-x86/bin on PATH for apksigner and avbtool):
    check-signatures.py <signed target files> <keys dir> <scratch dir>

What the build marks PRESIGNED (AOSP's prebuilt CTS test apps and the CTS shim APEX) keeps its
signature; those files are listed, not failed. APKs inside APEX modules are signed again by
sign_target_files_apks with the same key mapping; they are not opened here.
"""
import hashlib
import io
import os
import re
import ssl
import subprocess
import sys
import zipfile
from concurrent.futures import ThreadPoolExecutor

tf, keys, work = sys.argv[1:4]
z = zipfile.ZipFile(tf)

ours = {}
for f in sorted(os.listdir(keys)):
    if f.endswith('.x509.pem'):
        der = ssl.PEM_cert_to_DER_cert(open(os.path.join(keys, f)).read())
        ours[hashlib.sha256(der).hexdigest()] = f[:-len('.x509.pem')]
presigned = set(re.findall(r'name="([^"]*)" certificate="PRESIGNED"',
                           z.read('META/apkcerts.txt').decode()))
presigned |= set(re.findall(r'name="([^"]*)"[^\n]*private_key="PRESIGNED"',
                            z.read('META/apexkeys.txt').decode()))
payload_key = os.path.join(work, 'apex_payload.avbpubkey')
subprocess.run(['avbtool', 'extract_public_key', '--key', os.path.join(keys, 'apex_payload.pem'),
                '--output', payload_key], check=True)
payload = open(payload_key, 'rb').read()

parts = ('SYSTEM/', 'SYSTEM_EXT/', 'PRODUCT/', 'VENDOR/', 'ODM/')
names = [n for n in z.namelist()
         if n.startswith(parts) and n.endswith(('.apk', '.apex', '.capex'))]
files = []
bad = []
for i, n in enumerate(names):
    data = z.read(n)
    path = os.path.join(work, '%03d-%s' % (i, os.path.basename(n)))
    with open(path, 'wb') as f:
        f.write(data)
    files.append((n, path))
    if not n.endswith('.apk'):
        key = zipfile.ZipFile(io.BytesIO(data)).read('apex_pubkey')
        apex = re.sub(r'\.capex$', '.apex', os.path.basename(n))
        if key != payload and apex not in presigned:
            bad.append('%s: APEX payload key is not the release key' % n)


def signer(item):
    n, path = item
    r = subprocess.run(['apksigner', 'verify', '--print-certs', path],
                       capture_output=True, text=True)
    # every signer the tool prints (v1, v2, v3 lines: "... certificate SHA-256 digest: <hex>")
    digests = set(re.findall(r'certificate SHA-256 digest: ([0-9a-f]+)', r.stdout))
    return n, (digests if r.returncode == 0 else set()), r.stdout + r.stderr


kept = []
signed_ok = 0
with ThreadPoolExecutor(16) as pool:
    for n, digests, out in pool.map(signer, files):
        base = re.sub(r'\.capex$', '.apex', os.path.basename(n))
        if digests and digests <= set(ours):
            signed_ok += 1
            continue
        if base in presigned:
            kept.append(base)
            continue
        bad.append('%s: %s' % (n, 'signers %s' % ' '.join(sorted(d[:12] for d in digests))
                                if digests else 'apksigner failed: ' + ' '.join(out.split())[:300]))
tags = re.search(r'^ro\.build\.tags=(.*)$', z.read('SYSTEM/build.prop').decode(), re.M).group(1)
if tags != 'release-keys':
    bad.append('build tags %s' % tags)
apks = sum(n.endswith('.apk') for n in names)
print('checked %d APKs and %d APEX modules: %d signed with the release keys, %d presigned and '
      'kept (%s); build tags %s' % (apks, len(names) - apks, signed_ok, len(kept),
                                    ', '.join(sorted(kept)), tags))
if bad:
    sys.exit('NOT signed with the release keys:\n' + '\n'.join(bad))

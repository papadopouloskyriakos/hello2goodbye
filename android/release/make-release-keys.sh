#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
#
# Make the private keys a hello2goodbye release is signed with (build-release.sh). A build signs
# Android's apps and system modules with AOSP's test keys, which are public: anyone could sign an
# app with them that Android then trusts as part of the system. A release must be signed with keys
# of its own.
#
# Keep the directory private and backed up, outside any git tree. Without a password on the keys
# (as made here) whoever reads the directory can sign as the release.
#
# Usage: make-release-keys.sh <new keys directory> <aosp tree>
# Needs: openssl; <aosp tree>/development/tools/make_key
set -euo pipefail
dir=${1:?usage: make-release-keys.sh <new keys directory> <aosp tree>}
aosp=${2:?usage: make-release-keys.sh <new keys directory> <aosp tree>}
[ ! -e "$dir" ] || { echo "$dir exists: keys are made once and then kept" >&2; exit 1; }
parent=$(realpath -m "$dir/..")
while [ ! -d "$parent" ]; do parent=$(dirname "$parent"); done
! git -C "$parent" rev-parse --is-inside-work-tree >/dev/null 2>&1 ||
    { echo "$dir would be inside a git tree: keep the keys outside" >&2; exit 1; }
mkdir -p "$dir"; chmod 700 "$dir"; cd "$dir"
subject='/O=hello2goodbye/CN=hello2goodbye release'
# the certificates AOSP's apps and APEX containers name (apkcerts.txt, apexkeys.txt), and one key
# for the containers of all APEX modules
for k in releasekey platform shared media networkstack sdk_sandbox bluetooth nfc apex; do
    echo | "$aosp/development/tools/make_key" "$k" "$subject" rsa >/dev/null 2>&1 || true
    [ -s "$k.pk8" ] && [ -s "$k.x509.pem" ] || { echo "make_key failed for $k" >&2; exit 1; }
done
# APEX payloads (the file system image inside each APEX) are signed with an AVB key
openssl genrsa -out apex_payload.pem 4096 2>/dev/null
chmod 600 ./*
ls -l
echo "release keys in $dir: keep them private and backed up"

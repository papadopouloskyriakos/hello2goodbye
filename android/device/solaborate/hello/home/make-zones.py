#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""make-zones.py <tzdata*.tar.gz or zone.tab> > res/raw/zones.txt

The home screen's background follows the sun (Daylight.java) and needs a place on Earth for the
device's time zone, without asking for a location. This writes one line per time zone of the IANA
time zone database's zone.tab, with the coordinates of the zone's principal city in degrees:
"<zone> <latitude> <longitude>". The time zone database is in the public domain; AOSP keeps a copy
in system/timezone/input_data/iana/."""
import re
import sys
import tarfile


def degrees(text):
    sign = -1 if text[0] == "-" else 1
    d = text[1:]
    whole = 2 if len(d) in (4, 6) else 3  # latitude DD(MM(SS)), longitude DDD(MM(SS))
    deg, rest = int(d[:whole]), d[whole:]
    minutes = int(rest[:2]) if rest else 0
    seconds = int(rest[2:4]) if len(rest) > 2 else 0
    return sign * (deg + minutes / 60 + seconds / 3600)


path = sys.argv[1]
if path.endswith(".tar.gz"):
    with tarfile.open(path) as t:
        text = t.extractfile("zone.tab").read().decode()
else:
    text = open(path).read()
print("# zone latitude longitude, from the IANA time zone database's zone.tab (public domain)")
for line in text.splitlines():
    if not line or line.startswith("#"):
        continue
    _, coords, zone = line.split("\t")[:3]
    lat, lon = re.match(r"([+-]\d+)([+-]\d+)$", coords).groups()
    print(f"{zone} {degrees(lat):.2f} {degrees(lon):.2f}")

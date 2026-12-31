#!/usr/bin/env python3
#  Copyright (C) 2026-2027 Kamila Szewczyk
#
#  This program is free software; you can redistribute it and/or modify
#  it under the terms of the GNU General Public License as published by
#  the Free Software Foundation, version 3.
#
#  This program is distributed in the hope that it will be useful,
#  but WITHOUT ANY WARRANTY; without even the implied warranty of
#  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
#  GNU General Public License for more details.
#
#  You should have received a copy of the GNU General Public License
#  along with this program. If not, see <http://www.gnu.org/licenses/>.

"""Interleave the pages of Ogg files by time.

    contrib/interleave-ogg.py OUT IN[:RATE[:XOR]]...

RATE is the granule rate: 48000 for Opus, the sample rate for Vorbis.
XOR changes the serial numbers, so that one file can be used twice."""

import struct
import sys

def crc(page: bytes) -> int:
    value = 0
    for byte in page:
        value ^= byte << 24
        for _ in range(8):
            value = ((value << 1) ^ (0x04C11DB7 if value & 0x80000000 else 0)) & 0xFFFFFFFF
    return value

def pages(data: bytes):
    pos = 0
    while pos < len(data):
        if data[pos : pos + 4] != b"OggS":
            sys.exit(f"no Ogg page at {pos}")
        nseg = data[pos + 26]
        end = pos + 27 + nseg + sum(data[pos + 27 : pos + 27 + nseg])
        yield data[pos:end]
        pos = end

def lane(spec: str):
    path, *rest = spec.split(":")
    rate = int(rest[0]) if rest else 48000
    xor = int(rest[1], 0) if len(rest) > 1 else 0
    when, out = 0.0, []
    for page in pages(open(path, "rb").read()):
        granule = struct.unpack("<q", page[6:14])[0]
        if granule >= 0:
            when = granule / rate
        if xor:
            page = bytearray(page)
            page[14:18] = struct.pack("<I", struct.unpack("<I", page[14:18])[0] ^ xor)
            page[22:26] = bytes(4)
            page[22:26] = struct.pack("<I", crc(page))
        out.append((when, bytes(page)))
    return out

def main() -> None:
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    lanes = [lane(spec) for spec in sys.argv[2:]]
    at = [0] * len(lanes)
    with open(sys.argv[1], "wb") as out:
        for k, pg in enumerate(lanes):
            while at[k] < len(pg) and pg[at[k]][1][5] & 2:
                out.write(pg[at[k]][1])
                at[k] += 1
        while True:
            live = [k for k in range(len(lanes)) if at[k] < len(lanes[k])]
            if not live:
                break
            k = min(live, key=lambda j: lanes[j][at[j]][0])
            out.write(lanes[k][at[k]][1])
            at[k] += 1

main()

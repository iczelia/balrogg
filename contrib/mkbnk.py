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

"""Build a Wwise sound bank (.bnk) or file package (.pck) for the tests.

usage: mkbnk.py bank [--break N] output.bnk input.wem...
       mkbnk.py pack output.pck input.bnk|input.wem...

A bank holds the .wem files in its DATA chunk, indexed by DIDX, and a HIRC
chunk with one sound object per file. --break N damages the Vorbis setup of
the N-th input (from 1), so that it cannot be recompressed. A package holds
the banks and .wem files in its bank and stream tables.
"""

import struct
import sys

ALIGN = 16


def fnv(name):
    h = 2166136261
    for c in name.lower().encode():
        h = (h * 16777619 & 0xFFFFFFFF) ^ c
    return h


def chunk(tag, body):
    return tag + struct.pack("<I", len(body)) + body


def pad(b, n=ALIGN):
    return b + bytes(-len(b) % n)


def damage(w):
    at = 12
    while at + 8 <= len(w):
        tag, size = w[at:at + 4], struct.unpack_from("<I", w, at + 4)[0]
        if tag == b"data":
            b = bytearray(w)
            for i in range(at + 8 + 12, min(at + 8 + 44, len(w))):
                b[i] = 0xFF
            return bytes(b)
        at += 8 + size
    raise ValueError("no data chunk")


def bank(out, files, broken):
    wems = []
    for i, p in enumerate(files):
        w = open(p, "rb").read()
        wems.append(damage(w) if i + 1 == broken else w)
    ids = [fnv(p.split("/")[-1]) for p in files]
    data, didx = b"", b""
    for i, w in zip(ids, wems):
        didx += struct.pack("<III", i, len(data), len(w))
        data = pad(data + w)
    hirc = struct.pack("<I", len(wems))
    for k, (i, w) in enumerate(zip(ids, wems)):
        codec = 0x00040001 if w[20:22] == b"\xff\xff" else 0x00040002
        body = struct.pack("<IIBIIB", fnv("sound%d" % k), codec, 0, i, len(w), 0)
        body += struct.pack("<BBBIIHB", 0, 0, 0, 0, 0x10000 + k, 0, 0)
        body += bytes(8) + struct.pack("<B", 1) + bytes(6)
        hirc += struct.pack("<BI", 2, len(body)) + body
    head = struct.pack("<IIIII", 135, fnv(out.split("/")[-1]), 0, 0x10, 0)
    return (chunk(b"BKHD", head) + chunk(b"DIDX", didx) + chunk(b"DATA", data)
            + chunk(b"HIRC", hirc))


def table(entries, base):
    t = struct.pack("<I", len(entries))
    at = base
    for i, b in entries:
        t += struct.pack("<IIIII", i, ALIGN, len(b), at // ALIGN, 0)
        at += len(pad(b))
    return t


def pack(files):
    banks, streams = [], []
    for p in files:
        b = open(p, "rb").read()
        (banks if b[:4] == b"BKHD" else streams).append((fnv(p.split("/")[-1]), b))
    name = "sfx".encode("utf-16-le") + b"\0\0"
    lang = pad(struct.pack("<III", 1, 12, 0) + name, 4)
    nb, ns = 4 + 20 * len(banks), 4 + 20 * len(streams)
    head = 28 + len(lang) + nb + ns + 4
    base = head + -head % ALIGN
    bt = table(banks, base)
    st = table(streams, base + sum(len(pad(b)) for _, b in banks))
    out = (b"AKPK" + struct.pack("<IIIIII", head - 8, 1, len(lang), nb, ns, 4)
           + lang + bt + st + struct.pack("<I", 0))
    out = pad(out)
    for _, b in banks + streams:
        out = pad(out + b)
    return out


def main(argv):
    if len(argv) < 3 or argv[0] not in ("bank", "pack"):
        sys.exit(__doc__.strip())
    broken = 0
    if argv[0] == "bank" and argv[1] == "--break":
        broken, argv = int(argv[2]), argv[:1] + argv[3:]
    out = bank(argv[1], argv[2:], broken) if argv[0] == "bank" else pack(argv[2:])
    open(argv[1], "wb").write(out)


if __name__ == "__main__":
    main(sys.argv[1:])

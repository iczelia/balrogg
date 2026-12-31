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

"""Convert an Ogg Vorbis or Ogg Opus file into a Wwise RIFF or RIFX .wem file.

usage: mkwem.py -g GEN [--pcb LIBRARY] [--rifx] [--seconds S] [--seek]
                [--chunks] [--tight] input.ogg output.wem

GEN is v62, v56, v53, v48, v44, v38 or v34 for Vorbis input and opus3040
or opusww for Opus input. v62 needs --pcb packed_codebooks_aoTuV_603.bin and
v56, v53 and v48 need --pcb packed_codebooks.bin, both from ww2ogg; every
codebook of the input must be in that library. --seconds keeps only the
start of the input, --seek adds a seek table, --chunks adds cue, LIST, smpl
(one loop), akd and JUNK chunks, --tight stores modified Vorbis packets
without their trailing zero bits.
"""

import argparse
import struct
import sys
import zlib

GENS = ("v62", "v56", "v53", "v48", "v44", "v38", "v34", "opus3040", "opusww")
MODIFIED = ("v62", "v56", "v53")
EXTERNAL = ("v62", "v56", "v53", "v48")
MASKS = {1: 0x4, 2: 0x3, 3: 0x7, 4: 0x33, 5: 0x37, 6: 0x3F, 7: 0x70F, 8: 0x63F}
AKMASKS = {1: 0x4, 2: 0x3, 3: 0x7, 4: 0x603, 5: 0x607, 6: 0x60F, 8: 0x63F}
AKCOUPLED = {3: 1, 4: 2, 5: 2, 6: 2, 8: 3}
AKORDER = {
    3: [0, 2, 1], 4: [0, 1, 2, 3], 5: [0, 4, 1, 2, 3],
    6: [0, 4, 1, 2, 3, 5], 8: [0, 6, 1, 2, 3, 4, 5, 7],
}
SIGNATURE = bytes([1, 0, 0, 0, 0, 0, 0x10, 0, 0x80, 0, 0, 0xAA, 0, 0x38, 0x9B, 0x71])
SEEK_STEP = 4096
CRC = []
for i in range(256):
    c = i << 24
    for _ in range(8):
        c = ((c << 1) ^ (0x04C11DB7 if c & 0x80000000 else 0)) & 0xFFFFFFFF
    CRC.append(c)

class Bits:
    def __init__(self, data=b""):
        self.v = int.from_bytes(data, "little")
        self.n = len(data) * 8
        self.p = 0

    def get(self, n):
        if self.p + n > self.n:
            raise ValueError("bitstream truncated")
        x = (self.v >> self.p) & ((1 << n) - 1)
        self.p += n
        return x

    def put(self, x, n):
        if x < 0 or x >> n:
            raise ValueError("field does not fit")
        self.v |= x << self.n
        self.n += n

    def peek(self, a, b):
        return (self.v >> a) & ((1 << (b - a)) - 1)

    def bytes(self):
        return self.v.to_bytes((self.n + 7) // 8, "little")

def ilog(v):
    return v.bit_length()

def quantvals(entries, dims):
    if not dims:
        raise ValueError("codebook with no dimensions")
    v = int(round(entries ** (1.0 / dims)))
    while v > 0 and v ** dims > entries:
        v -= 1
    while (v + 1) ** dims <= entries:
        v += 1
    return v

def ogg_crc(data):
    c = 0
    for x in data:
        c = ((c << 8) & 0xFFFFFFFF) ^ CRC[(c >> 24) ^ x]
    return c

def ogg_read(data):
    pos, serial, part, first, end = 0, None, b"", 0, 0
    pkts, grans, alone = [], [], True
    while pos < len(data):
        if data[pos:pos + 4] != b"OggS" or pos + 27 > len(data):
            raise ValueError(f"invalid Ogg page at byte {pos}")
        body = pos + 27 + data[pos + 26]
        lace = data[pos + 27:body]
        stop = body + sum(lace)
        if stop > len(data):
            raise ValueError("truncated Ogg page")
        if serial is None:
            serial, first = data[pos + 14:pos + 18], pos
        if data[pos + 14:pos + 18] != serial:
            alone = False
            pos = stop
            continue
        done = len(pkts)
        for n in lace:
            part += data[body:body + n]
            body += n
            if n < 255:
                pkts.append(part)
                grans.append(-1)
                part = b""
        if len(pkts) > done:
            grans[-1] = struct.unpack_from("<q", data, pos + 6)[0]
        eos = data[pos + 5] & 4
        pos = end = stop
        if eos:
            break
    return pkts, grans, serial, data[first:end] if alone else None

def ogg_write(serial, pkts, grans):
    groups, cur = [[0], [1]], []
    for i in range(2, len(pkts)):
        segs = sum(len(pkts[j]) // 255 + 1 for j in cur + [i])
        if cur and (segs > 255 or grans[i] - grans[cur[0]] > 48000):
            groups.append(cur)
            cur = []
        cur.append(i)
    groups.append(cur)
    out = bytearray()
    for seq, g in enumerate(groups):
        lace = b"".join(b"\xff" * (len(pkts[i]) // 255) + bytes([len(pkts[i]) % 255]) for i in g)
        flags = 2 if seq == 0 else 4 if seq == len(groups) - 1 else 0
        page = bytearray(b"OggS\0" + bytes([flags]) + struct.pack("<q", grans[g[-1]]) + serial
                         + struct.pack("<I", seq) + bytes(4) + bytes([len(lace)]) + lace
                         + b"".join(pkts[i] for i in g))
        page[22:26] = struct.pack("<I", ogg_crc(page))
        out += page
    return bytes(out)

def read_book(r):
    b = {"start": r.p}
    if r.get(24) != 0x564342:
        raise ValueError("bad codebook sync")
    b["dims"], b["entries"], b["ordered"] = r.get(16), r.get(24), r.get(1)
    if b["ordered"]:
        b["init"], b["nums"], cur = r.get(5), [], 0
        while cur < b["entries"]:
            b["nums"].append(r.get(ilog(b["entries"] - cur)))
            cur += b["nums"][-1]
        if cur > b["entries"]:
            raise ValueError("bad ordered codebook")
    else:
        b["sparse"], b["lens"] = r.get(1), []
        for _ in range(b["entries"]):
            b["lens"].append(None if b["sparse"] and not r.get(1) else r.get(5))
    b["lookup"] = r.get(4)
    if b["lookup"] in (1, 2):
        b["min"], b["max"], b["vlen"], b["seq"] = r.get(32), r.get(32), r.get(4), r.get(1)
        n = quantvals(b["entries"], b["dims"]) if b["lookup"] == 1 else b["entries"] * b["dims"]
        b["vals"] = [r.get(b["vlen"] + 1) for _ in range(n)]
    elif b["lookup"]:
        raise ValueError("bad codebook lookup type")
    b["end"] = r.p
    return b

def pack_book(b, w):
    if b["dims"] > 15 or b["entries"] > 16383 or b["lookup"] > 1:
        raise ValueError("codebook cannot be stored inline")
    w.put(b["dims"], 4)
    w.put(b["entries"], 14)
    w.put(b["ordered"], 1)
    if b["ordered"]:
        w.put(b["init"], 5)
        cur = 0
        for n in b["nums"]:
            w.put(n, ilog(b["entries"] - cur))
            cur += n
    else:
        width = ilog(max([x for x in b["lens"] if x is not None] or [0]) + 1)
        if width > 5:
            raise ValueError("codeword lengths too long to store inline")
        w.put(width, 3)
        w.put(b["sparse"], 1)
        for x in b["lens"]:
            if b["sparse"]:
                w.put(int(x is not None), 1)
            if x is not None:
                w.put(x, width)
    w.put(b["lookup"], 1)
    if b["lookup"]:
        w.put(b["min"], 32)
        w.put(b["max"], 32)
        w.put(b["vlen"], 4)
        w.put(b["seq"], 1)
        for x in b["vals"]:
            w.put(x, b["vlen"] + 1)

def unpack_book(r, w):
    dims, entries = r.get(4), r.get(14)
    w.put(0x564342, 24)
    w.put(dims, 16)
    w.put(entries, 24)
    ordered = r.get(1)
    w.put(ordered, 1)
    if ordered:
        w.put(r.get(5), 5)
        cur = 0
        while cur < entries:
            n = ilog(entries - cur)
            x = r.get(n)
            w.put(x, n)
            cur += x
    else:
        width, sparse = r.get(3), r.get(1)
        if not 1 <= width <= 5:
            raise ValueError("bad codeword length width")
        w.put(sparse, 1)
        for _ in range(entries):
            present = r.get(1) if sparse else 1
            if sparse:
                w.put(present, 1)
            if present:
                w.put(r.get(width), 5)
    lookup = r.get(1)
    w.put(lookup, 4)
    if lookup:
        w.put(r.get(32), 32)
        w.put(r.get(32), 32)
        vlen = r.get(4)
        w.put(vlen, 4)
        w.put(r.get(1), 1)
        for _ in range(quantvals(entries, dims)):
            w.put(r.get(vlen + 1), vlen + 1)

def load_library(path):
    with open(path, "rb") as f:
        data = f.read()
    table = struct.unpack_from("<I", data, len(data) - 4)[0]
    count = (len(data) - table) // 4
    offs = struct.unpack_from(f"<{count}I", data, table)
    lib = {}
    for i in range(min(count - 1, 1024)):
        r, w = Bits(data[offs[i]:offs[i + 1]]), Bits()
        try:
            unpack_book(r, w)
        except ValueError:
            continue
        if r.p // 8 + 1 == offs[i + 1] - offs[i]:
            lib.setdefault((w.n, w.v), i)
    return lib

def parse_setup(pkt, channels):
    if pkt[:7] != b"\x05vorbis":
        raise ValueError("bad Vorbis setup header")
    r, s = Bits(pkt), Bits()
    r.p = 56
    books = [read_book(r) for _ in range(r.get(8) + 1)]
    for _ in range(r.get(6) + 1):
        if r.get(16):
            raise ValueError("nonzero time domain transform")
    tail, plain = r.p, True

    def keep(n):
        x = r.get(n)
        s.put(x, n)
        return x

    for _ in range(keep(6) + 1):
        kind = r.get(16)
        if kind == 0:
            plain = False
            for n in (8, 16, 16, 6, 8):
                keep(n)
            for _ in range(keep(4) + 1):
                keep(8)
        elif kind == 1:
            parts = keep(5)
            plain = plain and parts > 0
            classes = [keep(4) for _ in range(parts)]
            dims = []
            for _ in range(max(classes, default=-1) + 1):
                dims.append(keep(3) + 1)
                sub = keep(2)
                if sub:
                    keep(8)
                for _ in range(1 << sub):
                    keep(8)
            keep(2)
            width = keep(4)
            for c in classes:
                for _ in range(dims[c]):
                    keep(width)
        else:
            raise ValueError("bad floor type")
    for _ in range(keep(6) + 1):
        kind = r.get(16)
        if kind > 2:
            raise ValueError("bad residue type")
        s.put(kind, 2)
        for n in (24, 24, 24):
            keep(n)
        count = keep(6) + 1
        keep(8)
        cascade = []
        for _ in range(count):
            low = keep(3)
            cascade.append(low + (keep(5) * 8 if keep(1) else 0))
        for c in cascade:
            for k in range(8):
                if c >> k & 1:
                    keep(8)
    for _ in range(keep(6) + 1):
        if r.get(16):
            raise ValueError("bad mapping type")
        sub = keep(4) + 1 if keep(1) else 1
        if keep(1):
            for _ in range(2 * (keep(8) + 1)):
                keep(ilog(channels - 1))
        if keep(2):
            raise ValueError("reserved mapping bits set")
        if sub > 1:
            for _ in range(channels):
                keep(4)
        for _ in range(3 * sub):
            keep(8)
    flags = []
    for _ in range(keep(6) + 1):
        flags.append(keep(1))
        if r.get(16) or r.get(16):
            raise ValueError("bad mode")
        keep(8)
    if r.get(1) != 1:
        raise ValueError("setup framing bit missing")
    clean = len(pkt) == (r.p + 7) // 8 and not r.v >> r.p
    return {"r": r, "books": books, "tail": tail, "end": r.p, "flags": flags,
            "stripped": s if plain else None, "clean": clean}

def wem_setup(st, mode, lib):
    r, w = st["r"], Bits()
    w.put(len(st["books"]) - 1, 8)
    for i, b in enumerate(st["books"]):
        if mode == "full":
            w.put(r.peek(b["start"], b["end"]), b["end"] - b["start"])
        elif mode == "inline":
            pack_book(b, w)
        else:
            key = (b["end"] - b["start"], r.peek(b["start"], b["end"]))
            if key not in lib:
                raise ValueError(f"codebook {i} is not in the library")
            w.put(lib[key], 10)
    if mode == "full":
        w.put(r.peek(st["tail"], st["end"]), st["end"] - st["tail"])
    elif st["stripped"] is None:
        raise ValueError("a stripped setup needs floor type 1 with partitions")
    else:
        w.put(st["stripped"].v, st["stripped"].n)
    return w.bytes()

def mod_packet(p, bits, long, tight):
    r, w = Bits(p), Bits()
    r.get(1)
    w.put(r.get(bits), bits)
    if long:
        r.get(2)
    rest = r.n - r.p
    w.put(r.get(rest), rest)
    out = w.bytes()
    if tight:
        out = out[:max(1, len(out) - 1, (r.v.bit_length() - 1 - 2 * long + 7) // 8)]
    return out

def seek_table(E, pre, offs, new):
    out, last_s, last_o, t = b"", 0, 0, SEEK_STEP
    if not new:
        out = struct.pack(E + "II", 0, offs[0])
    for s, o in zip(pre, offs):
        if s < t:
            continue
        if new:
            if not 0x80 <= s - last_s <= 0x8000 or o - last_o > 0xFFFF:
                raise ValueError("seek table entry out of range")
            out += struct.pack(E + "HH", s - last_s, o - last_o)
        else:
            out += struct.pack(E + "II", s, o)
        last_s, last_o, t = s, o, s + SEEK_STEP
    return out

def extra_chunks(E, rate, loop):
    a, b = loop
    cue = struct.pack(E + "III", 1, 1, a) + b"data" + struct.pack(E + "III", 0, 0, a)
    adtl = b"adtl" + b"labl" + struct.pack(E + "II", 12, 1) + b"Marker1\0"
    smpl = struct.pack(E + "9I", 0, 0, 1000000000 // rate, 60, 0, 0, 0, 1, 0)
    smpl += struct.pack(E + "6I", 0, 0, a, b, 0, 0)
    akd = struct.pack(E + "4f", 0.0, 0.0, -9.5, 0.0)
    return [(b"cue ", cue), (b"LIST", adtl), (b"smpl", smpl), (b"akd ", akd)]

def riff(E, chunks):
    base = 12 + sum(8 + len(body) for _, body in chunks[:-1])
    if any(name == b"JUNK" for name, _ in chunks):
        i = [name for name, _ in chunks].index(b"JUNK")
        chunks[i] = (b"JUNK", bytes((-(base + 8)) % 16))
    body = b"WAVE" + b"".join(name + struct.pack(E + "I", len(b)) + b for name, b in chunks)
    return (b"RIFX" if E == ">" else b"RIFF") + struct.pack(E + "I", len(body)) + body

def vorbis_wem(a, pkts, grans):
    E, gen = ">" if a.rifx else "<", a.gen
    if len(pkts) < 5 or pkts[0][:7] != b"\x01vorbis" or pkts[1][:7] != b"\x03vorbis":
        raise ValueError("not an Ogg Vorbis file")
    ch, rate = pkts[0][11], struct.unpack_from("<I", pkts[0], 12)[0]
    e0, e1 = pkts[0][28] & 15, pkts[0][28] >> 4
    st = parse_setup(pkts[2], ch)
    flags = st["flags"]
    bits = ilog(len(flags) - 1)
    mod = gen in MODIFIED and e0 != e1
    if a.tight and not mod:
        raise ValueError("--tight needs modified packets")
    if gen != "v34" and not st["clean"]:
        raise ValueError("setup header has trailing data")
    info = []
    for p in pkts[3:]:
        r = Bits(p[:2])
        if not p or r.get(1):
            raise ValueError("bad audio packet")
        mode = r.get(bits)
        if mode >= len(flags):
            raise ValueError("bad audio packet mode")
        info.append((flags[mode], r.get(1) if flags[mode] else 0, r.get(1) if flags[mode] else 0))
    gran, g = [], 0
    for i, (long, _, _) in enumerate(info):
        if i:
            g += (1 << (e1 if info[i - 1][0] else e0)) // 4 + (1 << (e1 if long else e0)) // 4
        gran.append(g)
    n = len(info)
    if a.seconds is not None:
        n = max(2, sum(1 for x in gran if x <= a.seconds * rate))
    if mod:
        for i in range(n):
            want = (info[i - 1][0] if i else 0, info[i + 1][0] if i + 1 < n else info[i][2])
            if info[i][0] and info[i][1:] != want:
                raise ValueError(f"window flags of audio packet {i} do not match its neighbours")
    total = computed = gran[n - 1]
    if n == len(info) and 0 < grans[-1] < total:
        total = grans[-1]
    gran = gran[:n - 1] + [total]
    pre = [0] + gran[:n - 1]
    if mod:
        payloads = [mod_packet(pkts[3 + i], bits, info[i][0], a.tight) for i in range(n)]
    else:
        payloads = pkts[3:3 + n]
    hsize = 2 if gen in MODIFIED else 8 if gen == "v34" else 6

    def hdr(p, g):
        if hsize == 2:
            return struct.pack(E + "H", len(p)) + p
        if hsize == 6:
            return struct.pack(E + "HI", len(p), g) + p
        return struct.pack(E + "II", len(p), g) + p

    if gen == "v34":
        setup = pkts[2]
        head = hdr(pkts[0], 0) + hdr(pkts[1], 0) + hdr(setup, 0)
    else:
        lib = None
        if gen in EXTERNAL:
            if not a.pcb:
                raise ValueError(f"{gen} needs --pcb")
            lib = load_library(a.pcb)
        mode = "full" if gen == "v38" else "inline" if gen == "v44" else "external"
        setup = wem_setup(st, mode, lib)
        head = hdr(setup, 0)
        bcv = len(setup) >= 4 and setup[1:4] == b"BCV"
        if hsize == 6 and bcv != (gen == "v38"):
            raise ValueError("setup would be detected as the wrong generation")
        if (gen == "v48" and len(setup) > 0x200) or (gen == "v44" and len(setup) <= 0x200):
            raise ValueError("setup size would be detected as the wrong generation")
    if any(len(p) > (0xFFFFFFFF if hsize == 8 else 0xFFFF) for p in payloads + [setup]):
        raise ValueError("packet too large")
    offs, o = [], len(head)
    for p in payloads:
        offs.append(o)
        o += hsize + len(p)
    seek = seek_table(E, pre, offs, gen in MODIFIED) if a.seek else b""
    data = seek + head + b"".join(hdr(p, g) for p, g in zip(payloads, gran))
    lstart, lend, bextra, eextra = len(seek) + offs[0], len(data), 0, 0
    loop = (total // 4, total - 1)
    if a.chunks:
        i = max(k for k in range(n) if pre[k] <= loop[0])
        j = min(k for k in range(n) if gran[k] > loop[1])
        lstart, bextra = len(seek) + offs[i], loop[0] - pre[i]
        lend = len(seek) + offs[j + 1] if j + 1 < n else len(data)
        eextra = gran[j] - loop[1] - 1
    f = {"samples": total, "lstart": lstart, "lend": lend, "bextra": bextra, "eextra": eextra,
         "seek": len(seek), "audio": len(seek) + len(head), "max": max(map(len, payloads)),
         "last": computed - total, "uid": zlib.crc32(setup), "e0": e0, "e1": e1}
    avg = (sum(map(len, payloads)) * rate + total // 2) // max(1, total)
    mask = MASKS.get(ch, 0)
    if gen in ("v62", "v56"):
        fmt = struct.pack(E + "HHIIHHHHI", 0xFFFF, ch, rate, avg, 0, 0, 0x30, 0, mask)
        fmt += vorb_fields(E, 0x2A, f)
        chunks = [(b"fmt ", fmt)]
    elif gen == "v53":
        fmt = struct.pack(E + "HHIIHHHHI", 0xFFFF, ch, rate, avg, 0, 0, 6, 0, mask)
        chunks = [(b"fmt ", fmt), (b"vorb", vorb_fields(E, 0x2A, f))]
    else:
        fmt = struct.pack(E + "HHIIHHHHI", 0xFFFF, ch, rate, avg, 0, 0, 0x16, 0, mask) + SIGNATURE
        chunks = [(b"fmt ", fmt), (b"vorb", vorb_fields(E, 0x28 if gen == "v34" else 0x34, f))]
    if a.chunks:
        chunks += extra_chunks(E, rate, loop) + [(b"JUNK", b"")]
    return riff(E, chunks + [(b"data", data)])

def vorb_fields(E, size, f):
    if size == 0x2A:
        return struct.pack(E + "IIIHHIIHHIIIBB", f["samples"], f["lstart"], f["lend"], f["bextra"],
                           f["eextra"], f["seek"], f["audio"], f["max"], f["last"], 0, 0,
                           f["uid"], f["e0"], f["e1"])
    out = struct.pack(E + "IIIIIIIIHHI", f["samples"], 0, f["bextra"], f["lstart"], f["eextra"],
                      f["lend"], f["seek"], f["audio"], f["max"], f["last"], 0)
    if size == 0x34:
        out += struct.pack(E + "IIBBH", 0, f["uid"], f["e0"], f["e1"], 0)
    return out

def opus_duration(p):
    if not p:
        raise ValueError("empty Opus packet")
    cfg, code = p[0] >> 3, p[0] & 3
    if cfg < 12:
        size = (480, 960, 1920, 2880)[cfg & 3]
    elif cfg < 16:
        size = (480, 960)[cfg & 1]
    else:
        size = (120, 240, 480, 960)[cfg & 3]
    if code == 3 and len(p) < 2:
        raise ValueError("truncated Opus packet")
    return size * (1 if code == 0 else 2 if code < 3 else p[1] & 0x3F)

def opus_wem(a, pkts, grans, serial, stream):
    if a.rifx or a.seek or a.chunks or a.tight or a.pcb:
        raise ValueError(f"{a.gen} takes no Vorbis options")
    head = pkts[0]
    if len(pkts) < 3 or head[:8] != b"OpusHead" or pkts[1][:8] != b"OpusTags":
        raise ValueError("not an Ogg Opus file")
    ch, skip, family = head[9], struct.unpack_from("<H", head, 10)[0], head[18]
    durs = [opus_duration(p) for p in pkts[2:]]
    n = len(durs)
    if a.seconds is not None:
        acc, n = 0, 0
        while n < len(durs) and acc + durs[n] <= a.seconds * 48000:
            acc += durs[n]
            n += 1
        n = max(1, n)
    total = sum(durs[:n])
    if n == len(durs) and 0 < grans[-1] < total:
        total = grans[-1]
    if total <= skip:
        raise ValueError("stream shorter than its pre-skip")
    E, conf = "<", ch | 1 << 8 | AKMASKS.get(ch, 0) << 12
    if a.gen == "opus3040":
        if n < len(durs) or stream is None:
            g, acc = [0, 0], 0
            for d in durs[:n]:
                acc += d
                g.append(min(acc, total))
            stream = ogg_write(serial, pkts[:2 + n], g)
        pages, pos = 0, 0
        while pos < len(stream):
            pages += 27 + stream[pos + 26]
            pos += 27 + stream[pos + 26] + sum(stream[pos + 27:pos + 27 + stream[pos + 26]])
        avg = (len(stream) * 48000 + total // 2) // total
        fmt = struct.pack(E + "HHIIHHHHIIII", 0x3040, ch, 48000, avg, 0, 0, 0x12, 0, conf,
                          total, len(stream) - pages, total - skip)
        return riff(E, [(b"fmt ", fmt), (b"data", stream)])
    if len(set(durs[:n])) != 1:
        raise ValueError("opusww needs a constant frame size")
    mapping = 0
    if ch > 2:
        want = bytes([ch - AKCOUPLED.get(ch, 0), AKCOUPLED.get(ch, 0)] + AKORDER.get(ch, []))
        if family != 1 or ch not in AKORDER or head[19:21 + ch] != want:
            raise ValueError("channel mapping differs from the Wwise layout")
        mapping = 1
    elif family:
        raise ValueError("mono or stereo opusww needs mapping family 0")
    audio = pkts[2:2 + n]
    if any(len(p) > 0xFFFF for p in audio):
        raise ValueError("packet too large")
    data = b"".join(audio)
    avg = (len(data) * 48000 + total // 2) // total
    fmt = struct.pack(E + "HHIIHHHHIIIHBB", 0x3041, ch, 48000, avg, 0, 0, 0x10, durs[0], conf,
                      total - skip, n, skip, 1, mapping)
    seek = b"".join(struct.pack(E + "H", len(p)) for p in audio)
    return riff(E, [(b"fmt ", fmt), (b"seek", seek), (b"data", data)])

def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("-g", "--gen", required=True, choices=GENS)
    ap.add_argument("--pcb")
    ap.add_argument("--rifx", action="store_true")
    ap.add_argument("--seconds", type=float)
    ap.add_argument("--seek", action="store_true")
    ap.add_argument("--chunks", action="store_true")
    ap.add_argument("--tight", action="store_true")
    ap.add_argument("input")
    ap.add_argument("output")
    a = ap.parse_args()
    try:
        with open(a.input, "rb") as f:
            pkts, grans, serial, stream = ogg_read(f.read())
        if a.gen.startswith("opus"):
            out = opus_wem(a, pkts, grans, serial, stream)
        else:
            out = vorbis_wem(a, pkts, grans)
        with open(a.output, "wb") as f:
            f.write(out)
    except (OSError, ValueError, IndexError, struct.error) as e:
        sys.exit(f"mkwem: {e}")

if __name__ == "__main__":
    main()

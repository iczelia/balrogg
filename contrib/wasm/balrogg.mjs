//  Copyright (C) 2026-2027 Kamila Szewczyk
//
//  This program is free software; you can redistribute it and/or modify
//  it under the terms of the GNU General Public License as published by
//  the Free Software Foundation, version 3.
//
//  This program is distributed in the hope that it will be useful,
//  but WITHOUT ANY WARRANTY; without even the implied warranty of
//  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
//  GNU General Public License for more details.
//
//  You should have received a copy of the GNU General Public License
//  along with this program. If not, see <http://www.gnu.org/licenses/>.

export const KIND = {
  UNKNOWN: 0, VORBIS: 1, OPUS: 2, MP3: 3, MOD: 4, IT: 5, S3M: 6, XM: 7,
  MATROSKA: 8, FLAC: 9, MP2: 10, THEORA: 11, SPEEX: 12, ARCHIVE: 16
};

const ENOSYS = 52, EBADF = 8;

function bytes(b) {
  return ArrayBuffer.isView(b) ? new Uint8Array(b.buffer, b.byteOffset, b.byteLength)
                               : new Uint8Array(b);
}

async function instantiate(source, imports) {
  source = await source;
  if (typeof Response !== 'undefined' && source instanceof Response)
    return (await WebAssembly.instantiateStreaming(source, imports)).instance;
  if (source instanceof WebAssembly.Module)
    return WebAssembly.instantiate(source, imports);
  return (await WebAssembly.instantiate(bytes(source), imports)).instance;
}

export async function load(source) {
  let x;
  const dv = () => new DataView(x.memory.buffer);
  const wasi = {
    environ_sizes_get: (n, len) => {
      dv().setUint32(n, 0, true);  dv().setUint32(len, 0, true);  return 0;
    },
    environ_get: () => 0,
    fd_prestat_get: () => EBADF,
    fd_write: (fd, iov, n, put) => {
      let t = 0;
      for (let i = 0; i < n; i++) t += dv().getUint32(iov + 8 * i + 4, true);
      dv().setUint32(put, t, true);
      return fd === 1 || fd === 2 ? 0 : EBADF;
    },
    proc_exit: c => { throw new Error(`balrogg: exit ${c}`); }
  };
  const imports = {
    wasi_snapshot_preview1: new Proxy(wasi, { get: (t, k) => t[k] || (() => ENOSYS) })
  };
  x = (await instantiate(source, imports)).exports;
  x._initialize();
  const take = n => {
    const p = x.malloc(n || 1);
    if (!p) throw new Error('balrogg: out of memory');
    return p;
  };
  const text = p => {
    const m = new Uint8Array(x.memory.buffer);
    let e = p;
    while (m[e]) e++;
    return new TextDecoder().decode(m.subarray(p, e));
  };
  const open = (o = {}) => {
    const p = take(16);
    x.blr_options_default(p);
    if (o.level !== undefined) dv().setInt32(p + 4, o.level, true);
    if (o.memoryMiB !== undefined) dv().setUint32(p + 8, o.memoryMiB, true);
    if (o.verify !== undefined) dv().setInt32(p + 12, o.verify ? 1 : 0, true);
    const h = x.blr_new(p);
    x.free(p);
    if (!h) throw new Error('balrogg: invalid options');
    return h;
  };
  const code = (f, input, o) => {
    const b = bytes(input), h = open(o);
    let at = 0, out = 0;
    try {
      at = take(b.length);  out = take(8);
      new Uint8Array(x.memory.buffer, at, b.length).set(b);
      const rc = f(h, at, b.length, out, out + 4);
      if (rc) throw Object.assign(new Error(`balrogg: ${text(x.blr_message(h))}`), { code: rc });
      const p = dv().getUint32(out, true), n = dv().getUint32(out + 4, true);
      const r = new Uint8Array(x.memory.buffer, p, n).slice();
      x.blr_release(p);
      return r;
    } finally {
      x.free(at);  x.free(out);  x.blr_free(h);
    }
  };
  return {
    encode: (input, o) => code(x.blr_encode, input, o),
    decode: (input, o) => code(x.blr_decode, input, o),
    detect: input => {
      const b = bytes(input), at = take(b.length);
      new Uint8Array(x.memory.buffer, at, b.length).set(b);
      const k = x.blr_detect(at, b.length);
      x.free(at);
      return k;
    },
    version: () => text(x.blr_version())
  };
}

/*  Copyright (C) 2026-2027 Kamila Szewczyk

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, version 3.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <http://www.gnu.org/licenses/>.  */

#include "fmt/wem.h"
#include "fmt/mkv.h"
#include "vorbis/vb.h"
#include "vorbis/dict.h"

enum { B_COPY, B_PACK, B_ID };

typedef struct {
  const u8 * b;  sz n, at;
  u8 * o;  sz cap, op;
  int bad;
} bio;

typedef struct {
  bio z;
  int tow, bk, strip, lib;
  u32 ch, nbk, nfl, nrs, nmp, nmd;
  u32 dim[256], ent[256];  u8 look[256], bf[64];
} sw;

static u32 r16(const u8 * p, int be) { return be ? rd16be(p) : rd16le(p); }
static u32 r32(const u8 * p, int be) { return be ? rd32be(p) : rd32le(p); }

static void wrn(u8 * p, u32 v, int k, int be) {
  int i;
  Fi(k, p[be ? k - 1 - i : i] = (u8) (v >> (8 * i)));
}

static void room(bio * z, sz n) {
  sz old = z->cap;
  if (n <= old) return;
  z->o = xgrow(z->o, &z->cap, n, 1, 256);
  memset(z->o + old, 0, z->cap - old);
}

static u32 get(bio * z, int k) {
  sz i = z->at >> 3, j;
  uint64_t w = 0;
  if (!k || z->bad) return 0;
  if (z->at + (sz) k > z->n * 8) { z->bad = 1;  return 0; }
  for (j = 0; j < 5 && i + j < z->n; j++)
    w |= (uint64_t) z->b[i + j] << (8 * j);
  w >>= z->at & 7;  z->at += (sz) k;
  return (u32) (w & (((uint64_t) 1 << k) - 1));
}

static void put(bio * z, int k, u32 v) {
  sz i = z->op >> 3, j;
  uint64_t w;
  if (!k) return;
  room(z, i + 6);
  w = (uint64_t) (v & (u32) (((uint64_t) 1 << k) - 1)) << (z->op & 7);
  for (j = 0; j < 5; j++) z->o[i + j] |= (u8) (w >> (8 * j));
  z->op += (sz) k;
}

static void copy(bio * z, sz k) {
  while (k >= 32 && !z->bad) { put(z, 32, get(z, 32));  k -= 32; }
  if (!z->bad) put(z, (int) k, get(z, (int) k));
}

static u32 fld(sw * s, int w, int v) {
  u32 x = get(&s->z, s->tow ? v : w);
  if (s->tow && w < 32 && x >> w) s->z.bad = 1;
  put(&s->z, s->tow ? w : v, x);
  return x;
}

static void cst(sw * s, int v, u32 k) {
  if (!s->tow) put(&s->z, v, k);
  else if (get(&s->z, v) != k) s->z.bad = 1;
}

static void fix(sw * s, int v, u32 k) {
  if (s->strip) cst(s, v, k);
  else if (fld(s, v, v) != k) s->z.bad = 1;
}

static u32 lim(sw * s, u32 x, u32 n) {
  if (x >= n) s->z.bad = 1;
  return x;
}

static u32 cwlen(const sw * s, u32 ent) {
  bio z = s->z;
  u32 i, mx = 0, v, sp = get(&z, 1);
  for (i = 0; i < ent && !z.bad; i++)
    if (!sp || get(&z, 1)) { v = get(&z, 5);  mx = MAX(mx, v); }
  return blr_ilog(mx + 1);
}

static void book(sw * s, u32 j) {
  int p = s->bk == B_PACK;
  u32 dim, ent, i, cur, cw = 5, sp, lk, vb;
  uint64_t nv;
  if (p) cst(s, 24, 0x564342);
  else if (fld(s, 24, 24) != 0x564342) s->z.bad = 1;
  dim = fld(s, p ? 4 : 16, 16);  ent = fld(s, p ? 14 : 24, 24);
  if (fld(s, 1, 1)) {
    fld(s, 5, 5);
    for (cur = 0; cur < ent && !s->z.bad;) {
      int k = (int) blr_ilog(ent - cur);
      cur += fld(s, k, k);
    }
    if (cur > ent) s->z.bad = 1;
  } else {
    if (p && s->tow) {
      cw = cwlen(s, ent);  put(&s->z, 3, cw);
      if (cw > 5) s->z.bad = 1;
    }
    else if (p && (!(cw = get(&s->z, 3)) || cw > 5)) s->z.bad = 1;
    sp = fld(s, 1, 1);
    for (i = 0; i < ent && !s->z.bad; i++)
      if (!sp || fld(s, 1, 1)) fld(s, (int) cw, 5);
  }
  lk = fld(s, p ? 1 : 4, 4);
  if (lk > 2 || (lk && !dim)) s->z.bad = 1;
  if (lk && !s->z.bad) {
    fld(s, 32, 32);  fld(s, 32, 32);  vb = fld(s, 4, 4) + 1;  fld(s, 1, 1);
    nv = lk == 1 ? vb_lk1(ent, dim) : (uint64_t) ent * dim;
    if (nv > (s->z.n * 8 - s->z.at) / vb) s->z.bad = 1;
    for (; nv && !s->z.bad; nv--) fld(s, (int) vb, (int) vb);
  }
  s->dim[j] = dim;  s->ent[j] = ent;  s->look[j] = (u8) lk;
}

static void book_id(sw * s, u32 j) {
  const u16 * lib = WEM_LIB[s->lib];
  const u8 * b = s->z.b;
  sz n = s->z.n, at = s->z.at;
  u32 id, k;
  if (s->tow) {
    for (id = 0; id < WEM_NBOOK; id++) {
      const u8 * d = vd_entry(lib[id], &k);
      if (vd_same(b, n, at, d, k)) break;
    }
    if (id == WEM_NBOOK) { s->z.bad = 1;  return; }
    put(&s->z, 10, id);  s->z.at += k;
    return;
  }
  id = get(&s->z, 10);
  if (s->z.bad || id >= WEM_NBOOK) { s->z.bad = 1;  return; }
  s->z.b = vd_entry(lib[id], &k);  s->z.n = (k + 7) / 8;  s->z.at = 0;
  s->bk = B_COPY;  book(s, j);  s->bk = B_ID;
  if (s->z.at != k) s->z.bad = 1;
  s->z.b = b;  s->z.n = n;  s->z.at = at + 10;
}

static int parts(const sw * s, u32 cb, u32 ncl) {
  uint64_t v = 1;
  u32 i;
  if (s->tow) return 1;
  if (!s->dim[cb]) return 0;
  Fi(s->dim[cb], if ((v *= ncl) > s->ent[cb]) return 0);
  return 1;
}

static void floors(sw * s) {
  u32 i, j, k, np, mc, sub, rb, cls[32], cd[16];
  s->nfl = fld(s, 6, 6) + 1;
  for (i = 0; i < s->nfl && !s->z.bad; i++) {
    fix(s, 16, 1);
    np = fld(s, 5, 5);  mc = 0;
    Fj(np, cls[j] = fld(s, 4, 4);  mc = MAX(mc, cls[j] + 1));
    Fj(mc,
      cd[j] = fld(s, 3, 3) + 1;  sub = fld(s, 2, 2);
      if (sub) lim(s, fld(s, 8, 8), s->nbk);
      Fk(1u << sub, lim(s, fld(s, 8, 8), s->nbk + 1)));
    fld(s, 2, 2);  rb = fld(s, 4, 4);
    Fj(np, Fk(cd[cls[j]], fld(s, (int) rb, (int) rb)));
  }
}

static void residues(sw * s) {
  u32 i, j, k, ncl, cb, b, c[64];
  s->nrs = fld(s, 6, 6) + 1;
  for (i = 0; i < s->nrs && !s->z.bad; i++) {
    lim(s, fld(s, s->strip ? 2 : 16, 16), 3);
    fld(s, 24, 24);  fld(s, 24, 24);  fld(s, 24, 24);
    ncl = fld(s, 6, 6) + 1;  cb = lim(s, fld(s, 8, 8), s->nbk);
    if (!s->z.bad && !parts(s, cb, ncl)) s->z.bad = 1;
    Fj(ncl, c[j] = fld(s, 3, 3);  if (fld(s, 1, 1)) c[j] |= fld(s, 5, 5) << 3);
    Fj(ncl, Fk(8,
      if (!(c[j] >> k & 1)) continue;
      b = lim(s, fld(s, 8, 8), s->nbk);
      if (!s->tow && !s->look[b]) s->z.bad = 1));
  }
}

static void mappings(sw * s) {
  u32 i, j, sub, n, m, a;
  int b = (int) blr_ilog(s->ch - 1);
  s->nmp = fld(s, 6, 6) + 1;
  for (i = 0; i < s->nmp && !s->z.bad; i++) {
    fix(s, 16, 0);
    sub = fld(s, 1, 1) ? fld(s, 4, 4) + 1 : 1;
    if (fld(s, 1, 1)) {
      n = fld(s, 8, 8) + 1;
      Fj(n,
        m = fld(s, b, b);  a = fld(s, b, b);
        if (m == a || m >= s->ch || a >= s->ch) s->z.bad = 1);
    }
    if (fld(s, 2, 2)) s->z.bad = 1;
    if (sub > 1) Fj(s->ch, lim(s, fld(s, 4, 4), sub));
    Fj(sub,
      fld(s, 8, 8);  lim(s, fld(s, 8, 8), s->nfl);
      lim(s, fld(s, 8, 8), s->nrs));
  }
}

static void modes(sw * s) {
  u32 i;
  s->nmd = fld(s, 6, 6) + 1;
  Fi(s->nmd,
    s->bf[i] = (u8) fld(s, 1, 1);  fix(s, 16, 0);  fix(s, 16, 0);
    lim(s, fld(s, 8, 8), s->nmp));
  fix(s, 1, 1);
}

static u8 * walk(sw * s, const u8 * in, sz n, int tow, int st, u32 ch,
                 sz * outn) {
  static const char VB[] = "\5vorbis";
  u32 i;
  memset(s, 0, sizeof *s);
  s->z.b = in;  s->z.n = n;  s->tow = tow;  s->ch = ch;
  s->bk = st == WS_INLINE ? B_PACK : st >= WS_STD ? B_ID : B_COPY;
  s->strip = st >= WS_INLINE;  s->lib = st == WS_AOTUV;
  Fi(7, cst(s, 8, (u8) VB[i]));
  s->nbk = fld(s, 8, 8) + 1;
  for (i = 0; i < s->nbk && !s->z.bad; i++)
    if (s->bk == B_ID) book_id(s, i);
    else book(s, i);
  cst(s, 6, 0);  cst(s, 16, 0);
  floors(s);  residues(s);  mappings(s);  modes(s);
  i = (u32) (s->z.n * 8 - s->z.at);
  if (i >= 8 || (tow && get(&s->z, (int) i))) s->z.bad = 1;
  *outn = (s->z.op + 7) / 8;
  if (s->z.bad) { xfree(s->z.o);  return NULL; }
  return s->z.o ? s->z.o : xcalloc(1, 1);
}

static int mbits(const sw * s) {
  return s->nmd ? (int) blr_ilog(s->nmd - 1) : 0;
}

static int mode_of(const sw * s, const u8 * p, int mod) {
  return (p[0] >> !mod) & ((1 << mbits(s)) - 1);
}

static int scan(const wem_info * w, const sw * s, const u8 * d,
                const sz * po) {
  sz i;
  int std = 1, mod = 1,
      def = w->hs == 2 && w->bs[0] != w->bs[1] && w->sig != 0x4A &&
            w->sig != 0x4B && w->sig != 0x69 && w->sig != 0x70;
  for (i = w->nh; i < w->n; i++) {
    const u8 * p = d + po[i];
    if (p[0] & 1 || (u32) mode_of(s, p, 0) >= s->nmd) std = 0;
    if ((u32) mode_of(s, p, 1) >= s->nmd) mod = 0;
  }
  return std == mod ? def : mod;
}

static sz w2s(bio * z, const sw * s, const u8 * p, sz n, int prev, int next) {
  int mb = mbits(s);
  sz at = z->op;
  u32 m;
  z->b = p;  z->n = n;  z->at = 0;
  put(z, 1, 0);  m = get(z, mb);  put(z, mb, m);
  if (s->bf[m]) { put(z, 1, (u32) prev);  put(z, 1, (u32) next); }
  copy(z, n * 8 - (sz) mb);
  z->op = (z->op + 7) & ~(sz) 7;
  return (z->op - at) / 8;
}

static sz s2w(bio * z, const sw * s, const u8 * p, sz n) {
  int mb = mbits(s);
  sz at = z->op;
  u32 m;
  FATAL_UNLESS(n >= 2 && s->nmd, "corrupt Wwise archive");
  z->b = p;  z->n = n;  z->at = 1;
  m = get(z, mb);  put(z, mb, m);
  if (s->bf[m]) z->at += 2;
  copy(z, (n - 1) * 8 - (sz) mb);
  FATAL_UNLESS(!z->bad, "corrupt Wwise archive");
  z->op = (z->op + 7) & ~(sz) 7;
  return (z->op - at) / 8;
}

static void heads(const sw * s, int b0, int b1, int mod, int hs, int be,
                  const u8 * d, const sz * po, const sz * pl, sz n, sz nh,
                  u8 * hx) {
  sz i;
  u32 g = 0, prev = 0, cur;
  Fi(n,
    u8 * x = hx + i * (sz) hs;
    wrn(x, (u32) pl[i], hs == 8 ? 4 : 2, be);
    if (hs < 6) continue;
    if (i >= nh) {
      cur = 1u << (s->bf[mode_of(s, d + po[i], mod)] ? b1 : b0);
      g += prev ? prev / 4 + cur / 4 : 0;  prev = cur;
    }
    wrn(x + hs - 4, i < nh ? 0 : g, 4, be));
}

static void app(bio * z, const u8 * p, sz n) {
  room(z, z->op / 8 + n + 1);
  if (n) memcpy(z->o + z->op / 8, p, n);
  z->op += n * 8;
}

static void add(wem_info * w, sz off, sz len) {
  sz c = w->cap;
  w->off = xgrow(w->off, &w->cap, w->n + 1, sizeof *w->off, 256);
  w->len = xgrow(w->len, &c, w->n + 1, sizeof *w->len, 256);
  w->off[w->n] = off;  w->len[w->n++] = len;
}

static int no(wem_info * w, const char * why) {
  w->why = why;
  return 0;
}

int wem_sniff(const u8 * b, sz n) {
  sz at = 12;
  u32 c = 0, k;
  int be;
  if (n < 20 || (memcmp(b, "RIFF", 4) && memcmp(b, "RIFX", 4)) ||
      memcmp(b + 8, "WAVE", 4)) return 0;
  be = b[3] == 'X';
  while (at + 8 <= n) {
    k = r32(b + at + 4, be);
    if (!memcmp(b + at, "fmt ", 4) && at + 10 <= n) {
      c = r16(b + at + 8, be);
      if (c == 0xFFFF || c == 0x3040 || c == 0x3041) return 1;
    }
    if (!memcmp(b + at, "data", 4))
      return c && at + 12 <= n && !memcmp(b + at + 8, "OggS", 4);
    if (k > n - at - 8) return 0;
    at += 8 + k;
  }
  return 0;
}

static u32 coupled(u32 ch, u32 mask) {
  static const u8 PAIR[3] = { 0, 4, 9 };
  u32 n = 0, i;
  if (ch <= 2) return ch - 1;
  if ((mask & 0xFF) != ch || (mask >> 8 & 15) != 1) return 0;
  mask >>= 12;
  Fi(3, n += (mask >> PAIR[i] & 3) == 3);
  return MIN(n, ch / 2);
}

static int opus(wem_info * w, blr_file * f, const u8 * fm, sz fn, sz so,
                sz sn, sz d0, sz de, int be) {
  sz i, at = d0, k;
  u8 * t;
  if (fn < 0x24 || !so) return no(w, "no Opus seek table");
  if (!w->ch || w->ch > 255 || (w->ch > 2 && fm[0x23] != 1))
    return no(w, "unsupported Opus channel layout");
  w->codec = WEM_OPUS;  w->pre = r16(fm + 0x20, be);
  w->mask = r32(fm + 0x14, be);
  add(w, so, sn);  w->nh = 1;
  t = xmalloc(sn + 1);
  bf_read(f, so, t, sn);
  for (i = 0; i + 2 <= sn; i += 2) {
    k = r16(t + i, be);
    if (k > de - at) break;
    add(w, at, k);  at += k;
  }
  xfree(t);
  if (w->n - w->nh == sn / 2 && !(sn & 1)) w->flags |= WEM_FSEEK;
  return w->n > w->nh ? 1 : no(w, "no Opus packets");
}

static int pkt(wem_info * w, blr_file * f, sz * at, sz de) {
  u8 h[4];
  sz k;
  if (de - *at < (sz) w->hs) return 0;
  bf_read(f, *at, h, w->hs == 8 ? 4 : 2);
  k = w->hs == 8 ? r32(h, w->flags & WEM_FBE) : r16(h, w->flags & WEM_FBE);
  if (!k || k > de - *at - (sz) w->hs) return 0;
  add(w, *at + (sz) w->hs, k);
  *at += (sz) w->hs + k;
  return 1;
}

static int vorbis(wem_info * w, blr_file * f, const u8 * fm, sz fn, sz vo,
                  sz vn, sz d0, sz de, sz skip) {
  u8 v[0x34];
  sz so, ao, at, i;
  int be = (w->flags & WEM_FBE) != 0, tri = vn == 0x28 || vn == 0x2C;
  memset(v, 0, sizeof v);
  if (vo) {
    if (!tri && vn != 0x2A && vn != 0x32 && vn != 0x34)
      return no(w, "unknown Vorbis header");
    bf_read(f, vo, v, vn);
    w->hs = tri ? 8 : vn == 0x2A ? 2 : 6;
  } else {
    if (fn != 0x42 || r16(fm + 0x10, be) != 0x30)
      return no(w, "unknown Vorbis header");
    memcpy(v, fm + 0x18, 0x2A);  w->ext = 1;  w->hs = 2;
  }
  w->codec = WEM_VORBIS;
  if (w->hs == 2) {
    so = r32(v + 0x10, be);  ao = r32(v + 0x14, be);
    w->sig = (int) r32(v + 4, be);  w->bs[0] = v[0x28];  w->bs[1] = v[0x29];
  } else {
    so = r32(v + 0x18, be);  ao = r32(v + 0x1C, be);
    w->bs[0] = v[0x30];  w->bs[1] = v[0x31];
  }
  if (!w->ext) skip = 0;
  if (so > de - d0 || skip > de - d0 - so || ao > de - d0)
    return no(w, "invalid packet offsets");
  at = d0 + so + skip;
  w->nh = tri ? 3 : 1;
  Fi(w->nh, if (!pkt(w, f, &at, de)) return no(w, "truncated setup"));
  if (d0 + ao < at) return no(w, "audio overlaps the setup");
  at = d0 + ao;
  while (pkt(w, f, &at, de)) {}
  if (w->n == w->nh) return no(w, "no audio packets");
  if (!tri && (w->bs[0] < 6 || w->bs[1] < w->bs[0] || w->bs[1] > 13))
    return no(w, "invalid block sizes");
  if (!tri && (!w->ch || w->ch > 255 || !w->rate))
    return no(w, "invalid channels or rate");
  return 1;
}

int wem_parse(blr_file * f, wem_info * w) {
  u8 h[12], c[8], fm[0x44];
  sz at = 12, fo = 0, fn = 0, vo = 0, vn = 0, d0 = 0, de = 0, so = 0, sn = 0,
     mo = 0, mn = 0, skip = 0, k, o;
  int be;
  u32 codec;
  memset(w, 0, sizeof *w);
  if (f->len < 20) return no(w, "truncated header");
  bf_read(f, 0, h, 12);
  if ((memcmp(h, "RIFF", 4) && memcmp(h, "RIFX", 4)) ||
      memcmp(h + 8, "WAVE", 4))
    return no(w, "not a RIFF file");
  be = h[3] == 'X';
  while (!d0 && at <= f->len - 8) {
    bf_read(f, at, c, 8);
    k = r32(c + 4, be);  at += 8;
    if (!memcmp(c, "data", 4)) { d0 = at;  de = at + MIN(k, f->len - at); }
    else if (k > f->len - at) return no(w, "truncated chunk");
    else if (!memcmp(c, "fmt ", 4)) { fo = at;  fn = k; }
    else if (!memcmp(c, "vorb", 4)) { vo = at;  vn = k; }
    else if (!memcmp(c, "seek", 4)) { so = at;  sn = k; }
    else if (!memcmp(c, "meta", 4)) { mo = at;  mn = k; }
    at += d0 ? 0 : k;
  }
  if (!fo || !d0 || fn < 0x12) return no(w, "no fmt or data chunk");
  memset(fm, 0, sizeof fm);
  bf_read(f, fo, fm, MIN(fn, sizeof fm));
  codec = r16(fm, be);
  w->ch = r16(fm + 2, be);  w->rate = r32(fm + 4, be);
  w->avg = r32(fm + 8, be);  w->flags = be ? WEM_FBE : 0;
  if (mo && mn >= 8) { bf_read(f, mo + 4, c, 4);  skip = r32(c, be); }
  o = d0 + (codec == 0x3040 && skip <= de - d0 ? skip : 0);
  if (de - o >= 4) {
    bf_read(f, o, c, 4);
    if (!memcmp(c, "OggS", 4)) {
      w->codec = WEM_OGG;  add(w, o, de - o);
      return 1;
    }
  }
  if (codec == 0x3041) return opus(w, f, fm, fn, so, sn, d0, de, be);
  if (codec != 0xFFFF) return no(w, "unsupported codec");
  return vorbis(w, f, fm, fn, vo, vn, d0, de, skip);
}

void wem_free(wem_info * w) {
  xfree(w->off);  xfree(w->len);  xfree(w->hx);
  memset(w, 0, sizeof *w);
}

static void list(sz n, sz nh, int keep, sz * first, sz * count) {
  *first = keep ? 0 : nh;  *count = n - *first;
}

void wem_list(const wem_info * w, sz ** off, sz ** len, sz * n) {
  sz f, k;
  list(w->n, w->nh, w->codec == WEM_OGG ||
       w->flags & (w->codec == WEM_OPUS ? WEM_FSEEK : WEM_FSAME), &f, &k);
  *off = xmalloc((k + 1) * sizeof **off);
  *len = xmalloc((k + 1) * sizeof **len);
  if (k) {
    memcpy(*off, w->off + f, k * sizeof **off);
    memcpy(*len, w->len + f, k * sizeof **len);
  }
  *n = k;
}

static u8 * id_head(const wem_info * w, sz * n) {
  u8 * h = xcalloc(30, 1);
  memcpy(h, "\1vorbis", 7);
  h[11] = (u8) w->ch;  wr32le(h + 12, w->rate);
  wr32le(h + 20, w->avg * 8);
  h[28] = (u8) (w->bs[0] | w->bs[1] << 4);  h[29] = 1;
  *n = 30;
  return h;
}

static const u8 CMT[16] = { 3, 'v', 'o', 'r', 'b', 'i', 's', 0, 0, 0, 0,
                            0, 0, 0, 0, 1 };

static int pick(const wem_info * w, const u8 * in, sz n, int k) {
  static const u8 ORD[3][3] = {
    { WS_STD, WS_AOTUV, WS_INLINE }, { WS_INLINE, WS_STD, WS_AOTUV },
    { WS_AOTUV, WS_STD, WS_INLINE } };
  if (n >= 4 && in[1] == 0x42 && in[2] == 0x43 && in[3] == 0x56) {
    if (!k) return WS_FULL;
    k--;
  }
  return k < 3 ? ORD[w->ext ? 2 : n > 0x200][k] : -1;
}

static u8 * vorbis_ogg(wem_info * w, blr_file * f, sz * outn) {
  sz i, tot = 0, sn = 0, wn, hn, n = w->n, nh = w->nh, first, cnt;
  sz * po = xmalloc((n + 1) * sizeof *po), * ol = xmalloc((n + 1) * sizeof *ol),
     * oo = xmalloc((n + 1) * sizeof *oo);
  u8 * d, * S = NULL, * W, * id, * hdr, * ogg;
  int st = WS_TRIAD, k, mod, tri = nh == 3;
  bio z;
  sw s, r;
  mkv_track t;
  Fi(n, po[i] = tot;  tot += w->len[i]);
  d = xmalloc(tot + 1);
  Fi(n, bf_read(f, w->off[i], d + po[i], w->len[i]));
  if (tri) {
    if (w->len[0] < 30) {
      xfree(d);  xfree(po);  xfree(ol);  xfree(oo);
      FATAL_CODE(BLR_EXIT_REFUSED, "invalid Vorbis identification header");
    }
    w->bs[0] = d[28] & 15;  w->bs[1] = d[28] >> 4;
    W = walk(&s, d + po[2], w->len[2], 1, WS_FULL, d[11], &wn);
    if (!W) memset(&s, 0, sizeof s);
    xfree(W);
    w->flags |= WEM_FSAME;
  } else {
    for (k = 0; !S && (st = pick(w, d + po[0], w->len[0], k)) >= 0; k++)
      S = walk(&s, d + po[0], w->len[0], 0, st, w->ch, &sn);
    if (!S) {
      xfree(d);  xfree(po);  xfree(ol);  xfree(oo);
      FATAL_CODE(BLR_EXIT_REFUSED, "cannot read the Wwise Vorbis setup");
    }
    W = walk(&r, S, sn, 1, st, w->ch, &wn);
    if (!W) {
      xfree(S);  xfree(d);  xfree(po);  xfree(ol);  xfree(oo);
      FATAL_CODE(BLR_EXIT_REFUSED, "unsupported Wwise Vorbis setup");
    }
    if (wn == w->len[0] && !memcmp(W, d + po[0], wn)) w->flags |= WEM_FSAME;
    xfree(W);
  }
  mod = s.nmd ? scan(w, &s, d, po) : 0;
  w->flags |= st | (mod ? WEM_FMOD : 0);
  memset(&z, 0, sizeof z);
  for (i = nh; i < n; i++) {
    oo[i] = z.op / 8;
    if (!mod) { app(&z, d + po[i], w->len[i]);  ol[i] = w->len[i];  continue; }
    ol[i] = w2s(&z, &s, d + po[i], w->len[i],
                i > nh && s.bf[mode_of(&s, d + po[i - 1], 1)],
                i + 1 < n && s.bf[mode_of(&s, d + po[i + 1], 1)]);
  }
  if (tri) {
    hn = po[3];  hdr = xmalloc(hn + 1);  memcpy(hdr, d, hn);
    Fi(3, t.hlen[i] = w->len[i]);
  } else {
    id = id_head(w, &t.hlen[0]);  t.hlen[1] = sizeof CMT;  t.hlen[2] = sn;
    hn = t.hlen[0] + t.hlen[1] + t.hlen[2];  hdr = xmalloc(hn);
    memcpy(hdr, id, t.hlen[0]);  memcpy(hdr + t.hlen[0], CMT, sizeof CMT);
    memcpy(hdr + t.hlen[0] + t.hlen[1], S, sn);
    xfree(id);
  }
  t.codec = MKV_VORBIS;  t.nh = 3;  t.hdr = hdr;  t.hoff = t.hend = 0;
  ogg = mkv_ogg_mem(&t, z.o, oo + nh, ol + nh, n - nh, outn);
  list(n, nh, (w->flags & WEM_FSAME) != 0, &first, &cnt);
  w->hx = xmalloc(cnt * (sz) w->hs + 1);
  heads(&s, w->bs[0], w->bs[1], mod, w->hs, (w->flags & WEM_FBE) != 0, d,
        po + first, w->len + first, cnt, nh - first, w->hx);
  xfree(z.o);  xfree(hdr);  xfree(S);  xfree(d);  xfree(po);  xfree(ol);
  xfree(oo);
  return ogg;
}

static u8 * opus_head(u32 ch, u32 pre, u32 mask, sz * n) {
  u8 * h = xcalloc(21 + 255, 1);
  u32 cp = coupled(ch, mask), i;
  memcpy(h, "OpusHead", 8);  h[8] = 1;  h[9] = (u8) ch;
  h[10] = (u8) pre;  h[11] = (u8) (pre >> 8);  wr32le(h + 12, 48000);
  *n = 19;
  if (ch <= 2) return h;
  h[18] = 1;  h[19] = (u8) (ch - cp);  h[20] = (u8) cp;
  Fi(ch, h[21 + i] = (u8) i);
  *n = 21 + ch;
  return h;
}

u8 * wem_ogg(wem_info * w, blr_file * f, sz * outn) {
  mkv_track t;
  u8 * r;
  if (w->codec == WEM_VORBIS) return vorbis_ogg(w, f, outn);
  w->hs = 0;
  if (w->codec == WEM_OGG) {
    r = xmalloc(w->len[0] + 1);
    bf_read(f, w->off[0], r, w->len[0]);
    *outn = w->len[0];
    return r;
  }
  memset(&t, 0, sizeof t);
  t.codec = MKV_OPUS;  t.nh = 1;
  t.hdr = opus_head(w->ch, w->pre, w->mask, &t.hlen[0]);
  r = mkv_ogg(&t, f, w->off + 1, w->len + 1, w->n - 1, outn);
  xfree(t.hdr);
  return r;
}

void wem_back(int codec, int flags, int hs, const u8 * ogg, sz oggn,
              u8 ** data, sz ** len, sz * n, u8 ** hx) {
  u8 * d, * W = NULL;
  sz * pl, * po, * ol, np, i, k = 0, m = 0, nh, wn = 0;
  int st = flags & WEM_FST, be = (flags & WEM_FBE) != 0,
      mod = codec == WEM_VORBIS && flags & WEM_FMOD;
  bio z;
  sw s;
  *hx = NULL;
  if (codec == WEM_OGG) {
    *data = xmalloc(oggn + 1);  memcpy(*data, ogg, oggn);
    *len = xmalloc(sizeof **len);  **len = oggn;  *n = 1;
    return;
  }
  FATAL_UNLESS(mkv_ogg_read(ogg, oggn, &d, &pl, &np) &&
               np > (codec == WEM_OPUS ? 2u : 3u) &&
               (codec == WEM_OPUS || pl[0] >= 30), "corrupt Wwise archive");
  po = xmalloc((np + 1) * sizeof *po);  ol = xmalloc((np + 1) * sizeof *ol);
  Fi(np, po[i] = k;  k += pl[i]);
  memset(&z, 0, sizeof z);
  memset(&s, 0, sizeof s);
  nh = codec == WEM_OPUS ? 2 : 3;
  if (codec == WEM_OPUS && flags & WEM_FSEEK) {
    room(&z, 2 * (np - 2) + 1);
    for (i = 2; i < np; i++) wrn(z.o + 2 * (i - 2), (u32) pl[i], 2, be);
    z.op = 16 * (np - 2);  ol[m++] = 2 * (np - 2);
  }
  if (codec == WEM_VORBIS) {
    W = walk(&s, d + po[2], pl[2], 1, st == WS_TRIAD ? WS_FULL : st, d[11],
             &wn);
    FATAL_UNLESS(W || st == WS_TRIAD, "corrupt Wwise archive");
    if (!W) memset(&s, 0, sizeof s);
    if (st == WS_TRIAD) { Fi(3, app(&z, d + po[i], pl[i]);  ol[m++] = pl[i]); }
    else if (flags & WEM_FSAME) { app(&z, W, wn);  ol[m++] = wn; }
    xfree(W);
  }
  k = m;
  for (i = nh; i < np; i++)
    if (mod) ol[m++] = s2w(&z, &s, d + po[i], pl[i]);
    else { app(&z, d + po[i], pl[i]);  ol[m++] = pl[i]; }
  if (codec == WEM_VORBIS && hs) {
    po[0] = 0;
    Fi(m, if (i) po[i] = po[i - 1] + ol[i - 1]);
    *hx = xmalloc(m * (sz) hs + 1);
    heads(&s, d[28] & 15, d[28] >> 4, mod, hs, be, z.o, po, ol, m, k, *hx);
  }
  xfree(d);  xfree(pl);  xfree(po);
  *data = z.o ? z.o : xmalloc(1);  *len = ol;  *n = m;
}

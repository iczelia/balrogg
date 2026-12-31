/*  Copyright (C) 2026-2027 Kamila Szewczyk

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, version 3.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <http://www.gnu.org/licenses/>.

    The zig-zag order, mode alphabets, token extra bits and run length
    tables in this file are from libtheora, https://www.theora.org, and use
    the 3-clause BSD license in src/theora/COPYING:

    Copyright (C) 2002-2009 Xiph.org Foundation  */

#include "theora/th.h"

const u8 TH_ZZ[64] = {
  0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5,
  12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28,
  35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
  58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63
};

const u8 TH_MODES[7][8] = {
  { TM_LAST, TM_LAST2, TM_MV, TM_NOMV, TM_INTRA, TM_GOLD, TM_GOLDMV, TM_FOUR },
  { TM_LAST, TM_LAST2, TM_NOMV, TM_MV, TM_INTRA, TM_GOLD, TM_GOLDMV, TM_FOUR },
  { TM_LAST, TM_MV, TM_LAST2, TM_NOMV, TM_INTRA, TM_GOLD, TM_GOLDMV, TM_FOUR },
  { TM_LAST, TM_MV, TM_NOMV, TM_LAST2, TM_INTRA, TM_GOLD, TM_GOLDMV, TM_FOUR },
  { TM_NOMV, TM_LAST, TM_LAST2, TM_MV, TM_INTRA, TM_GOLD, TM_GOLDMV, TM_FOUR },
  { TM_NOMV, TM_GOLD, TM_LAST, TM_LAST2, TM_MV, TM_INTRA, TM_GOLDMV, TM_FOUR },
  { TM_NOMV, TM_INTRA, TM_MV, TM_LAST, TM_LAST2, TM_GOLD, TM_GOLDMV, TM_FOUR }
};

static const u8 XBITS[TH_NTOK] = {
  0, 0, 0, 2, 3, 4, 12, 3, 6, 0, 0, 0, 0, 1, 1, 1,
  1, 2, 3, 4, 5, 6, 10, 1, 1, 1, 1, 1, 3, 4, 2, 3
};

#define LONGRUN 4129
#define EOBMAX  4095

typedef struct { const u8 * b;  sz n, at;  uint64_t w;  int have;  sz used; } tbr;

static void br_init(tbr * r, const u8 * b, sz n) {
  r->b = b;  r->n = n;  r->at = 0;  r->w = 0;  r->have = 0;  r->used = 0;
}

static INLINE void br_fill(tbr * r) {
  while (r->have <= 56) {
    r->w |= (uint64_t) (r->at < r->n ? r->b[r->at] : 0) << (56 - r->have);
    r->at++;  r->have += 8;
  }
}

static INLINE u32 br_get(tbr * r, int k) {
  u32 v;
  if (!k) return 0;
  if (r->have < k) br_fill(r);
  v = (u32) (r->w >> (64 - k));
  r->w <<= k;  r->have -= k;  r->used += (sz) k;
  return v;
}

static int br_over(const tbr * r) { return r->used > r->n * 8; }

typedef struct { th_frame * f;  uint64_t w;  int have; } tbw;

static NOINLINE void bw_grow(th_frame * f) {
  f->out = xgrow(f->out, &f->cout, f->nout + 8, 1, 4096);
}

static INLINE void bw_put(tbw * o, u32 v, int k) {
  o->w = o->w << k | v;  o->have += k;
  if (o->have >= 32) {
    u32 x = (u32) (o->w >> (o->have - 32));
    th_frame * f = o->f;
    u8 * p;
    if (f->nout + 4 > f->cout) bw_grow(f);
    p = f->out + f->nout;
    p[0] = (u8) (x >> 24);  p[1] = (u8) (x >> 16);
    p[2] = (u8) (x >> 8);  p[3] = (u8) x;
    f->nout += 4;  o->have -= 32;
  }
}

static void bw_done(tbw * o) {
  th_frame * f = o->f;
  if (f->nout + 8 > f->cout) bw_grow(f);
  while (o->have > 0) {
    f->out[f->nout++] = (u8) (o->have >= 8 ? o->w >> (o->have - 8)
                                           : o->w << (8 - o->have));
    o->have -= 8;
  }
}

int th_ident(th_setup * s, const u8 * b, sz n) {
  tbr r;
  if (n < 40 || memcmp(b, "\200theora", 7)) return 0;
  br_init(&r, b + 7, n - 7);
  s->ver = br_get(&r, 24);
  s->mbw = (int) br_get(&r, 16);  s->mbh = (int) br_get(&r, 16);
  if (s->ver >= TH_ALPHA) { br_get(&r, 32);  br_get(&r, 32); }
  br_get(&r, 32);  br_get(&r, 32);  br_get(&r, 24);  br_get(&r, 24);
  s->shift = s->pf = 0;
  if (s->ver < TH_ALPHA) s->shift = (int) br_get(&r, 5);
  br_get(&r, 32);  br_get(&r, 6);
  if (s->ver >= TH_ALPHA) {
    s->shift = (int) br_get(&r, 5);  s->pf = (int) br_get(&r, 2);
  }
  return !br_over(&r) && s->ver >> 16 == 3 && s->ver < 0x030300 &&
         s->mbw && s->mbh && s->pf != 1;
}

static int tree(th_huff * h, tbr * r, int depth, u32 code, int * nk, int * nl) {
  int me, k;
  if (depth > 31 || br_over(r)) return INT_MIN;
  if (br_get(r, 1)) {
    int t = (int) br_get(r, 5);
    if (++*nl > TH_NTOK) return INT_MIN;
    if (h->len[t] == 255) { h->len[t] = (u8) depth;  h->code[t] = code; }
    return ~t;
  }
  if (*nk >= TH_NTOK) return INT_MIN;
  me = (*nk)++;
  Fk(2,
    int c = tree(h, r, depth + 1, code << 1 | (u32) k, nk, nl);
    if (c == INT_MIN) return c;
    h->kid[me][k] = (i16) c);
  return me;
}

static int huff_read(th_huff * h, tbr * r) {
  int nk = 0, nl = 0, root;
  memset(h, 0, sizeof *h);
  memset(h->len, 255, sizeof h->len);
  root = tree(h, r, 0, 0, &nk, &nl);
  if (root == INT_MIN) return 0;
  h->single = root < 0 ? ~root : -1;
  return 1;
}

static void matrix(u16 * q, const u8 * a, const u8 * b, int e, int size,
                   u32 dc, u32 ac, int inter) {
  int i;
  Fi(64,
    int z = TH_ZZ[i];
    u32 m = ((u32) (2 * (size - e)) * a[z] + (u32) (2 * e) * b[z] + (u32) size)
            / (u32) (2 * size);
    u32 v = MIN((i ? ac : dc) * m / 100 * 4, 4096);
    q[i] = (u16) MAX(v, 8u << (inter + !i)));
}

static void code_of(th_huff * h, int k, int depth, u32 code) {
  int j;
  if (k < 0) { h->len[~k] = (u8) depth;  h->code[~k] = code;  return; }
  Fj(2, code_of(h, h->kid[k][j], depth + 1, code << 1 | (u32) j));
}

static int huff_count(th_huff * h, tbr * r) {
  struct { u32 w;  int id; } q[TH_NTOK], x;
  int n = 0, i, k = TH_NTOK - 1, root;
  memset(h, 0, sizeof *h);
  Fi(TH_NTOK,
    int j = 0;
    x.w = br_get(r, 16);  x.w = MAX(x.w, 1);  x.id = ~i;
    while (j < n && q[j].w < x.w) j++;
    memmove(q + j + 1, q + j, (sz) (n++ - j) * sizeof *q);
    q[j] = x);
  while (n > 1) {
    int j = 0;
    h->kid[--k][0] = (i16) q[0].id;  h->kid[k][1] = (i16) q[1].id;
    x.w = q[0].w + q[1].w;  x.id = k;
    n -= 2;
    memmove(q, q + 2, (sz) n * sizeof *q);
    while (j < n && q[j].w < x.w) j++;
    memmove(q + j + 1, q + j, (sz) (n++ - j) * sizeof *q);
    q[j] = x;
  }
  root = q[0].id;
  code_of(h, root, 0, 0);
  h->single = -1;
  return root == 0;
}

static int huff_make(th_huff * h, tbr * r, int count) {
  int i, j;
  if (!(count ? huff_count(h, r) : huff_read(h, r))) return 0;
  Fi(TH_NTOK,
    int l = h->len[i];
    if (l < 1 || l > 8) continue;
    Fj(1 << (8 - l), h->lut[(h->code[i] << (8 - l)) + (u32) j] =
                       (u16) (l << 8 | i)));
  return 1;
}

typedef struct { u8 size[64], cnt;  u16 idx[65]; } qrange;

static int ranges(qrange * w, tbr * r, int nbm, int old) {
  int i, k, nb = (int) blr_ilog((u32) nbm - 1), q;
  Fi(6,
    qrange * g = w + i;
    if (i && !br_get(r, 1)) {
      int from = i > 2 && br_get(r, 1) ? i - 3 : i - 1;
      *g = w[from];
      continue;
    }
    k = q = 0;
    if ((g->idx[0] = (u16) br_get(r, nb)) >= nbm) return 0;
    while (q < 63) {
      int z = (int) br_get(r, (int) blr_ilog((u32) (62 + old - q))) + 1;
      if (z > 63 - q) return 0;
      g->size[k++] = (u8) z;  q += z;
      if ((g->idx[k] = (u16) br_get(r, nb)) >= nbm) return 0;
    }
    g->cnt = (u8) k);
  return 1;
}

static int tables(th_setup * s, const u8 * b, sz n, int old) {
  tbr r;
  u8 * bm;
  qrange w[6];
  int i, k, nb, nbm, ok = 0, one = s->ver < TH_ONE, alpha = s->ver < TH_ALPHA;
  br_init(&r, b, n);
  if (one) br_get(&r, 4);
  memset(s->lf, 0, sizeof s->lf);
  nb = alpha ? 0 : (int) br_get(&r, 3);
  Fi(64, s->lf[i] = (u8) br_get(&r, nb));
  nb = alpha ? 16 : (int) br_get(&r, 4) + 1;
  Fi(64, s->ac[i] = (u16) br_get(&r, nb));
  nb = alpha ? 16 : (int) br_get(&r, 4) + 1;
  Fi(64, s->dc[i] = (u16) br_get(&r, nb));
  nbm = alpha ? 3 : (int) br_get(&r, 9) + 1;
  bm = xmalloc((sz) nbm * 64);
  Fi(nbm * 64, bm[i] = (u8) br_get(&r, 8));
  if (one) {
    memset(w, 0, sizeof w);
    Fi(6, w[i].cnt = 1;  w[i].size[0] = 63;
       w[i].idx[0] = w[i].idx[1] = (u16) (i > 2 ? 2 : i > 0));
  } else if (!ranges(w, &r, nbm, old)) goto out;
  Fi(6,
    int q = 0;
    Fk(w[i].cnt,
      int z = w[i].size[k], e;
      for (e = 0; e <= z; e++)
        matrix(s->qm[i / 3][i % 3][q + e], bm + 64 * w[i].idx[k],
               bm + 64 * w[i].idx[k + 1], e, z, s->dc[q + e], s->ac[q + e],
               i / 3);
      q += z));
  Fi(TH_NHUF, if (!huff_make(s->h + i, &r, one)) goto out);
  ok = !br_over(&r);
out:
  xfree(bm);
  return ok;
}

int th_tables(th_setup * s, const u8 * b, sz n) {
  if (s->ver < TH_ONE) return n > 32 && tables(s, b + 32, n - 32, 0);
  if (n < 8 || memcmp(b, "\202theora", 7)) return 0;
  return tables(s, b + 7, n - 7, 0) || tables(s, b + 7, n - 7, 1);
}

int th_size(th_setup * s, sz most) {
  uint64_t nf = 0;
  int k;
  Fk(3,
    s->nh[k] = s->mbw * (k && !(s->pf & 1) ? 1 : 2);
    s->nv[k] = s->mbh * (k && !(s->pf & 2) ? 1 : 2);
    nf += (uint64_t) s->nh[k] * (uint64_t) s->nv[k]);
  if (nf > most) return 0;
  s->at0[0] = s->sbat[0] = 0;
  Fk(3,
    s->at0[k + 1] = s->at0[k] + s->nh[k] * s->nv[k];
    s->sbat[k + 1] = s->sbat[k] + ((s->nh[k] + 3) >> 2) * ((s->nv[k] + 3) >> 2));
  s->nf = s->at0[3];  s->nsb = s->sbat[3];  s->nmb = s->mbw * s->mbh;
  return 1;
}

int th_geom(th_setup * s, sz most) {
  static const u8 HX[16] = { 0, 1, 1, 0, 0, 0, 1, 1, 2, 2, 3, 3, 3, 2, 2, 3 },
                  HY[16] = { 0, 0, 1, 1, 2, 3, 3, 2, 2, 3, 3, 2, 1, 1, 0, 0 };
  int p, x, y, k, sb = 0, mb = 0, * o;
  if (!th_size(s, most)) return 0;
  s->hil = xmalloc((sz) s->nsb * 16 * sizeof *s->hil);
  s->mbseq = xmalloc((sz) s->nmb * sizeof *s->mbseq);
  o = s->hil;
  for (p = 0; p < 3; p++)
    for (y = 0; y < s->nv[p]; y += 4)
      for (x = 0; x < s->nh[p]; x += 4, sb++) {
        Fk(16,
          int a = x + HX[k], b = y + HY[k];
          *o++ = a < s->nh[p] && b < s->nv[p] ? s->at0[p] + b * s->nh[p] + a : -1);
        if (p) continue;
        Fk(4,
          int a = x / 2 + (k >> 1), b = y / 2 + ((k ^ k >> 1) & 1);
          if (a < s->mbw && b < s->mbh) s->mbseq[mb++] = b * s->mbw + a);
      }
  return 1;
}

void th_setup_free(th_setup * s) {
  xfree(s->hil);  xfree(s->mbseq);
  s->hil = s->mbseq = NULL;
}

void th_frame_init(th_frame * f, const th_setup * s) {
  sz nf = (sz) s->nf;
  memset(f, 0, sizeof *f);
  f->cod = xcalloc(nf, 1);  f->qi = xcalloc(nf, 1);
  f->tis = xcalloc(nf, 1);  f->pend = xcalloc(nf, 1);
  f->mode = xcalloc((sz) s->nmb, 1);  f->sbk = xcalloc((sz) s->nsb, 1);
  f->mv = xcalloc((sz) s->at0[1], 2);
  f->head = xmalloc(nf * sizeof *f->head);
  f->tail = xmalloc(nf * sizeof *f->tail);
  f->list = xmalloc(nf * sizeof *f->list);
  f->rank = xmalloc(nf * sizeof *f->rank);
}

void th_frame_free(th_frame * f) {
  xfree(f->cod);  xfree(f->qi);  xfree(f->tis);  xfree(f->pend);
  xfree(f->mode);  xfree(f->sbk);  xfree(f->mv);  xfree(f->head);  xfree(f->tail);
  xfree(f->list);  xfree(f->rank);  xfree(f->e);  xfree(f->split);
  xfree(f->out);
  memset(f, 0, sizeof *f);
}

int th_mbblk(const th_setup * s, int mb, int k) {
  int x = mb % s->mbw, y = mb / s->mbw;
  return (2 * y + (k >> 1)) * s->nh[0] + 2 * x + (k & 1);
}

static int long_run(tbr * r) {
  static const u16 BASE[7] = { 1, 2, 4, 6, 10, 18, 34 };
  static const u8 X[7] = { 0, 1, 1, 2, 3, 4, 12 };
  int k = 0;
  while (k < 6 && br_get(r, 1)) k++;
  return BASE[k] + (int) br_get(r, X[k]);
}

static void put_long(tbw * o, int run) {
  if (run < 2) bw_put(o, 0, 1);
  else if (run < 4) bw_put(o, 4u | (u32) (run - 2), 3);
  else if (run < 6) bw_put(o, 12u | (u32) (run - 4), 4);
  else if (run < 10) bw_put(o, 56u | (u32) (run - 6), 6);
  else if (run < 18) bw_put(o, 240u | (u32) (run - 10), 8);
  else if (run < 34) bw_put(o, 992u | (u32) (run - 18), 10);
  else bw_put(o, 63u << 12 | (u32) (run - 34), 18);
}

static int short_run(tbr * r) {
  static const u8 BASE[6] = { 1, 3, 5, 7, 11, 15 }, X[6] = { 1, 1, 1, 2, 2, 4 };
  int k = 0;
  while (k < 5 && br_get(r, 1)) k++;
  return BASE[k] + (int) br_get(r, X[k]);
}

static void put_short(tbw * o, int run) {
  if (run < 3) bw_put(o, (u32) (run - 1), 2);
  else if (run < 5) bw_put(o, 4u | (u32) (run - 3), 3);
  else if (run < 7) bw_put(o, 12u | (u32) (run - 5), 4);
  else if (run < 11) bw_put(o, 56u | (u32) (run - 7), 6);
  else if (run < 15) bw_put(o, 120u | (u32) (run - 11), 7);
  else bw_put(o, 31u << 4 | (u32) (run - 15), 9);
}

typedef struct { int run, bit, full, on; } trl;

static INLINE int rl_long(trl * l, tbr * r) {
  if (!l->on) { l->on = 1;  l->bit = (int) br_get(r, 1);  l->run = long_run(r);
                l->full = l->run == LONGRUN; }
  else if (!l->run) {
    l->bit = l->full ? (int) br_get(r, 1) : !l->bit;
    l->run = long_run(r);  l->full = l->run == LONGRUN;
  }
  l->run--;
  return l->bit;
}

static INLINE void wl_long(trl * l, tbw * o, int bit) {
  if (!l->on) { l->on = 1;  l->bit = bit;  l->run = 0;  bw_put(o, (u32) bit, 1); }
  else if (l->run == LONGRUN) {
    put_long(o, LONGRUN);  bw_put(o, (u32) bit, 1);  l->bit = bit;  l->run = 0;
  } else if (l->bit != bit) { put_long(o, l->run);  l->bit = bit;  l->run = 0; }
  l->run++;
}

static void wl_end(trl * l, tbw * o) { if (l->on) put_long(o, l->run); }

static void flags_read(th_frame * f, const th_setup * s, tbr * r) {
  trl l;
  int i, j, any = 0, full = 0, bit = 0, run = 0, on = 0;
  u8 * t = f->sbk;
  memset(&l, 0, sizeof l);
  Fi(s->nsb, t[i] = (u8) rl_long(&l, r);  any |= t[i];  full |= !t[i]);
  if (full) {
    memset(&l, 0, sizeof l);
    Fi(s->nsb, if (!t[i] && rl_long(&l, r)) t[i] = 2);
  }
  Fi(s->nsb,
    const i32 * o = s->hil + 16 * i;
    int m = t[i];
    Fj(16,
      if (o[j] < 0) continue;
      if (m != 1) { f->cod[o[j]] = m == 2;  continue; }
      if (!run) {
        bit = on ? !bit : (int) br_get(r, 1);  on = 1;  run = short_run(r);
      }
      run--;  f->cod[o[j]] = (u8) bit));
}

static void flags_write(const th_frame * f, const th_setup * s, tbw * o) {
  trl l;
  int i, j, full = 0, bit = 0, run = 0, on = 0;
  const u8 * t = f->sbk;
  memset(&l, 0, sizeof l);
  Fi(s->nsb, wl_long(&l, o, t[i] == 1);  full |= t[i] != 1);
  wl_end(&l, o);
  if (full) {
    memset(&l, 0, sizeof l);
    Fi(s->nsb, if (t[i] != 1) wl_long(&l, o, t[i] == 2));
    wl_end(&l, o);
  }
  Fi(s->nsb,
    const i32 * q = s->hil + 16 * i;
    if (t[i] != 1) continue;
    Fj(16,
      int b;
      if (q[j] < 0) continue;
      b = f->cod[q[j]];
      if (!on) { bw_put(o, (u32) b, 1);  on = 1;  bit = b; }
      else if (b != bit) { put_short(o, MIN(run, 30));  bit = b;  run = 0; }
      run++));
  if (on) put_short(o, MIN(run, 30));
}

static int mb_coded(const th_frame * f, const th_setup * s, int mb) {
  int a = th_mbblk(s, mb, 0), n = s->nh[0];
  return f->cod[a] | f->cod[a + 1] | f->cod[a + n] | f->cod[a + n + 1];
}

static int mvc_read(tbr * r, int raw) {
  int m, k;
  if (raw) { m = (int) br_get(r, 5);  return br_get(r, 1) ? -m : m; }
  k = (int) br_get(r, 3);
  if (k < 3) return k == 2 ? -1 : k;
  if (k < 5) m = k - 1;
  else m = (1 << (k - 3)) + (int) br_get(r, k - 3);
  return br_get(r, 1) ? -m : m;
}

static void mvc_put(tbw * o, int raw, int v) {
  u32 m = (u32) ABS(v), g = v < 0;
  if (raw) bw_put(o, m << 1 | g, 6);
  else if (m < 2) bw_put(o, m ? 1 + g : 0, 3);
  else if (m < 4) bw_put(o, (m + 1) << 1 | g, 4);
  else {
    int k = (int) blr_ilog(m) - 1;
    bw_put(o, (((u32) k + 3) << k | (m - (1u << k))) << 1 | g, k + 4);
  }
}

static int modes_read(th_frame * f, const th_setup * s, tbr * r) {
  int i, k;
  u32 seen = 0;
  f->sch = (int) br_get(r, 3);
  if (f->sch) {
    seen = 255;
    if (f->sch < 7) memcpy(f->alpha, TH_MODES[f->sch - 1], 8);
    else Fi(8, f->alpha[i] = (u8) i);
  } else Fi(8, k = (int) br_get(r, 3);  f->alpha[k] = (u8) i;  seen |= 1u << k);
  if (seen != 255) return 0;
  Fi(s->nmb,
    int m = s->mbseq[i];
    if (!mb_coded(f, s, m)) { f->mode[m] = TM_NOMV;  continue; }
    if (f->sch == 7) k = (int) br_get(r, 3);
    else for (k = 0; k < 7 && br_get(r, 1); k++) ;
    f->mode[m] = f->alpha[k]);
  return 1;
}

static void modes_write(const th_frame * f, const th_setup * s, tbw * o) {
  u8 inv[8];
  int i;
  bw_put(o, (u32) f->sch, 3);
  Fi(8, inv[f->alpha[i] & 7] = (u8) i);
  if (!f->sch) Fi(8, bw_put(o, inv[i], 3));
  Fi(s->nmb,
    int m = s->mbseq[i], k;
    if (!mb_coded(f, s, m)) continue;
    k = inv[f->mode[m]];
    if (f->sch == 7) bw_put(o, (u32) k, 3);
    else if (k == 7) bw_put(o, 127, 7);
    else bw_put(o, (2u << k) - 2, k + 1));
}

static void mv_set(i8 * mv, int nh, int a, int x, int y) {
  int k;
  Fk(4,
    i8 * p = mv + 2 * (a + (k & 1) + (k >> 1) * nh);
    p[0] = (i8) x;  p[1] = (i8) y);
}

static void mvs_pass(th_frame * f, const th_setup * s, tbr * r, tbw * o) {
  int i, k, l1x = 0, l1y = 0, l2x = 0, l2y = 0, nh = s->nh[0], raw = f->mvm;
  Fi(s->nmb,
    int m = s->mbseq[i], a = th_mbblk(s, m, 0), md = f->mode[m], x = 0, y = 0;
    if (!mb_coded(f, s, m)) { mv_set(f->mv, nh, a, 0, 0);  continue; }
    switch (md) {
    case TM_FOUR:
      Fk(4,
        int b = a + (k & 1) + (k >> 1) * nh;
        i8 * p = f->mv + 2 * b;
        if (!f->cod[b]) { p[0] = p[1] = 0;  continue; }
        if (r) { p[0] = (i8) mvc_read(r, raw);  p[1] = (i8) mvc_read(r, raw); }
        else { mvc_put(o, raw, p[0]);  mvc_put(o, raw, p[1]); }
        x = p[0];  y = p[1]);
      l2x = l1x;  l2y = l1y;  l1x = x;  l1y = y;
      continue;
    case TM_MV: case TM_GOLDMV:
      if (r) { x = mvc_read(r, raw);  y = mvc_read(r, raw); }
      else {
        x = f->mv[2 * a];  y = f->mv[2 * a + 1];
        mvc_put(o, raw, x);  mvc_put(o, raw, y);
      }
      if (md == TM_MV) { l2x = l1x;  l2y = l1y;  l1x = x;  l1y = y; }
      break;
    case TM_LAST: x = l1x;  y = l1y;  break;
    case TM_LAST2:
      x = l2x;  y = l2y;  l2x = l1x;  l2y = l1y;  l1x = x;  l1y = y;
      break;
    default: break;
    }
    mv_set(f->mv, nh, a, x, y));
}

static void qis_read(th_frame * f, tbr * r) {
  int i, k, more;
  Fi(f->ncod, f->qi[f->list[i]] = 0);
  for (k = 1; k < f->nq; k++) {
    trl l;
    memset(&l, 0, sizeof l);  more = 0;
    Fi(f->ncod,
      u8 * q = f->qi + f->list[i];
      if (*q == k - 1 && rl_long(&l, r)) { *q = (u8) k;  more = 1; });
    if (!more) break;
  }
}

static void qis_write(const th_frame * f, tbw * o) {
  int i, k, more;
  for (k = 1; k < f->nq; k++) {
    trl l;
    memset(&l, 0, sizeof l);  more = 0;
    Fi(f->ncod,
      int q = f->qi[f->list[i]];
      if (q >= k - 1) { wl_long(&l, o, q >= k);  more |= q >= k; });
    wl_end(&l, o);
    if (!more) break;
  }
}

static void listing(th_frame * f, const th_setup * s) {
  int i, n = 0;
  Fi(16 * s->nsb, int a = s->hil[i];  if (a >= 0 && f->cod[a]) f->list[n++] = a);
  f->ncod = n;
}

static INLINE int hgroup(int z) {
  return z < 1 ? 0 : z < 6 ? 1 : z < 15 ? 2 : z < 28 ? 3 : 4;
}

static INLINE int tok_get(const th_huff * h, tbr * r) {
  u32 e;
  int k = 0;
  if (h->single >= 0) return h->single;
  if (r->have < 32) br_fill(r);
  e = h->lut[r->w >> 56];
  if (e) {
    int l = (int) (e >> 8);
    r->w <<= l;  r->have -= l;  r->used += (sz) l;
    return (int) (e & 31);
  }
  do k = h->kid[k][br_get(r, 1)];  while (k >= 0);
  return ~k;
}

static int bad(th_frame * f, const char * why) { f->why = why;  return 0; }

static int toks_read(th_frame * f, const th_setup * s, tbr * r) {
  int z, i, n = f->ncod, run = 0, ended = 0, last = 0, ran = 0, over = 0;
  sz most = 8 * r->n + 64;
  Fi(n,
    int a = f->list[i];
    f->rank[i] = a;  f->tis[a] = f->pend[a] = 0;  f->head[a] = f->tail[a] = -1);
  f->ne = 0;  f->nsplit = 0;
  f->h[0] = (int) br_get(r, 4);  f->h[1] = (int) br_get(r, 4);
  for (z = 0; z < 64; z++) {
    const th_huff * ht[2];
    int m = 0;
    if (z == 1) { f->h[2] = (int) br_get(r, 4);  f->h[3] = (int) br_get(r, 4); }
    Fi(2, ht[i] = s->h + 16 * hgroup(z) + f->h[(z > 0) * 2 + i]);
    Fi(n,
      int a = f->rank[i], t, zr = 0, v = 0, form = TH_PLAIN;
      u32 x;
      th_ent * e;
      if (f->tis[a] != z) { f->rank[m++] = a;  continue; }
      if (run && !(over && f->pend[a])) { run--;  ended++;  continue; }
      if (f->cut && r->used >= 8 * r->n) {
        if (!over) { f->cutz = z;  f->cuta = a;  over = 1; }
        if (f->pend[a]) { t = 9;  x = 0;  run = 0; }
        else { t = 6;  x = 1 << 30; }
      } else {
        t = tok_get(ht[a >= s->at0[1]], r);
        x = br_get(r, XBITS[t]);
      }
      if (t < 7) {
        run = t < 3 ? t + 1 : t < 6 ? (1 << (t - 1)) + (int) x : (int) x;
        if (run < (t < 6 ? 1 : 32)) return bad(f, "eob");
        if (f->pend[a]) return bad(f, "zeros before eob");
        if (last && ran < EOBMAX) {
          f->split = xgrow(f->split, &f->caps, (sz) f->nsplit + 1, sizeof *f->split, 64);
          f->split[f->nsplit++] = (u32) ended;
        }
        last = 1;  ran = run;  run--;  ended++;
        continue;
      }
      last = 0;
      if (t < 9) {
        zr = (int) x + 1;
        if (f->pend[a] || (t == 8 && zr <= 8) || z + zr > 63)
          return bad(f, "zero run");
        f->pend[a] = (u8) zr;  f->tis[a] = (u8) (z + zr);
        f->rank[m++] = a;
        continue;
      }
      if (t < 13) v = t < 11 ? t - 8 - (t == 10 ? 3 : 0) : t == 11 ? 2 : -2;
      else if (t < 17) v = x ? 10 - t : t - 10;
      else if (t < 23) {
        static const u8 B[6] = { 7, 9, 13, 21, 37, 69 };
        int k = XBITS[t] - 1;
        v = B[t - 17] + (int) (x & ((1u << k) - 1));
        if (x >> k) v = -v;
      } else {
        form = TH_COMBO;  v = 1;
        if (t < 28) zr = t - 22;
        else if (t == 28) zr = 6 + (int) (x & 3);
        else if (t == 29) zr = 10 + (int) (x & 7);
        else if (t == 30) { zr = 1;  v = 2 + (int) (x & 1); }
        else { zr = 2 + (int) (x & 1);  v = 2 + (int) (x >> 1 & 1); }
        if (x >> (XBITS[t] - 1)) v = -v;
        if (f->pend[a]) return bad(f, "split run");
        if (z + zr > 63) return bad(f, "run past the end");
      }
      f->pend[a] = 0;
      if (f->ne >= most) return bad(f, "too many tokens");
      f->e = xgrow(f->e, &f->cape, f->ne + 1, sizeof *f->e, 1024);
      e = f->e + f->ne;
      e->val = (i16) v;  e->pos = (u8) (z + zr);  e->form = (u8) form;
      e->next = -1;
      if (f->tail[a] < 0) f->head[a] = (i32) f->ne;
      else f->e[f->tail[a]].next = (i32) f->ne;
      f->tail[a] = (i32) f->ne++;
      if (z + zr == 63) continue;
      f->tis[a] = (u8) (z + zr + 1);
      f->rank[m++] = a);
    n = m;
    if (!f->cut && br_over(r)) return bad(f, "short packet");
  }
  if (run && !over) return bad(f, "eob run past the end");
  f->nend = ended;
  return 1;
}

typedef struct {
  tbw * o;
  const th_huff * ht;
  int run, ac;
  u32 acv;
} teob;

static INLINE int tok_put(tbw * o, const th_huff * h, int t, u32 x) {
  if (h->len[t] > 31) return 0;
  bw_put(o, h->code[t], h->len[t]);
  bw_put(o, x, XBITS[t]);
  return 1;
}

static int eob_flush(teob * q) {
  int r = q->run, ok = 1;
  if (r) {
    int t = r < 4 ? r - 1 : r < 8 ? 3 : r < 16 ? 4 : r < 32 ? 5 : 6;
    ok = tok_put(q->o, q->ht, t, r < 4 ? 0 : t == 6 ? (u32) r
                                     : (u32) (r - (1 << (t - 1))));
    q->run = 0;
  }
  if (q->ac) { bw_put(q->o, q->acv, 8);  q->ac = 0; }
  return ok;
}

static int val_tok(int v, u32 * x) {
  u32 m = (u32) ABS(v), g = v < 0;
  int k;
  *x = 0;
  if (m == 1) return 9 + (int) g;
  if (m == 2) return 11 + (int) g;
  if (m < 7) { *x = g;  return 10 + (int) m; }
  if (m > 580) return -1;
  k = m < 9 ? 1 : m < 13 ? 2 : m < 21 ? 3 : m < 37 ? 4 : m < 69 ? 5 : 9;
  { static const u8 B[6] = { 7, 9, 13, 21, 37, 69 };
    int t = k == 9 ? 5 : k - 1;
    *x = g << k | (m - B[t]);
    return 17 + t; }
}

static int combo_tok(int run, int v, u32 * x) {
  u32 m = (u32) ABS(v), g = v < 0, r = (u32) run;
  if (m == 1) {
    if (run < 6) { *x = g;  return 22 + run; }
    if (run < 10) { *x = g << 2 | (r - 6);  return 28; }
    if (run < 18) { *x = g << 3 | (r - 10);  return 29; }
  } else if (m == 2 || m == 3) {
    if (run == 1) { *x = g << 1 | (m - 2);  return 30; }
    if (run < 4) { *x = g << 2 | (m - 2) << 1 | (r - 2);  return 31; }
  }
  return -1;
}

static int toks_write(th_frame * f, const th_setup * s, tbw * o) {
  teob q;
  int z, i, n = f->ncod, nb = 0, ended = 0;
  memset(&q, 0, sizeof q);
  q.o = o;
  Fi(n,
    int a = f->list[i];
    f->rank[i] = a;  f->tis[a] = 0;  f->tail[a] = f->head[a]);
  bw_put(o, (u32) (f->h[0] << 4 | f->h[1]), 8);
  for (z = 0; z < 64; z++) {
    const th_huff * ht[2];
    int m = 0;
    if (z == 1) {
      q.acv = (u32) (f->h[2] << 4 | f->h[3]);  q.ac = 1;
      if (!q.run) eob_flush(&q);
    }
    Fi(2, ht[i] = s->h + 16 * hgroup(z) + f->h[(z > 0) * 2 + i]);
    Fi(n,
      int a = f->rank[i], c, t, zr;
      const th_huff * h;
      const th_ent * e;
      u32 x;
      if (f->tis[a] != z) { f->rank[m++] = a;  continue; }
      h = ht[a >= s->at0[1]];
      c = f->tail[a];
      if (c < 0) {
        int cut = nb < f->nsplit && f->split[nb] == (u32) ended;
        nb += cut;
        if ((cut || q.run == EOBMAX) && !eob_flush(&q)) return 0;
        if (!q.run) q.ht = h;
        q.run++;  ended++;
        continue;
      }
      if (q.run && !eob_flush(&q)) return 0;
      e = f->e + c;  zr = e->pos - z;
      if (zr && e->form == TH_PLAIN) {
        if (!tok_put(o, h, zr > 8 ? 8 : 7, (u32) zr - 1)) return 0;
        f->tis[a] = e->pos;  f->rank[m++] = a;
        continue;
      }
      t = zr ? combo_tok(zr, e->val, &x) : val_tok(e->val, &x);
      if (t < 0 || !tok_put(o, h, t, x)) return 0;
      f->tail[a] = e->next;
      if (e->pos == 63) continue;
      f->tis[a] = (u8) (e->pos + 1);  f->rank[m++] = a);
    n = m;
  }
  return eob_flush(&q);
}

int th_parse(th_frame * f, const th_setup * s, const u8 * b, sz n) {
  tbr r;
  int i;
  f->why = "header";  f->cutz = 64;  f->cuta = 0;
  br_init(&r, b, n);
  if (!n || br_get(&r, 1)) return 0;
  f->inter = (int) br_get(&r, 1);  f->rsv = 0;  f->sch = f->mvm = 0;
  f->nq = 0;
  do f->q[f->nq++] = (int) br_get(&r, 6);
  while (s->ver >= TH_ALPHA && f->nq < 3 && br_get(&r, 1));
  if (!f->inter) {
    f->rsv = (int) br_get(&r, 3);
    memset(f->cod, 1, (sz) s->nf);
    memset(f->mode, TM_INTRA, (sz) s->nmb);
    memset(f->mv, 0, 2 * (sz) s->at0[1]);
    listing(f, s);
  } else {
    flags_read(f, s, &r);
    if (br_over(&r)) return 0;
    listing(f, s);
    if (!modes_read(f, s, &r)) return 0;
    f->mvm = (int) br_get(&r, 1);
    mvs_pass(f, s, &r, NULL);
    if (br_over(&r)) return 0;
  }
  Fi(f->ncod, f->qi[f->list[i]] = 0);
  if (f->nq > 1) qis_read(f, &r);
  return toks_read(f, s, &r);
}

sz th_write(th_frame * f, const th_setup * s) {
  tbw o;
  int i;
  o.f = f;  o.w = 0;  o.have = 0;
  f->nout = 0;
  bw_put(&o, (u32) f->inter, 2);
  Fi(f->nq,
    bw_put(&o, (u32) f->q[i], 6);
    if (s->ver >= TH_ALPHA && i < 2) bw_put(&o, i + 1 < f->nq, 1));
  if (!f->inter) bw_put(&o, (u32) f->rsv, 3);
  else {
    flags_write(f, s, &o);
    modes_write(f, s, &o);
    bw_put(&o, (u32) f->mvm, 1);
    mvs_pass(f, s, NULL, &o);
  }
  if (f->nq > 1) qis_write(f, &o);
  if (!toks_write(f, s, &o)) return 0;
  bw_done(&o);
  return f->nout;
}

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

#include "coder/acm.h"

#define TR_BITS  18
#define TR_NCX   8
#define TR_NSEL  64
#define TR_NCH   8
#define TR_NFL   4
#define TR_NRES  4
#define TR_NPART 1024
#define TR_NBIN  4096
#define TR_LIM   60
#define TR_LR    12
#define TR_W0    12000
#define TR_NONE  0xFFFFFFFFUL
#define TR_AMPB  16

static u32 bk_get(io * z, vb_book * b);
static void bk_put(io * z, vb_book * b, u32 e);

enum { TS_USED, TS_AMP, TS_BOOK, TS_CLS, TS_RES, TS_ENT = 16 };

typedef struct {
  uint64_t amp;
  u32 at, bn, n;
  u32 e[VB_MAXORD];
} lsp_hist;

typedef struct vb_tree {
  u32 p[1UL << TR_BITS];
  i32 w[TR_NSEL][TR_NCX];
  lsp_hist h[TR_NFL][TR_NCH];
  u32 now;
  u8 cl[TR_NRES][TR_NCH][TR_NPART];
  u8 mg[TR_NCH][TR_NBIN];
  u32 e[VB_MAXORD];
} vb_tree;

static vb_tree * tr_get(vb_ctx * v) {
  vb_tree * t = v->tr;
  u32 i, j;
  if (t) return t;
  acm_prepare();
  t = v->tr = xcalloc(1, sizeof *t);
  t->now = 1;
  Fi(TR_NSEL, Fj(TR_NCX, t->w[i][j] = TR_W0));
  return t;
}

static void tr_link(vb_tree * t) {
  if (!t) return;
  memset(t->h, 0, sizeof t->h);  memset(t->cl, 0, sizeof t->cl);
  memset(t->mg, 0, sizeof t->mg);
}

static INLINE u32 tr_hash(u32 a, u32 b) {
  u32 x = (a ^ 0x9E3779B9UL) * 0x85EBCA6BUL + b;
  x ^= x >> 15;  x *= 0xC2B2AE35UL;  x ^= x >> 13;
  return x * 0x9E3779B1UL;
}
#define TH2(a, b)       tr_hash(a, b)
#define TH3(a, b, c)    TH2(TH2(a, b), c)
#define TH4(a, b, c, d) TH2(TH3(a, b, c), d)

static int tr_bit(io * z, const u32 * cx, int n, u32 sel, u32 node, int bit) {
  vb_tree * t = z->v->tr;
  i32 * w = t->w[sel];
  u32 * s[TR_NCX], p;
  int x[TR_NCX], i, err;
  int64_t dot = 0;
  Fi(n,
    s[i] = t->p + (tr_hash(cx[i], node) >> (32 - TR_BITS));
    x[i] = *s[i] >> 16 ? acm_str[(65535 - rc_packed_prob(*s[i])) >> 4] : 0;
    dot += (int64_t) w[i] * x[i]);
  dot >>= 16;
  p = (u32) acm_squash((int) CLAMP(dot, -2047, 2047));
  bit = vba_code(z, bit, 65536 - CLAMP(p << 4, 64, 65472));
  err = ((bit << 12) - (int) p) * TR_LR;
  Fi(n,
    w[i] = acm_wadd(w[i], (x[i] * err + 0x8000) >> 16);
    *s[i] = rc_adapt_packed(*s[i], TR_LIM, bit));
  return bit;
}

static u32 tr_bits(io * z, const u32 * cx, int n, u32 sel, u32 v, u32 bits) {
  u32 idx = 1;
  while (bits-- > 0)
    idx = idx * 2 + (u32) tr_bit(z, cx, n, sel, idx, (int) (v >> bits & 1));
  return idx;
}

static u32 tr_entry(io * z, vb_book * b, const u32 * cx, int n, u32 sel,
                    u32 e) {
  u32 idx = 0, k = z->enc ? b->len[e] : 0;
  i32 t;
  if (!b->nd) bk_tree(&z->v->tbl, b);
  do {
    const i32 * nd = b->nd + 2 * idx;
    int bit = z->enc ? (int) (b->code[e] >> --k & 1) : 0;
    FATAL_IF_HOT(!nd[0] && !nd[1])("vorbis: empty codebook");
    if (!nd[0] || !nd[1]) bit = !nd[0];
    else bit = tr_bit(z, cx, n, sel, idx, bit);
    t = nd[bit];  idx = (u32) t;
  } while (t > 0);
  return (u32) (-t - 1);
}

static u32 tr_near(u32 idx, u32 j, uint64_t p, u32 bits) {
  u32 r = bits - 1 - j, pp = (u32) (p >> r >> 1) | 1U << j;
  int d = vb_sq((int) idx - (int) pp, 2) + 2;
  return (u32) d * 4 + (u32) ((r ? p >> (r - 1) : p << 1) & 3);
}

static uint64_t tr_amp(io * z, u32 key, u32 bits, uint64_t a, uint64_t pa,
                       uint64_t oa) {
  u32 top = MIN(bits, TR_AMPB), low = bits - top, idx = 1, j;
  uint64_t r = 0, mx = (1UL << top) - 1;
  pa = MIN(pa >> low, mx);  oa = MIN(oa >> low, mx);
  Fj(top,
    u32 np = tr_near(idx, j, pa, top), no = tr_near(idx, j, oa, top), cx[4];
    cx[0] = TH2(0x10, key);  cx[1] = TH4(0x11, key, j, np);
    cx[2] = TH4(0x12, key, j, no);  cx[3] = TH4(0x13, key, j, np * 32 + no);
    idx = idx * 2 + (u32) tr_bit(z, cx, 4, TS_AMP, j < 6 || !np ? idx : 0,
                                 (int) (a >> (bits - 1 - j) & 1)));
  if (z->enc) { rc_enc_bits(z->e[S_BULK], a, (int) low);  return a; }
  r = rc_dec_bits(z->d[S_BULK], (int) low);
  return (uint64_t) (idx - (1UL << top)) << low | r;
}

static int lsp_get(io * z, const vb_floor * f, uint64_t * a, u32 * bn,
                   u32 * n, u32 * e) {
  vb_setup * s = z->v->cur;
  vb_book * b;
  u32 i;
  *n = 0;
  *a = bget(z, MIN(f->abits, 32));
  if (f->abits > 32) *a |= (uint64_t) bget(z, f->abits - 32) << 32;
  if (z->rawpkt || !*a) return 0;
  *bn = bget(z, (int) blr_ilog(f->nbook));
  if (z->rawpkt || *bn >= f->nbook) { z->rawpkt = 1;  return 0; }
  b = s->bk + f->book[*bn];
  *n = (f->order + b->dim - 1) / b->dim;
  Fi(*n, e[i] = bk_get(z, b);  if (z->rawpkt) return 0);
  return 1;
}

static void lsp_put(io * z, const vb_floor * f, uint64_t a, u32 bn, u32 n,
                    const u32 * e) {
  u32 i;
  bput(z, MIN(f->abits, 32), (u32) a);
  if (f->abits > 32) bput(z, f->abits - 32, (u32) (a >> 32));
  if (!a) return;
  bput(z, (int) blr_ilog(f->nbook), bn);
  Fi(n, bk_put(z, z->v->cur->bk + f->book[bn], e[i]));
}

static NOINLINE int lsp_code(io * z, u32 fno, u32 ch) {
  vb_ctx * v = z->v;
  vb_tree * t = tr_get(v);
  const vb_floor * f = v->cur->fl + fno;
  u32 k = fno % TR_NFL, i, n = 0, bn = 0, id, cx[TR_NCX], * e = t->e, pu, ou;
  lsp_hist * h = t->h[k] + MIN(ch, TR_NCH - 1), * o = NULL;
  vb_book * b;
  uint64_t a = 0;
  int u = z->enc && lsp_get(z, f, &a, &bn, &n, e);
  if (z->probe) return u;
  if (ch && ch < TR_NCH && h[-1].at == t->now) o = h - 1;
  pu = h->amp != 0;  ou = o ? o->amp != 0 : 2;
  cx[0] = TH2(0x01, k);  cx[1] = TH4(0x02, k, pu, ou);
  u = tr_bit(z, cx, 2, TS_USED, 0, u);
  h->at = t->now;
  if (!u) { h->amp = 0;  if (!z->enc) lsp_put(z, f, 0, 0, 0, e);  return 0; }
  a = h->amp = tr_amp(z, k, f->abits, a, h->amp, o ? o->amp : 0);
  FATAL_UNLESS(a != 0, "vorbis: invalid floor amplitude");
  cx[0] = TH3(0x20, k, h->bn);  cx[1] = TH3(0x21, k, ou == 1 ? o->bn : 16);
  { u32 nb = blr_ilog(f->nbook);
    bn = tr_bits(z, cx, 2, TS_BOOK, bn, nb) - (1UL << nb); }
  FATAL_UNLESS(bn < f->nbook, "vorbis: invalid floor book %lu",
               (unsigned long) bn);
  id = f->book[bn];  b = v->cur->bk + id;
  n = (f->order + b->dim - 1) / b->dim;
  Fi(n,
    u32 pe = h->n == n && h->bn == bn ? h->e[i] : TR_NONE;
    u32 oe = ou == 1 && o->n == n && o->bn == bn ? o->e[i] : TR_NONE;
    u32 e1 = i ? e[i - 1] : TR_NONE, key = id << 8 | i;
    cx[0] = TH2(0x30, key);  cx[1] = TH3(0x31, key, pe);
    cx[2] = TH3(0x32, key, oe);  cx[3] = TH3(0x33, key, e1);
    cx[4] = TH4(0x34, key, pe, oe);  cx[5] = TH4(0x35, key, e1, pe);
    cx[6] = TH2(0x36, id);  cx[7] = TH4(0x37, key, e1, oe);
    e[i] = tr_entry(z, b, cx, 8, TS_ENT + MIN(i, 15), e[i]));
  if (!z->enc) lsp_put(z, f, a, bn, n, e);
  h->bn = bn;  h->n = n;  memcpy(h->e, e, n * sizeof *e);
  return 1;
}

static u32 tr_cls(io * z, u32 q, u32 j, u32 p, u32 c1, u32 val) {
  vb_tree * t = tr_get(z->v);
  u32 jc = MIN(j, TR_NCH - 1), cx[6], pc, oc;
  u8 * c;
  if (p >= TR_NPART) p = TR_NPART - 1;
  c = t->cl[q][jc] + p;  pc = *c;  oc = jc ? c[-TR_NPART] : 0;
  cx[0] = TH3(0x40, q, p);  cx[1] = TH3(0x41, q, pc);  cx[2] = TH3(0x42, q, c1);
  cx[3] = TH4(0x43, q, pc, c1);  cx[4] = TH4(0x44, q, pc, oc);
  cx[5] = TH4(0x45, q, c1, oc);
  val = tr_bits(z, cx, 6, TS_CLS, val, 6) - 64;
  *c = (u8) (val + 1);
  return val;
}

static NOINLINE void tr_classes(io * z, u32 q, u32 j, u32 p, u32 n, u32 ncl,
                                u32 * cl) {
  u32 k;
  Fk(n, cl[k] = tr_cls(z, q, j, p + k, p + k ? cl[(i32) k - 1] : ncl,
                       z->enc ? cl[k] : 0));
}

static u32 rs_step(const vb_res * r, const vb_book * b, u32 * n) {
  if (r->type) { *n = (r->psz + b->dim - 1) / b->dim;  return 1; }
  return *n = r->psz / b->dim;
}

static INLINE void rs_pos(u32 g, u32 il, u32 * c, u32 * ch) {
  if (il == 2) { *c = g >> 1;  *ch = g & 1; }
  else if (il > 2) { *c = g / il;  *ch = g % il; }
  else { *c = g;  *ch = 0; }
}

static int tr_wants(io * z, vb_book * b) {
  vb_ctx * v = z->v;
  if (b->odd & BK_TREE) return 1;
  if (v->acm || (v->zc && !vbz_fl(v->zc) && !vbz_reg(v->zc)))
    return (b->odd & BK_MANY) != 0;
  if (v->zc && vbz_fast(v->zc, b)) return 0;
  return b->odd & BK_WIDE && (z->wide || z->probe);
}

static i32 tr_digit(const vb_book * b, u32 e, u32 k, u32 * rest) {
  u32 x;
  if (b->look == 2) return (i32) b->mult[e * b->dim + k] - (i32) b->off;
  if (!b->nv) return 0;
  x = *rest % b->nv;  *rest /= b->nv;
  return (i32) b->mult[x] - (i32) b->off;
}

static NOINLINE void tr_part(io * z, vb_res * r, vb_book * b, u32 pass, u32 g,
                             u32 il, int jch, const u8 * cmap) {
  vb_ctx * v = z->v;
  vb_tree * t = tr_get(v);
  u32 i, n, st = rs_step(r, b, &n), m1 = 0, m2 = 0, id = (u32) (b - v->cur->bk);
  Fi(n,
    u32 e = 0, c, ch, k, rest, sum = 0, cx[6], hc, near;
    u8 * mg;
    if (z->enc) e = bk_get(z, b);
    if (z->rawpkt) return;
    rs_pos(r->type ? g + i * b->dim : g + i, il, &c, &ch);
    hc = MIN(il ? cmap[ch] : (u32) jch, TR_NCH - 1);
    mg = t->mg[hc] + MIN(c, TR_NBIN - 1);
    if (!z->probe) {
      near = *mg * 2u + (c + 1 < TR_NBIN ? mg[1] : 0);
      cx[0] = TH2(0x50, id);  cx[1] = TH3(0x51, id, blr_ilog(c));
      cx[2] = TH3(0x52, id, m1);  cx[3] = TH4(0x53, id, m1, m2);
      cx[4] = TH3(0x54, id, near);  cx[5] = TH4(0x55, id, near, m1);
      e = tr_entry(z, b, cx, 6, TS_RES + MIN(pass, 3), e);
      if (!z->enc) bk_put(z, b, e);
    }
    rest = e;
    Fk(b->dim,
      i32 d = tr_digit(b, e, k, &rest);
      if (z->probe) {
        if (d <= -VB_DIGLIM || d >= VB_DIGLIM || c >= AR_MAXIDX) z->wide = 1;
      } else if (v->zc) vbz_note(v->zc, b, pass, il ? cmap[ch] : (u32) jch, c, d);
      else if (v->acm) vba_note(v->acm, b, pass, il ? cmap[ch] : (u32) jch, c, d);
      sum += (u32) ABS(d);
      if (il) { ch += st;  while (ch >= il) { ch -= il;  c++; } }
      else c += st);
    if (z->probe) continue;
    m2 = m1;  m1 = blr_ilog(sum);  *mg = (u8) m1);
}

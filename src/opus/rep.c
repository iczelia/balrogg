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

#define RP_N     ((u32) 1 << RP_NB)
#define RP_NB    21
#define RP_HB    14
#define RP_MIN   12
#define RP_NEAR  24
#define RP_PRE   6
#define RP_WN    16
#define RP_W     8
#define RP_MISS  16
#define RP_P0    128
#define RP_SH    5
#define RP_PMIN  8
#define RP_THR   48

enum { RP_NONE, RP_SAME, RP_LIKE };

typedef struct tx_rep {
  u8 * b, * buf;
  uint64_t end, cand, from, gnext, last[RP_WN];
  int live, miss, kind, run, got;
  u16 p[3][12];
  u32 * ix, * iy;
  OpusDecoder * d;
  tx_hs * g, * e, * f;
} tx_rep;

static tx_rep * rp_get(tx_st * z) {
  tx_rep * r = z->rp;
  int i, j;
  if (r) return r;
  z->rp = r = xcalloc(1, sizeof *r);
  r->b = xmalloc(RP_N);  r->buf = xmalloc(OPUS_MAXPKT);
  Fj(3, Fi(12, r->p[j][i] = j ? TX_HALF : RP_P0));
  if (om_mode != OM_DEC) {
    r->ix = xcalloc((sz) 1 << RP_HB, sizeof *r->ix);
    r->iy = xcalloc((sz) 1 << RP_HB, sizeof *r->iy);
  }
  return r;
}

static void rp_free(tx_rep * r) {
  if (!r) return;
  if (r->d) opus_decoder_destroy(r->d);
  xfree(r->g);  xfree(r->e);  xfree(r->f);
  xfree(r->ix);  xfree(r->iy);  xfree(r->b);  xfree(r->buf);  xfree(r);
}

static void rp_load(const tx_rep * r, uint64_t at, u8 * out, sz n) {
  sz a = (sz) (at & (RP_N - 1)), k = MIN(n, RP_N - a);
  memcpy(out, r->b + a, k);  memcpy(out + k, r->b, n - k);
}

static void rp_store(tx_rep * r, const u8 * in, sz n) {
  sz a = (sz) (r->end & (RP_N - 1)), k = MIN(n, RP_N - a);
  memcpy(r->b + a, in, k);  memcpy(r->b, in + k, n - k);
  r->end += n;
}

static int rp_len(const tx_rep * r, uint64_t at) {
  u8 h[2];
  int n;
  if (at >= r->end || r->end - at > RP_N || r->end - at < 3) return 0;
  rp_load(r, at, h, 2);
  n = h[0] | h[1] << 8;
  return n <= OPUS_MAXPKT && (uint64_t) n + 2 <= r->end - at ? n : 0;
}

static int rp_is(const tx_rep * r, uint64_t at, const u8 * pk, int n) {
  sz a = (sz) ((at + 2) & (RP_N - 1)), k = MIN((sz) n, RP_N - a);
  return rp_len(r, at) == n && !memcmp(r->b + a, pk, k) &&
         !memcmp(r->b, pk + k, (sz) n - k);
}

static int rp_find(const tx_rep * r, u32 v, uint64_t * at) {
  u32 d = (u32) r->end + 1 - v;
  if (!v || !d || d > RP_N || d > r->end) return 0;
  *at = r->end - d;
  return 1;
}

static u32 rp_hash(const u8 * p, int n) {
  uint64_t h = (uint64_t) n;
  for (; n >= 4; n -= 4, p += 4) h = TK2(h, rd32le(p));
  while (n--) h = TK2(h, *p++);
  return (u32) (h * K_GOLD >> (64 - RP_HB));
}

static int rp_bit(tx_rep * r, int j, int c, int bit) {
  u16 * p = r->p[j] + c;
  bit = om_fbit(65536 - (u32) *p, bit);
  *p = (u16) (*p + (((bit ? 65536 - RP_PMIN : RP_PMIN) - *p) >> RP_SH));
  return bit;
}

static int rp_parse(tx_st * z, tx_hs * to, const u8 * pk, int n) {
  tx_rep * r = z->rp;
  orec_st sv = *blr_orec;
  tx_hs * h = z->h;
  void * oe;
  int err, at = to->fi;
  if (!r->d) r->d = opus_decoder_create(2);
  if (pk != r->buf) memcpy(r->buf, pk, (sz) n);
  z->h = to;  z->sink = 1;
  oe_begin();  orec_log = 0;  orec_mode = OREC_ANALYZE;
  err = opus_decode(r->d, r->buf, n);
  oe_begin();
  oe = blr_orec->oe;  *blr_orec = sv;  blr_orec->oe = oe;
  z->h = h;  z->sink = 0;
  to->lastfs = -1;
  at = to->fi - at;
  return err < 0 || at > 4 ? 0 : at;
}

static int rp_ref(tx_st * z, uint64_t at, tx_hs * to) {
  tx_rep * r = z->rp;
  int n = rp_len(r, at);
  if (!n) return 0;
  rp_load(r, at + 2, r->buf, (sz) n);
  return r->buf[0] >= 0x80 ? rp_parse(z, to, r->buf, n) : 0;
}

static void rp_warm(tx_st * z) {
  tx_rep * r = z->rp;
  int i = MAX(r->run - RP_W, 0);
  for (; i < r->run; i++) rp_ref(z, r->last[i % RP_WN], z->h);
}

static int rp_like(const tx_hs * a, const tx_hs * b, int na, int nb) {
  u32 hit = 0, all = 1;
  int i, j, k, n = MIN(na, nb);
  Fk(n,
    const tx_fr * f = a->F + ((a->fi - na + 1 + k) & 3);
    const tx_fr * g = b->F + ((b->fi - nb + 1 + k) & 3);
    if (f->LM != g->LM || f->trans != g->trans) continue;
    Fj(4, Fi(TX_PBIN,
      int x = f->y[j][i], y = g->y[j][i], u = ABS(x), v = ABS(y);
      all += (u32) MAX(u, v);
      if (x * y > 0) hit += (u32) MIN(u, v))));
  return (int) (hit * 256 / all);
}

static int rp_near(tx_st * z, const u8 * pk, int n, uint64_t * at) {
  tx_rep * r = z->rp;
  uint64_t c[2];
  int k = 0, i, nf, best = RP_THR, res = 0;
  if (r->live) c[k++] = r->cand;
  if (rp_find(r, r->iy[rp_hash(pk, RP_PRE)], c + k) &&
      (!k || c[1] != c[0])) {
    u8 h[16];
    if (rp_len(r, c[k]) >= RP_NEAR) {
      rp_load(r, c[k] + 2, h, RP_PRE);
      if (!memcmp(h, pk, RP_PRE)) k++;
    }
  }
  if (!k) return 0;
  if (!r->e) { r->e = xcalloc(1, sizeof *r->e);  r->f = xcalloc(1, sizeof *r->f); }
  nf = rp_parse(z, r->e, pk, n);
  if (!nf) return 0;
  Fi(k,
    int m = rp_ref(z, c[i], r->f), s = m ? rp_like(r->e, r->f, nf, m) : 0;
    if (s > best) { best = s;  *at = c[i];  res = 1; });
  return res;
}

static void rp_push(tx_st * z, const u8 * pk, int n) {
  tx_rep * r = z->rp;
  uint64_t at = r->end;
  u8 h[2];
  if (r->got) {
    r->cand = r->from + 2 + (u32) rp_len(r, r->from);  r->live = 1;  r->miss = 0;
  } else if (r->live) {
    int m = rp_len(r, r->cand);
    r->cand += 2 + (u32) m;  r->live = m && ++r->miss <= RP_MISS;
  }
  r->kind = r->got;  r->got = 0;
  h[0] = (u8) n;  h[1] = (u8) (n >> 8);
  rp_store(r, h, 2);  rp_store(r, pk, (sz) n);
  if (r->end - r->cand > RP_N) r->live = 0;
  z->rn = 0;  z->r = NULL;
  if (!r->ix) return;
  if (n >= RP_MIN) r->ix[rp_hash(pk, n)] = (u32) at + 1;
  if (n >= RP_NEAR && pk[0] >= 0x80) r->iy[rp_hash(pk, RP_PRE)] = (u32) at + 1;
}

static int rp_code(tx_st * z, u8 * pk, int * len, int ns, oc_state * s) {
  tx_rep * r = rp_get(z);
  int kind = RP_NONE, dec = om_mode == OM_DEC, n = dec ? 0 : *len, x, m = 0;
  uint64_t at = 0;
  z->rn = z->rk = 0;  z->r = NULL;
  z->re = E;  z->rd = dec ? D : NULL;
  if (!dec) {
    if (r->live && rp_is(r, r->cand, pk, n)) { kind = RP_SAME;  at = r->cand; }
    else if (n >= RP_MIN && rp_find(r, r->ix[rp_hash(pk, n)], &at) &&
             rp_is(r, at, pk, n)) kind = RP_SAME;
  }
  if (r->kind == RP_SAME && !dec && kind != RP_SAME && ns == 1) rp_warm(z);
  if (!dec && !kind && ns == 1 && n >= RP_NEAR && pk[0] >= 0x80 &&
      rp_near(z, pk, n, &at)) kind = RP_LIKE;
  x = rp_bit(r, 0, r->kind * 2 + r->live, kind != RP_NONE);
  if (x) {
    x = rp_bit(r, 1, r->kind * 2 + r->live, kind == RP_SAME);
    if (dec) kind = x ? RP_SAME : RP_LIKE;
    x = r->live && rp_bit(r, 2, r->kind * 2 + kind - 1, at == r->cand);
    if (x) at = r->cand;
    else {
      u32 lim = (u32) MIN(r->end, RP_N), d = dec ? 0 : (u32) (r->end - at) - 1;
      p_uniform(&d, MAX(lim, 1));
      if (dec) {
        FATAL_UNLESS(d < lim, "opus: invalid packet repeat");
        at = r->end - 1 - d;
      }
    }
    m = rp_len(r, at);
    FATAL_UNLESS(m > 0, "opus: invalid packet repeat");
    s->prev_len = m;
  }
  if (r->kind == RP_SAME && dec && kind != RP_SAME && ns == 1) rp_warm(z);
  r->got = kind;  r->from = at;
  if (kind == RP_SAME) {
    if (dec) { rp_load(r, at + 2, pk, (sz) m);  *len = m; }
    if (r->kind != RP_SAME) r->run = 0;
    r->last[r->run++ % RP_WN] = r->end;
    rp_push(z, pk, *len);
    return 1;
  }
  if (kind == RP_LIKE) {
    if (!r->g) r->g = xcalloc(1, sizeof *r->g);
    if (r->kind != RP_LIKE || r->gnext != at) *r->g = *z->h;
    z->rn = rp_ref(z, at, r->g);  z->rh = r->g;
    r->gnext = at + 2 + (u32) m;
  }
  return 0;
}

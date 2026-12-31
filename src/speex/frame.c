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

#include "speex/sx.h"

#define T_FRAME 0
#define T_KIND  4
#define T_TAIL  8
#define T_LEN   16
#define T_ID    48
#define T_MSG   64
#define T_DTX   (T_MSG + 16 * 256)
#define T_FG    (T_DTX + 48)
#define T_HIGH  (T_FG + 512)
#define T_BYTE  (T_HIGH + 2880)
#define T_LAG   (T_BYTE + 65536)
#define T_SIDE  (T_LAG + 16384)
#define T_N     (T_SIDE + 57668)

#define SX_LOGN 256
#define SX_RSQN 1024
#define SX_PIQ10 3217
#define SX_COSN 404

#define Q(r) ((i32) ((r) * 256))

static u8 sx_lgt[SX_LOGN];
static u16 sx_rsq[SX_RSQN + 2], sx_p2[SX_LOGN];
static i16 sx_lcos[SX_COSN];

static i32 lg2(uint64_t v) {
  int n = (int) blr_ilog64(v | 1) - 1;
  u32 m = (u32) (n > 8 ? v >> (n - 8) : (v | 1) << (8 - n));
  return n * 256 + sx_lgt[m & 255];
}

static u32 pow2(i32 l) {
  int n = l >> 8;
  if (n < 0) return 0;
  if (n > 30) n = 30;
  return n > 15 ? (u32) sx_p2[l & 255] << (n - 15)
                : (u32) sx_p2[l & 255] >> (15 - n);
}

static i32 icos(i32 w) {
  int64_t x = (int64_t) w * 16 - 25736, y = x * x >> 14, r = 16384 - y / 72;
  r = 16384 - (y * r >> 14) / 42;
  r = 16384 - (y * r >> 14) / 20;
  r = 16384 - (y * r >> 14) / 6;
  return (i32) -(x * r >> 14);
}

void sx_prepare(void) {
  uint64_t v = (uint64_t) 32768 << 32;
  int i, k;
  sx_net_prepare();
  Fi(SX_LOGN,
    uint64_t m = (uint64_t) (512 + 2 * i + 1) << 21;
    u32 r = 0;
    Fk(8,
      m = m * m >> 30;  r <<= 1;
      if (m >> 31) { m >>= 1;  r |= 1; });
    sx_lgt[i] = (u8) r);
  Fi(SX_LOGN, sx_p2[i] = (u16) (v >> 32);  v = (v >> 32) * 4306612134u +
     ((v & 0xFFFFFFFFu) * 4306612134u >> 32));
  Fi(SX_COSN,
    i32 c = 16384 + icos(MIN(i * 8, SX_PIQ10 - 2));
    sx_lcos[i] = (i16) (lg2((u32) MAX(c, 64)) - 13 * 256));
  for (i = SX_RSQN - 1; i > 0; i--)
    sx_rsq[i] = (u16) blr_isqrt64(((uint64_t) 1 << 38) / (u32) MAX(i, 65));
}

static INLINE i16 clip(i32 v) { return (i16) CLAMP(v, -SX_XLIM, SX_XLIM); }

#define X(v) (x[n++] = clip(v))
#define HOT1(v, k) \
  do { \
    int h_; \
    for (h_ = 0; h_ < (k); h_++) x[n++] = h_ == (v) ? SX_XONE : 0; \
  } while (0)
#define PAD(k) do { while (n < (k)) x[n++] = 0; } while (0)

static INLINE int fetch(sx_ctx * c, const int enc, int n) {
  u32 v = 0;
  if (!enc) return 0;
  while (n-- > 0) {
    v = v << 1 | (u32) (c->b[c->at >> 3] >> (7 - (c->at & 7)) & 1);  c->at++;
  }
  return (int) v;
}

static INLINE void store(sx_ctx * c, const int enc, int n, int v) {
  if (enc) return;
  FATAL_UNLESS(c->end - c->at >= (sz) n, "Speex packet is too long");
  while (n-- > 0) {
    if (v >> n & 1) c->b[c->at >> 3] |= (u8) (128 >> (c->at & 7));
    c->at++;
  }
}

static INLINE int bit(sx_ctx * c, const int enc, int at, int v) {
  if (!enc) return rc_dec_bit_ad(c->d, c->p + at, c->cn + at, RC_ALIM);
  rc_enc_bit_ad(c->e, c->p + at, c->cn + at, RC_ALIM, v);
  return v;
}

static INLINE int tree(sx_ctx * c, const int enc, int at, int n, int v) {
  int k = 1;
  while (n-- > 0) k = k * 2 + bit(c, enc, at + k, v >> n & 1);
  return k;
}

static INLINE int pick(sx_ctx * c, const int enc, u32 tot, int v) {
  const u32 * f = c->f;
  u32 lo = 0, r;
  if (enc) {
    lo = sx_op->upto(f, v);
    r = c->e->range / tot;
    rc_addlow(c->e, r * lo);
    c->e->range = lo + f[v] == tot ? c->e->range - r * lo : r * f[v];
    rc_norm(c->e);
    return v;
  }
  rc_dec_norm(c->d);
  r = c->d->range / tot;
  { u32 t = c->d->code / r;
    v = sx_op->find(f, MIN(t, tot - 1), &lo); }
  c->d->code -= r * lo;
  c->d->range = lo + f[v] == tot ? c->d->range - r * lo : r * f[v];
  return v;
}

#define SX_WARM 256

static INLINE int last(sx_ctx * c, const int enc, int id, const i32 * s,
                       int v) {
  i16 h[SX_NW * (SX_HMAX + 2)];
  const u32 tot = sx_net_last(&c->nets, id, s, h, c->f);
  const u32 per = id == SN_MODE ? 1 : c->k->per;
  v = pick(c, enc, tot, v);
  if (per) {
    const u32 t = c->tick[id]++;
    if (t < SX_WARM || t % per == 0)
      sx_net_learn(&c->nets, id, c->x, h, c->f, tot, v,
                   1 + (c->k->two && t % c->k->two == 0));
  }
  return v;
}

static INLINE int sym(sx_ctx * c, const int enc, int id, int ni, int v) {
  i32 s[SX_NW * SX_HMAX];
  memset(s, 0, sizeof s);
  sx_net_first(&c->nets, id, c->x, 0, ni, s);
  return last(c, enc, id, s, v);
}

static const struct { short id;  sx_cfg k; } CFGS[] = {
  { 300, { 0, 0, 0, 0, 0, 0, 0, 0 } }, { 301, { 1, 0, 0, 0, 0, 0, 0, 0 } },
  { 302, { 1, 1, 0, 0, 0, 0, 0, 0 } }, { 303, { 1, 1, 1, 0, 0, 0, 2, 0 } },
  { 304, { 1, 1, 1, 0, 1, 32, 1, 0 } }, { 305, { 1, 1, 1, 0, 2, 32, 1, 0 } },
  { 306, { 1, 1, 1, 0, 3, 32, 1, 0 } }, { 307, { 1, 1, 1, 0, 4, 32, 1, 0 } },
  { 308, { 1, 1, 1, 1, 4, 32, 1, 0 } }, { 309, { 1, 1, 1, 1, 4, 16, 1, 0 } },
  { 310, { 1, 1, 1, 1, 4, 8, 1, 0 } }, { 311, { 1, 1, 1, 1, 4, 5, 1, 0 } },
  { 312, { 1, 1, 1, 1, 4, 4, 1, 0 } }, { 313, { 1, 1, 1, 1, 4, 3, 1, 0 } },
  { 314, { 1, 1, 1, 1, 4, 2, 1, 0 } }, { 315, { 1, 1, 1, 1, 4, 1, 2, 0 } },
  { 316, { 1, 1, 1, 1, 4, 1, 0, 4 } }, { 317, { 1, 1, 1, 1, 4, 1, 0, 3 } },
  { 318, { 1, 1, 1, 1, 4, 1, 0, 2 } }, { 319, { 1, 1, 1, 1, 4, 1, 0, 1 } }
};

static const u16 sides[SN_N] = {
  0, 4096, 8192, 12288, 16384, 20480, 21504, 22528, 38912, 38976, 0, 0, 0, 0, 0,
  0, 0, 0, 0, 0, 38980, 43076, 47172, 51268, 55364, 56388, 57412, 0, 0, 0, 0, 0
};

static INLINE int field(sx_ctx * c, const int enc, int id, int ni, int bits,
                        int net) {
  int v = fetch(c, enc, bits);
  if (net) v = sym(c, enc, id, ni, v);
  else {
    const int x = c->k->ord ? c->was[id] << bits : 0;
    v = tree(c, enc, T_SIDE + sides[id] + x, bits, v) - (1 << bits);
    c->was[id] = (u8) v;
  }
  store(c, enc, bits, v);
  return v;
}

static INLINE int plain(sx_ctx * c, const int enc, int n) {
  int v = fetch(c, enc, n);
  if (enc) rc_enc_bits(c->e, (u32) v, n);
  else v = (int) rc_dec_bits(c->d, n);
  store(c, enc, n, v);
  return v;
}

static INLINE i32 lsp_mid(const i32 * o, const i32 * w, int j, int k, int step,
                          int from) {
  i32 v = o[k] + ((w[k] - o[k]) * (j + 1) >> 2) + step * k + from;
  return CLAMP(v, 2, SX_PIQ10 - 2);
}

static i32 at_pi(const i32 * o, const i32 * w, int j, int n, int step,
                 int from) {
  i32 s = 0;
  int k;
  for (k = 1; k < n; k += 2) s += sx_lcos[lsp_mid(o, w, j, k, step, from) >> 3];
  return s;
}

static i32 at_zero(const i32 * o, const i32 * w, int j, int n, int step,
                   int from) {
  i32 s = 0;
  int k;
  for (k = 0; k < n; k += 2)
    s += sx_lcos[(SX_PIQ10 - lsp_mid(o, w, j, k, step, from)) >> 3];
  return s;
}

#define LSP_NB  256, 256
#define LSP_HB  320, 768

static i32 level(const i32 * y, i32 floor) {
  const uint64_t s = sx_op->power(y);
  return (lg2(s / SX_SUB + (u32) floor) >> 1) - 6 * 256;
}

typedef struct { i16 r0[SX_NLAG], r1[SX_NLAG]; } lagcor;

#define SX_WIN (SX_W1 + SX_LAG0 + SX_NLAG)

static void window(const i32 * x, i16 * w, int * shift) {
  u32 top = 0;
  int k, s;
  Fk(SX_WIN, u32 a = (u32) ABS(x[k - SX_WIN]);  top |= a);
  s = (int) blr_ilog(top) - 12;
  s = MAX(s, 0);
  Fk(SX_WIN, w[k] = (i16) (x[k - SX_WIN] >> s));
  *shift = s;
}

static void norm_cor(const i32 * c, const u32 * sq, int n, i16 * r) {
  const u32 e = sq[SX_WIN] - sq[SX_WIN - n];
  u32 top = 0, te, f[SX_NLAG];
  int k, sh, se, m;
  Fk(SX_NLAG,
    f[k] = sq[SX_WIN - SX_LAG0 - k] - sq[SX_WIN - SX_LAG0 - k - n];
    top = MAX(top, f[k]));
  sh = (int) blr_ilog(top) - 10;  sh = MAX(sh, 0);
  se = (int) blr_ilog(e) - 10;  se = MAX(se, 0);
  se += (sh + se) & 1;
  te = sx_rsq[MAX(e >> se, 1)];
  m = (sh + se) / 2;
  sx_op->norm(c, f, sh, m, (i32) te, sx_rsq, r);
}

static void lag_cor(const i16 * w, lagcor * r) {
  i32 c0[SX_NLAG], c1[SX_NLAG];
  u32 sq[SX_WIN + 1];
  int k;
  sq[0] = 0;
  Fk(SX_WIN, sq[k + 1] = sq[k] + (u32) (w[k] * w[k]));
  sx_op->cor(w + SX_WIN, c0, c1);
  norm_cor(c0, sq, SX_W0, r->r0);  norm_cor(c1, sq, SX_W1, r->r1);
}

static INLINE void bump(i32 * s, int from, int upto, i32 w) {
  int k;
  from = MAX(from, 0);  upto = MIN(upto, SX_NLAG - 1);
  for (k = from; k <= upto; k++) s[k] += w;
}

static int lag_code(sx_ctx * c, const int enc, const lagcor * r,
                    int g) {
  const sx_state * s = &c->s;
  const int lo = s->lag + SX_LAG0, l = s->lag, p = s->lag2;
  const i16 * w = c->nets.lagw[g];
  i32 q[SX_NLAG];
  int v = fetch(c, enc, 7);
  sx_op->lags(r->r0, r->r1, c->nets.lag, w, q);
  bump(q, l, l, 256 * (w[6] - w[7]));
  bump(q, l - 1, l + 1, 256 * (w[7] - w[8]));
  bump(q, l - 2, l + 2, 256 * (w[8] - w[9]));
  bump(q, l - 4, l + 4, 256 * (w[9] - w[10]));
  bump(q, l - 8, l + 8, 256 * w[10]);
  bump(q, 2 * lo - 2 - SX_LAG0, 2 * lo + 2 - SX_LAG0, 256 * w[11]);
  bump(q, (lo - 1) / 2 - SX_LAG0, (lo + 2) / 2 - SX_LAG0, 256 * w[12]);
  bump(q, p, p, 256 * (w[13] - w[14]));
  bump(q, p - 2, p + 2, 256 * w[14]);
  bump(q, lo / 3 - SX_LAG0, (lo + 2) / 3 - SX_LAG0, 256 * w[15]);
  v = pick(c, enc, sx_op->soft(q, SX_NLAG, 11, c->f), v);
  store(c, enc, 7, v);
  return v;
}

static INLINE int lag_plain(sx_ctx * c, const int enc) {
  const int x = c->k->ord ? c->s.lag * 128 : 0;
  int v = tree(c, enc, T_LAG + x, 7, fetch(c, enc, 7)) - 128;
  store(c, enc, 7, v);
  return v;
}

static INLINE void lsp_get(sx_ctx * c, const int enc, int m, int fresh,
                           i32 * w) {
  sx_state * s = &c->s;
  const u8 * seq = sx_lspseq[sx_lows[m].lsp < SX_NLSP];
  i16 * x = c->x;
  int i, k, v;
  memset(w, 0, SX_NLP * sizeof *w);
  Fi(sx_lows[m].lsp,
    const sx_lspart * q = sx_lsps + seq[i];
    const int first = !seq[i];
    int n = 0;
    Fk(SX_NLP, X(s->q1[k] * 5 >> 2));
    Fk(SX_NLP, X((s->q1[k] - s->q2[k]) * 5 >> 2));
    Fk(SX_NLP, X(w[k] * 3 >> 1));
    Fk(SX_NLP, X((s->q1[k] - w[k]) * (first ? 3 : 6) >> 1));
    X(SX_XONE);  X(s->qe * 26 - 384);  X(fresh * SX_XONE);
    X((m > 4) * SX_XONE);  X((s->prev > 4) * SX_XONE);
    X((s->prev == 1) * SX_XONE);  X((m == 1) * SX_XONE);
    X((s->gn[0] + s->gn[1] + s->gn[2]) * 4);
    v = field(c, enc, SN_LSP + seq[i], n, 6, c->k->lsp);
    Fk(q->n, w[q->at + k] += q->book[v * q->n + k] * q->mul));
}

static INLINE void taps(const i32 * x, int lag, i32 (* t)[SX_SUB]) {
  int i, k;
  Fi(3,
    const int p = lag + 1 - i;
    Fk(SX_SUB,
      t[2 - i][k] = k < p ? x[k - p] : k < p + lag ? x[k - p - lag] : 0));
}

static INLINE void gain_get(sx_ctx * c, const int enc, int m, int j, int lag,
                            int step, const lagcor * r, i32 olb,
                            const i32 (* t)[SX_SUB], int w) {
  sx_state * s = &c->s;
  const int bits = sx_lows[m].gb;
  i16 * x = c->x;
  int n = 0, i, k, v;
  i16 t6[3][SX_TAPS];
  i32 g[6], q[6], z, e;
  if (!c->k->lag) goto code;
  memset(t6, 0, sizeof t6);
  Fi(3, Fk(SX_SUB, t6[i][k] = (i16) (t[i][k] >> w)));
  sx_op->taps((const i16 (*)[SX_TAPS]) t6, q);
  z = (q[0] + q[3] + q[5]) / 3 + 1;
  Fi(6, g[i] = (i32) blr_fdiv((int64_t) q[i] * 512, z));
  e = (lg2((u32) z / SX_SUB + 1) >> 1) + (w - 6) * 256 - olb;
  X(SX_XONE);
  X(e);  X(CLAMP(e, -1023, 1023) * CLAMP(e, -1023, 1023) / 853);  X(MAX(e, 0));
  X(g[0] - 512);  X(g[3] - 512);  X(g[5] - 512);  X(g[1]);  X(g[4]);  X(g[2]);
  if (sx_lows[m].pb) {
    const int l = s->lag, lo = MAX(l - 1, 0), hi = MIN(l + 1, SX_NLAG - 1);
    X(r->r0[lo]);  X(r->r0[l]);  X(r->r0[hi]);
    X(r->r1[lo]);  X(r->r1[l]);  X(r->r1[hi]);
  } else PAD(16);
  Fk(3, X(s->gn[k] * 6));
  HOT1(MIN(ABS(step), 7), 8);  HOT1(j, 4);  HOT1(m, SX_NMODE);
  X((s->prev < 2) * SX_XONE);  X(lag * 5 >> 1);
  X((s->qe - s->qe2) * 77);  X(s->sg[0] * 64 - 256);  X(s->sg[1] * 64 - 256);
  X(s->gain * (bits == 5 ? 8 : 2) - 128);
  Fk(SX_NLP, X(s->q1[k] * 5 >> 2));
  Fk(4, X(s->liy[k] - olb));  Fk(4, X(s->lix[k] - olb));
code:
  v = field(c, enc, bits == 7 ? SN_PG7 : SN_PG5, n, bits,
            c->k->lag);
  s->gain = v;
  Fk(3, s->gn[k] = (bits == 7 ? sx_gain7 : sx_gain5)[3 * v + k] + 32);
}

static INLINE int sub_get(sx_ctx * c, const int enc, int m, int j, int step,
                          i32 lp, i32 fused, i32 olb) {
  sx_state * s = &c->s;
  const int bits = sx_lows[m].sg;
  i16 * x = c->x;
  int n = 0, k, v;
  X(SX_XONE);  X(lp);  X(CLAMP(lp, -1023, 1023) * CLAMP(lp, -1023, 1023) / 853);
  X(MAX(lp, 0));  X(MAX(lp + 256, 0));
  HOT1(j, 4);  HOT1(s->sg[0], 8);
  X(s->sg[1] * 64 - 256);  X(s->sg[2] * 64 - 256);  X(s->sg[3] * 64 - 256);
  X(fused / MAX(j, 1) - 256);  X(j == 3 ? fused / 3 - 256 : 0);
  X(j == 2 ? fused / 2 - 256 : 0);
  Fk(4, X(s->liy[k] - olb));  Fk(4, X(s->lix[k] - olb));
  Fk(3, X(s->gn[k] * 4));  X(MIN(ABS(step), 7) * 77);
  Fk(SX_NLP, X(s->q1[k] * 5 >> 2));
  X((s->qe - s->qe2) * 77);  X(s->qe * 26 - 384);
  X((m == 4) * SX_XONE);  X((m == 6) * SX_XONE);  X((m == 7) * SX_XONE);
  PAD(52);
  v = field(c, enc, bits == 3 ? SN_SG3 : SN_SG1, n, bits, c->k->syn);
  s->sg[3] = s->sg[2];  s->sg[2] = s->sg[1];  s->sg[1] = s->sg[0];
  s->sg[0] = v;
  return v;
}

#define IN_STATIC 20
#define IN_PAST   12
#define IN_LTP    9
#define IN_NEAR   5
#define IN_SPAN   16
#define IN_PRE    8

static INLINE i32 norm(i32 v, u32 inv) {
  const i32 r = (i32) ((int64_t) v * inv >> 16);
  return CLAMP(r, -32768, 32767);
}

static INLINE u32 inverse(u32 g) { return ((u32) 1 << 26) / MAX(g, 16); }

#define Fo(n, ...) for (o = 0; o < (n); o++) { __VA_ARGS__; }

static INLINE i32 in_amp(int w, u32 g, int o) {
  return (i32) ((int64_t) w * g * (o ? 119156 : 262144) >> 25);
}

static INLINE void inno(sx_ctx * c, const int enc, int m, int j, int lag,
                        int qe, int sg, u32 g, const i32 * lp, i32 * y) {
  sx_state * s = &c->s;
  const sx_low * q = sx_lows + m;
  const int d = SX_SUB / q->ns, bits = q->sb;
  const u32 inv = inverse(g);
  const i32 lg = lg2(g) - 8 * 256;
  i32 ys[IN_PAST + SX_SUB], ls[SX_SUB + IN_SPAN];
  i32 h[SX_NW * SX_HMAX];
  i16 yc[IN_PAST + SX_SUB], lc[IN_PRE + SX_SUB + IN_SPAN], xc[IN_NEAR + SX_SUB];
  i16 * x = c->x;
  int n = 0, i, k, o, v, pos[IN_LTP];
  if (j >= c->k->inn) {
    Fk(q->dbl + 1,
      Fi(q->ns,
        const i8 * w = q->book + plain(c, enc, bits) * d;
        Fo(d, y[i * d + o] += in_amp(w[o], g, k))));
    return;
  }
  Fk(IN_PAST, ys[k] = norm(y[k - IN_PAST], inv));
  memset(ys + IN_PAST, 0, SX_SUB * sizeof *ys);
  Fk(IN_PAST + SX_SUB, yc[k] = clip(ys[k]));
  memset(lc, 0, sizeof lc);
  Fk(SX_SUB, ls[k] = norm(lp[k], inv) >> 1;  lc[k + IN_PRE] = clip(ls[k]));
  Fk(IN_NEAR,
    xc[k] = clip(norm(s->exc[SX_HIST + SX_SUB * j + k - IN_NEAR], inv) >> 1));
  X(SX_XONE);
  X((level(lp, 1) - lg) * 106 >> 8);
  Fk(SX_NLP, X(s->q1[k] * 5 >> 2));
  Fk(IN_LTP, pos[k] = (k - 2) * d / IN_NEAR);
  Fk(3, X(s->gn[k] * 4));  X(sg * 64 - 256);  X(qe * 26 - 384);
  X((lag * 5 >> 1) - 128);  X((j == 0) * SX_XONE);  X((j == 3) * SX_XONE);
  Fk(q->dbl + 1, o = k;
    { i32 base[SX_NW * SX_HMAX];
      const int id = o ? SN_INN2 : SN_INN + m;
      u32 used = 0;
      memset(base, 0, sizeof base);
      sx_net_first(&c->nets, id, x, 0, IN_STATIC, base);
      Fi(q->ns,
        const int at = i * d;
        const i32 * a = ys + IN_PAST + at;
        u32 e = 0;
        int u;
        n = IN_STATIC;
        HOT1(i, 8);
        memcpy(x + n, yc + at, IN_PAST * sizeof *x);  n += IN_PAST;
        for (u = 0; u < IN_LTP; u++) x[n + u] = lc[IN_PRE + at + pos[u]];
        n += IN_LTP;
        memcpy(x + n, xc + at, IN_NEAR * sizeof *x);  n += IN_NEAR;
        for (u = 1; u <= d && u <= IN_PAST; u++) e += (u32) (a[-u] * a[-u]);
        X((lg2(e / (u32) MIN(d, IN_PAST) + 3277) - 16 * 256) * 181 >> 8);
        X(at ? (lg2(used / (u32) at + 3277) - 16 * 256) * 181 >> 8 : 0);
        if (o) {
          memcpy(x + n, yc + IN_PAST + at, IN_NEAR * sizeof *x);  n += IN_NEAR;
          PAD(62);
        }
        memcpy(h, base, sizeof h);
        sx_net_first(&c->nets, id, x, IN_STATIC, n, h);
        v = last(c, enc, id, h, fetch(c, enc, bits));
        store(c, enc, bits, v);
        { const i8 * w = q->book + v * d;
          i32 * z = ys + IN_PAST + at;
          for (u = 0; u < d; u++) {
            const i32 t = o ? w[u] * 931 >> 8 : w[u] * 8;
            z[u] += t;  used += (u32) (t * t);
            yc[IN_PAST + at + u] = clip(z[u]);
            xc[at + IN_NEAR + u] = clip(ls[at + u] + (z[u] >> 1));
            y[at + u] += in_amp(w[u], g, o);
          } }); });
}

static INLINE void low_get(sx_ctx * c, const int enc, int m, i32 * rl) {
  sx_state * s = &c->s;
  const sx_low * q = sx_lows + m;
  const int fresh = s->prev == 0;
  i32 w[SX_NLP], olb, fused = 0;
  i16 * x = c->x;
  int j, k, v, n = 0, ol, fg = 0, qe;
  lagcor r;
  lsp_get(c, enc, m, fresh, w);
  memcpy(s->q2, fresh ? w : s->q1, sizeof w);  memcpy(s->q1, w, sizeof w);
  if (q->ol) {
    if (c->k->lag) {
      i16 sw[SX_WIN];
      int sh;
      window(s->exc + SX_HIST, sw, &sh);
      lag_cor(sw, &r);
      ol = lag_code(c, enc, &r, SX_NLG - 1);
    } else ol = lag_plain(c, enc);
    s->lag2 = s->lag;  s->lag = ol;
  }
  if (q->fg) {
    v = fetch(c, enc, 4);
    fg = tree(c, enc, T_FG + s->qe * 16, 4, v) - 16;
    store(c, enc, 4, fg);
  }
  HOT1(m, SX_NMODE);  HOT1(s->prev, SX_NMODE);
  X(SX_XONE);  X(s->qe * 38 - 563);  X(s->qe2 * 38 - 563);
  X((s->qe - s->qe2) * 77);
  Fk(SX_NLP, X(w[k] * 5 >> 2));  Fk(SX_NLP, X((w[k] - s->q2[k]) * 5 >> 2));
  Fk(4, X(s->liy[k] * 2 / 5));  Fk(4, X(s->lix[k] * 2 / 5));
  X((s->gn[0] + s->gn[1] + s->gn[2]) * 4);  X(fg * 26);
  qe = field(c, enc, SN_QE, n, 5, c->k->syn);
  s->qe2 = s->qe;  s->qe = qe;
  if (m == 1) {
    v = fetch(c, enc, 4);
    v = tree(c, enc, T_DTX, 4, v) - 16;
    store(c, enc, 4, v);
  }
  olb = (qe * 211 + 1) >> 1;
  Fj(SX_NSUB,
    i32 * e = s->exc + SX_HIST + SX_SUB * j, * y = s->inn + SX_HIST + SX_SUB * j;
    i32 t[3][SX_SUB], lp[SX_SUB];
    i16 sw[SX_WIN];
    int step = 0, sh = 0, sg = 0, lag;
    u32 g = sx_olg[qe];
    rl[j] = at_pi(s->q2, s->q1, j, SX_NLP, LSP_NB);
    if (q->pb) {
      if (c->k->lag) {
        window(e, sw, &sh);
        lag_cor(sw, &r);
        k = s->gn[0] + s->gn[1] + s->gn[2];
        k = lag_code(c, enc, &r, k > 51 ? 3 : k > 32 ? 2 : k > 16);
      } else k = lag_plain(c, enc);
      step = k - s->lag;  s->lag2 = s->lag;  s->lag = k;
    } else if (q->gb) window(e, sw, &sh);
    lag = s->lag + SX_LAG0;
    if (!c->k->syn) {
      if (q->gb) s->gain = field(c, enc, q->gb == 7 ? SN_PG7 : SN_PG5, 0, q->gb, 0);
      if (q->sg) field(c, enc, q->sg == 3 ? SN_SG3 : SN_SG1, 0, q->sg, 0);
      Fk((q->dbl + 1) * q->ns, plain(c, enc, q->sb));
      continue;
    }
    taps(e, lag, t);
    if (q->gb)
      gain_get(c, enc, m, j, lag, step, &r, olb, (const i32 (*)[SX_SUB]) t, sh);
    else { s->gn[0] = s->gn[2] = 0;  s->gn[1] = MIN(fg * 273 >> 6, 63); }
    Fk(SX_SUB,
      lp[k] = (i32) (((int64_t) t[0][k] * s->gn[0] +
                      (int64_t) t[1][k] * s->gn[1] +
                      (int64_t) t[2][k] * s->gn[2]) >> 6));
    if (q->sg) {
      sg = sub_get(c, enc, m, j, step, level(lp, 1) - olb, fused, olb);
      g = (u32) ((uint64_t) g * (q->sg == 3 ? sx_sg3 : sx_sg1)[sg] >> 14);
    }
    if (q->ns) inno(c, enc, m, j, lag, qe, sg, g, lp, y);
    Fk(SX_SUB,
      const int64_t z = (int64_t) lp[k] + y[k];
      e[k] = (i32) CLAMP(z, -SX_AMP, SX_AMP));
    s->liy[j] = level(y, 410);  s->lix[j] = level(e, 410);
    fused += (i32) MIN(pow2(2 * (s->liy[j] - olb) + 8 * 256), 2048));
}

static INLINE u32 shape_at(const sx_high * q, const i8 ** w, int v, int d) {
  *w = q->book + (v & ((1 << q->sb) - 1)) * d;
  return q->sign && v >> q->sb;
}

#define HI_STATIC 10
#define HI_PAST   8

static INLINE i32 hi_amp(int w, u32 g, int o) {
  return (i32) ((int64_t) w * g * (o ? 104858 : 262144) >> 25);
}

static INLINE void high_shape(sx_ctx * c, const int enc, int l, int m, int j,
                              int qg, u32 g, const i32 * lo) {
  sx_state * s = &c->s;
  const sx_high * q = sx_highs + m;
  const int d = SX_SUB / q->ns, bits = q->sb + q->sign;
  const u32 inv = inverse(g);
  i32 ys[HI_PAST + SX_SUB], * y = s->hin + SX_HIST + SX_SUB * j;
  i16 * x = c->x;
  const i32 el = level(lo, 1) * 2;
  int n = 0, i, k, o;
  if (j >= c->k->inn) {
    Fk(q->dbl + 1,
      Fi(q->ns,
        const i8 * w;
        const int v = plain(c, enc, bits), neg = (int) shape_at(q, &w, v, d);
        Fo(d, y[i * d + o] += hi_amp(neg ? -w[o] : w[o], g, k))));
    return;
  }
  memset(ys, 0, sizeof ys);
  Fk(j ? HI_PAST : 0, ys[k] = norm(y[k - HI_PAST], inv));
  X(SX_XONE);  X(qg * 32 - 256);  Fk(SX_NHP, X(s->h1[l][k] * 5 >> 2));
  Fk(q->dbl + 1, o = k;
    { i32 base[SX_NW * SX_HMAX], h[SX_NW * SX_HMAX];
      const int id = o ? SN_HINN2 : SN_HINN + m - 2;
      u32 used = 0;
      memset(base, 0, sizeof base);
      sx_net_first(&c->nets, id, x, 0, HI_STATIC, base);
      Fi(q->ns,
        const int at = i * d;
        i32 * a = ys + HI_PAST + at;
        const i8 * w;
        uint64_t e = 0;
        int u, v, neg;
        n = HI_STATIC;
        HOT1(i, 6);
        for (u = 0; u < HI_PAST; u++) X(a[u - HI_PAST] * 3 >> 1);
        for (u = 0; u < d; u++) e += (uint64_t) ((int64_t) lo[at + u] * lo[at + u]);
        X((lg2(e / (u32) d + 1) - 12 * 256 - el) * 177 >> 8);
        X(at ? (lg2(used / (u32) at + 3277) - 16 * 256) * 181 >> 8 : 0);
        if (o) {
          for (u = 0; u < 8; u++) X(a[u] * 2);
        }
        memcpy(h, base, sizeof h);
        sx_net_first(&c->nets, id, x, HI_STATIC, n, h);
        v = last(c, enc, id, h, fetch(c, enc, bits));
        store(c, enc, bits, v);
        neg = (int) shape_at(q, &w, v, d);
        for (u = 0; u < d; u++) {
          const i32 z = neg ? -w[u] : w[u], t = o ? z * 819 >> 8 : z * 8;
          a[u] += t;
          if (!o) used += (u32) (t * t);
          y[at + u] += hi_amp(z, g, o);
        }); });
}

static INLINE void high_get(sx_ctx * c, const int enc, int l, int m, int w,
                            i32 * rl, i32 * els) {
  sx_state * s = &c->s;
  const sx_high * q = sx_highs + w;
  const int was = s->wm[l], fresh = was == 0 || was > 7;
  i32 cur[SX_NHP], nr[SX_NSUB], ne[SX_NSUB];
  i16 * x = c->x;
  int i, j, k, v, n;
  s->wm[l] = w;
  memset(cur, 0, sizeof cur);
  Fi(2,
    n = 0;  X(SX_XONE);
    Fk(SX_NHP, X(s->h1[l][k] * 5 >> 2));  Fk(SX_NHP, X(cur[k] * 5 >> 2));
    Fk(SX_NHP, X((s->h1[l][k] - cur[k]) * (i ? 10 : 5) >> 2));
    Fk(SX_NLP, X(s->q1[k] * 5 >> 2));
    Fk(SX_NHP, X((l == 2 ? s->h1[1][k] : s->h1[l][k] - s->h2[l][k]) * 5 >> 2));
    HOT1(w - 1, 4);  X(fresh * SX_XONE);  X((m > 4) * SX_XONE);
    X((m == 1) * SX_XONE);  X(s->qe * 26 - 384);  PAD(52);
    v = field(c, enc, SN_HLSP + (l - 1) * 2 + i, n, 6, c->k->lsp);
    Fk(SX_NHP, cur[k] += sx_hlspb[i][v * SX_NHP + k] * (i ? 2 : 4)));
  memcpy(s->h2[l], fresh ? cur : s->h1[l], sizeof cur);
  memcpy(s->h1[l], cur, sizeof cur);
  if (!c->k->syn) {
    Fj(SX_NSUB,
      if (!q->ns) { field(c, enc, SN_FOLD + l - 1, 0, 5, 0);  continue; }
      field(c, enc, SN_HCG, 0, 4, 0);
      Fk((q->dbl + 1) * q->ns, plain(c, enc, q->sb + q->sign)));
    return;
  }
  Fj(SX_NSUB,
    const i32 rh = at_pi(s->h2[l], s->h1[l], j, SX_NHP, LSP_HB);
    const i32 fr = rl[j] - rh, el = l == 1 && !q->ns ? s->liy[j] : els[j];
    const i32 * lo = s->exc + SX_HIST + SX_SUB * j;
    i32 * eh = s->ehl[l], e;
    const i32 p1 = eh[3] + fr - el, p2 = (eh[3] + eh[2]) / 2 + fr - el;
    nr[j] = at_zero(s->h2[l], s->h1[l], j, SX_NHP, LSP_HB);
    n = 0;  X(SX_XONE);
    if (!q->ns) {
      X((p1 * 71 >> 6) * 3 / 4 - 230);  X((p2 * 71 >> 6) * 3 / 4 - 230);
      X((p1 - p2) * 5 / 3);
      X(s->fold[l][0] * 26 - 384);  X(s->fold[l][1] * 26 - 384);
    } else {
      X((p1 >> 1) - 307);  X(p2 >> 1);
      X(((eh[0] + eh[1] + eh[2] + eh[3]) / 4 + fr - el) >> 1);
      X(s->hcg[0] * 51 - 384);  X(s->hcg[1] * 51 - 384);
    }
    X(fr >> 1);  X(el * 3 / 10 - 384);  HOT1(j, 4);
    Fk(4, X(s->liy[k] * 3 / 10 - 384));  Fk(4, X(s->lix[k] * 3 / 10 - 384));
    Fk(SX_NHP, X(cur[k] * 5 >> 2));  Fk(SX_NLP, X(s->q1[k] * 5 >> 2));
    Fk(4, X(eh[k] * 3 / 10 - 256));  X(fresh * SX_XONE);
    X((was == w) * SX_XONE);  X((m > 4) * SX_XONE);  X((m == 1) * SX_XONE);
    X(s->qe * 26 - 384);
    if (!q->ns) {
      PAD(48);
      v = field(c, enc, SN_FOLD + l - 1, n, 5, c->k->syn);
      s->fold[l][1] = s->fold[l][0];  s->fold[l][0] = v;
      e = el - fr + ((v - 10) * 1477 >> 5);
    } else {
      i32 lg;
      X((w == 2) * SX_XONE);  X((w == 4) * SX_XONE);  PAD(52);
      v = field(c, enc, SN_HCG, n, 4, c->k->syn);
      s->hcg[1] = s->hcg[0];  s->hcg[0] = v;
      lg = lg2(sx_hcg[v]) - 12 * 256 + el - fr;
      high_shape(c, enc, l, w, j, v, MIN(pow2(lg + 8 * 256), SX_GTOP), lo);
      e = level(s->hin + SX_HIST + SX_SUB * j, 41);
    }
    eh[0] = eh[1];  eh[1] = eh[2];  eh[2] = eh[3];
    eh[3] = ne[j] = CLAMP(e, -SX_LTOP, SX_LTOP));
  memcpy(rl, nr, sizeof nr);  memcpy(els, ne, sizeof ne);
}

static INLINE void shift(i32 * x) {
  memmove(x, x + SX_FRAME, SX_HIST * sizeof *x);
  memset(x + SX_HIST, 0, SX_FRAME * sizeof *x);
}

static INLINE int high_kind(sx_ctx * c, const int enc, int l, int m) {
  int w = SX_NOHIGH;
  if (enc && c->end - c->at >= 4 && c->b[c->at >> 3] >> (7 - (c->at & 7)) & 1) {
    const sz at = c->at;
    w = fetch(c, enc, 4) & 7;
    if (w >= SX_NHIGH || c->end - at < (sz) sx_highbits(w)) {
      w = SX_NOHIGH;  c->at = at;
    }
  }
  w = tree(c, enc, T_HIGH + ((l - 1) * SX_NMODE * 10 + m * 10 + c->s.wm[l]) * 16,
           4, w) - 16;
  if (w != SX_NOHIGH) {
    FATAL_UNLESS(w < SX_NHIGH, "invalid Speex submode %d", w);
    store(c, enc, 4, 8 | w);
  }
  return w;
}

static INLINE void frame(sx_ctx * c, const int enc, int m) {
  sx_state * s = &c->s;
  i32 rl[SX_NSUB], els[SX_NSUB];
  int l;
  shift(s->exc);  shift(s->inn);
  memset(rl, 0, sizeof rl);
  if (m) low_get(c, enc, m, rl);
  else {
    memset(s->liy, 0, sizeof s->liy);  memset(s->lix, 0, sizeof s->lix);
  }
  memcpy(els, s->lix, sizeof els);
  if (c->nlay > 1) shift(s->hin);
  for (l = 1; l < c->nlay; l++) {
    const int w = high_kind(c, enc, l, m);
    if (w != SX_NOHIGH && w) high_get(c, enc, l, m, w, rl, els);
    else s->wm[l] = w;
  }
  s->prev = m;
}

static INLINE void raw_bits(sx_ctx * c, const int enc, int n, int at) {
  while (n > 0) {
    const int k = MIN(n, 8);
    int v = fetch(c, enc, k);
    v = tree(c, enc, at, k, v) - (1 << k);
    store(c, enc, k, v);  n -= k;
  }
}

static int mode_get(sx_ctx * c, const int enc) {
  sx_state * s = &c->s;
  i16 * x = c->x;
  int n = 0, k, m = fetch(c, enc, 5);
  HOT1(s->prev, SX_NMODE);  HOT1(s->prev2, SX_NMODE);
  X(SX_XONE);  X(s->qe * 38 - 563);  X((s->qe - s->qe2) * 77);
  X((s->gn[0] + s->gn[1] + s->gn[2]) * 4);
  Fk(4, X(s->lix[k] * 2 / 5));  Fk(4, X(s->liy[k] * 2 / 5));
  Fk(4, X(s->sg[k] * 64 - 256));
  if (c->k->syn) m = sym(c, enc, SN_MODE, n, m);
  else m = tree(c, enc, T_DTX + 16, 5, m) - 32;
  FATAL_UNLESS(m < SX_NMODE, "invalid Speex submode %d", m);
  store(c, enc, 5, m);
  s->prev2 = s->prev;
  return m;
}

static int peek_kind(sx_ctx * c) {
  const sz at = c->at, left = c->end - at;
  int k = SX_END, v;
  if (left < 5) return SX_END;
  v = fetch(c, 1, 5);
  if (v < SX_NMODE) k = left >= (sz) sx_lowbits(v) ? SX_NFRAME : SX_END;
  else if (v == SX_IDMSG && left >= 9) {
    v = fetch(c, 1, 4);
    k = left >= 9 + (sz) sx_msgbits[v] ? SX_MSG : SX_END;
  } else if (v == SX_IDUSER && left >= 9) {
    v = fetch(c, 1, 4);
    k = left >= 14 + 8 * (sz) v ? SX_USER : SX_END;
  }
  c->at = at;
  return k;
}

static INLINE void tail(sx_ctx * c, const int enc) {
  const int pad = (int) (0 - c->at) & 7;
  const int want = pad ? (1 << (pad - 1)) - 1 : 0;
  const sz at = c->at;
  sz n = 0;
  int i, k, v, same = 0, prev = 0;
  if (enc) {
    same = c->end - at == (sz) pad && fetch(c, enc, pad) == want;  c->at = at;
  }
  if (bit(c, enc, T_TAIL, same)) { store(c, enc, pad, want);  return; }
  Fi(pad,
    v = fetch(c, enc, 1);
    v = enc ? (rc_enc_bits(c->e, (u32) v, 1), v) : (int) rc_dec_bits(c->d, 1);
    store(c, enc, 1, v));
  if (enc) n = (c->end - c->at) >> 3;
  k = tree(c, enc, T_LEN, 5, enc ? (int) blr_ilog((u32) n) : 0) - 32;
  if (k > 1) {
    if (enc) rc_enc_bits(c->e, n & (((sz) 1 << (k - 1)) - 1), k - 1);
    else n = (sz) 1 << (k - 1) | (sz) rc_dec_bits(c->d, k - 1);
  } else n = (sz) k;
  while (n--) {
    if (!enc) FATAL_UNLESS(!rc_dec_spent(c->d), "truncated Speex packet");
    v = fetch(c, enc, 8);
    v = tree(c, enc, T_BYTE + prev * 256, 8, v) - 256;
    store(c, enc, 8, v);  prev = v;
  }
}

static INLINE void packet(sx_ctx * c, const int enc) {
  int nf = 0, k;
  for (;;) {
    const int f = nf < c->fpp;
    int v;
    if (!enc) FATAL_UNLESS(!rc_dec_spent(c->d), "truncated Speex packet");
    k = enc ? peek_kind(c) : 0;
    if (bit(c, enc, T_FRAME + f, k == SX_NFRAME)) {
      frame(c, enc, mode_get(c, enc));  nf++;
      continue;
    }
    k = tree(c, enc, T_KIND, 2, k) - 4;
    FATAL_UNLESS(k <= SX_USER, "invalid Speex packet");
    if (k == SX_END) break;
    fetch(c, enc, 5);
    store(c, enc, 5, k == SX_MSG ? SX_IDMSG : SX_IDUSER);
    v = fetch(c, enc, 4);
    v = tree(c, enc, T_ID, 4, v) - 16;
    store(c, enc, 4, v);
    if (k == SX_MSG) raw_bits(c, enc, sx_msgbits[v], T_MSG + v * 256);
    else raw_bits(c, enc, 5 + 8 * v, T_MSG + 7 * 256);
  }
  tail(c, enc);
}

void sx_enc(sx_ctx * c, rc_enc * e, const u8 * b, sz n) {
  c->e = e;  c->b = (u8 *) b;  c->at = 0;  c->end = n * 8;
  packet(c, 1);
}

sz sx_dec(sx_ctx * c, rc_dec * d, u8 * b, sz cap) {
  c->d = d;  c->b = b;  c->at = 0;  c->end = cap * 8;
  packet(c, 0);
  return c->at >> 3;
}

int sx_init(sx_ctx * c, int cfg) {
  sz i;
  memset(c, 0, sizeof *c);
  Fi(ARRAY_LEN(CFGS), if (CFGS[i].id == cfg) c->k = &CFGS[i].k);
  if (!c->k) return 0;
  sx_nets_init(&c->nets, 1 + (c->k->two != 0));
  c->nets.la[0] = c->k->la;  c->nets.la[1] = 3;
  c->p = xmalloc(T_N * sizeof *c->p);  c->cn = xcalloc(T_N, 1);
  rc_probs_init(c->p, T_N);
  return 1;
}

void sx_free(sx_ctx * c) {
  sx_nets_free(&c->nets);
  xfree(c->p);  xfree(c->cn);
}

void sx_begin(sx_ctx * c, int layers, int fpp) {
  memset(&c->s, 0, sizeof c->s);
  c->nlay = CLAMP(layers, 1, SX_NLAY);  c->fpp = MAX(fpp, 1);
}

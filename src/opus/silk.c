/*  Copyright (C) 2026 Kamila Szewczyk

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, version 3.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <http://www.gnu.org/licenses/>.  */

#define SK_NT    4
#define SK_NP    17
#define SK_NODE  (SK_NT * SK_NP * (SK_NP - 1) / 2)
#define SK_HIST  1024
#define SK_FRM   320
#define SK_LAGW  8
#define SK_LAGMIN 16
#define SK_NF    4
#define SK_NTYPE 8
#define SK_NSUM  7
#define SK_NHST  3
#define SK_N3    54
#define SK_PBITS 22
#define SK_CBITS 10
#define SK_CMAX  ((1 << SK_CBITS) - 1)
#define SK_LIM0  1000
#define SK_LIM3  500
#define SK_CONF  10
#define SK_XQ    6
#define SK_NMAX  4095
#define SK_NREG  128
#define SK_ERR   192
#define SK_WQ    14
#define SK_WLR   12
#define SK_W1    20000
#define SK_W2    49152
#define SK_W3    81920
#define SK_WMAX  (8 << 16)
#define SK_ADD0  20
#define SK_ADD3  4

extern const unsigned char silk_shell_code_table0[152];
extern const unsigned char silk_shell_code_table1[152];
extern const unsigned char silk_shell_code_table2[152];
extern const unsigned char silk_shell_code_table3[152];
extern const unsigned char silk_shell_code_table_offsets[17];
extern const unsigned char silk_sign_iCDF[42];

typedef struct { short n, lag;  u32 gain; } sk_flt;

typedef struct {
  short root[SK_NT][SK_NP], kid[SK_NODE][2];
  u8 cut[SK_NODE];
  u32 shp[SK_NODE][SK_NHST];
  u8 was[2];
  u32 s0[SK_NTYPE][SK_NSUM], s3[SK_NTYPE][SK_NSUM][SK_N3];
  i32 w[SK_NTYPE][2 + 2 * SK_NF];
  u16 rt0[SK_CMAX + 1], rt3[SK_CMAX + 1];
  i16 x[2][SK_HIST + SK_FRM], c[2][SK_NF][SK_HIST + SK_LAGW];
  u32 e[2][SK_HIST + SK_FRM + 1];
  const sk_flt * f;
  i32 pr[SK_NF];
  int nf, nodes, ch, lag, type, done, pend;
} sk_st;

static const sk_flt SK_F0[] = { { 32, 1, 1610613 } };
static const sk_flt SK_F1[] = { { 128, 1, 3221225 } };
static const sk_flt SK_F2[] = { { 256, 1, 3435974 }, { 32, 0, 2147484 } };
static const sk_flt SK_F3[] = {
  { 1024, 1, 3435974 }, { 256, 1, 3435974 }, { 32, 1, 2147484 },
  { 16, 0, 2147484 }
};
static const struct { const sk_flt * f;  int n; } SK_SET[] = {
  { SK_F0, 1 }, { SK_F1, 1 }, { SK_F2, 2 }, { SK_F3, 4 }
};

typedef struct { sk_st sk;  int sk_lev; } ost_140;
enum { OSTO_140 = OST_NEXT(OSTO_85, ost_85) };
#define sk (&OS_(ost_140, OSTO_140)->sk)
#define sk_lev (OS_(ost_140, OSTO_140)->sk_lev)

static int sk_build(const u16 * f, int lo, int hi) {
  int id, i, s = lo, best = 1 << 30, tot = 0, acc = 0, a = 0, p;
  if (lo == hi) return -1 - lo;
  id = sk->nodes++;
  for (i = lo; i <= hi; i++) tot += f[i];
  for (i = lo; i < hi; i++) {
    acc += f[i];
    if (ABS(2 * acc - tot) < best) {
      best = ABS(2 * acc - tot);  s = i;  a = acc;
    }
  }
  p = (int) (((u32) (tot - a) << 16) / (u32) tot);
  sk->cut[id] = (u8) s;
  Fi(SK_NHST, sk->shp[id][i] = (u32) CLAMP(p, 64, 65472) <<
                               (SK_PBITS - 16 + SK_CBITS));
  p = sk_build(f, lo, s);  sk->kid[id][0] = (short) p;
  p = sk_build(f, s + 1, hi);  sk->kid[id][1] = (short) p;
  return id;
}

static void sk_init(void) {
  static const unsigned char * const T[SK_NT] = {
    silk_shell_code_table0, silk_shell_code_table1, silk_shell_code_table2,
    silk_shell_code_table3
  };
  int i, j, k;
  memset(sk, 0, sizeof *sk);
  cm_prepare();
  sk->f = SK_SET[sk_lev].f;  sk->nf = SK_SET[sk_lev].n;
  Fi(SK_NT, for (j = 1; j < SK_NP; j++) {
    const unsigned char * t = T[i] + silk_shell_code_table_offsets[j];
    u16 f[SK_NP];
    Fk(j + 1, f[k] = (u16) MAX((k ? t[k - 1] : 256) - t[k], 1));
    k = sk_build(f, 0, j);  sk->root[i][j] = (short) k;
  });
  Fi(SK_CMAX + 1,
    sk->rt0[i] = (u16) (65536 / (i + SK_ADD0));
    sk->rt3[i] = (u16) (65536 / (i + SK_ADD3)));
  Fi(SK_NTYPE,
    Fj(SK_NSUM,
      u32 p = (u32) silk_sign_iCDF[MIN(i, 5) * 7 + j]
              << (SK_PBITS - 8 + SK_CBITS);
      sk->s0[i][j] = p;
      Fk(SK_N3, sk->s3[i][j][k] = p));
    sk->w[i][0] = 65536;
    sk->w[i][1] = SK_W1;  sk->w[i][2] = SK_W2;  sk->w[i][3] = SK_W3);
}

static void sk_level(const ocfg * c) {
  sk_lev = c->acm ? c->feat & OF_ACMS ? 2 : 3 : c->lev >= 7;
}

static INLINE u32 sk_upd(u32 s, int bit, const u16 * rt, u32 lim) {
  u32 n = s & SK_CMAX;
  i32 p = (i32) (s >> SK_CBITS);
  p += (i32) ((int64_t) ((bit ? (1 << SK_PBITS) - 1 : 0) - p) * rt[n] >> 16);
  return (u32) p << SK_CBITS | (n + (n < lim));
}

static INLINE int sk_str(u32 s) { return cm_str16[s >> 16]; }

static INLINE int sk_code(u32 p1, int bit) {
  u32 p0 = 65536 - p1;
  p0 = CLAMP(p0, 32, 65504);
  PROF(prof_sym(om_comp, bit ? p0 : 0, bit ? 65536 : p0, 65536));
  return om_fbit(p0, bit);
}

int om_shell(int t, int p, int v) {
  int id = sk->root[t][p], ch = orec_sfr >> 1 & 1, h = MIN(sk->was[ch], SK_NHST - 1);
  PROF(prof_osite = OREC_S_SILK_SHELL);
  do {
    u32 * c = &sk->shp[id][h];
    int bit = sk_code(*c >> 16, v > sk->cut[id]);
    *c = sk_upd(*c, bit, sk->rt0, SK_LIM0);
    id = sk->kid[id][bit];
  } while (id >= 0);
  PROF(prof_osite = -1);
  sk->was[ch] = (u8) (-1 - id);
  return -1 - id;
}

static INLINE i32 sk_dot(const i16 * x, const i16 * w, int n) {
  int i;
#if OM_SSE2
  __m128i s = _mm_setzero_si128();
  for (i = 0; i < n; i += 8)
    s = _mm_add_epi32(s, _mm_madd_epi16(
          _mm_loadu_si128((const __m128i *) (const void *) (x + i)),
          _mm_loadu_si128((const __m128i *) (const void *) (w + i))));
  s = _mm_add_epi32(s, _mm_srli_si128(s, 8));
  s = _mm_add_epi32(s, _mm_srli_si128(s, 4));
  return (i32) _mm_cvtsi128_si32(s);
#else
  u32 s = 0;
  Fi(n, s += (u32) ((i32) x[i] * w[i]));
  return (i32) s;
#endif
}

static INLINE void sk_train(const i16 * x, i16 * w, int e, int n) {
  int i;
#if OM_SSE2
  __m128i s = _mm_set1_epi16((short) e), one = _mm_set1_epi16(1);
  for (i = 0; i < n; i += 8) {
    __m128i t = _mm_loadu_si128((const __m128i *) (const void *) (x + i));
    t = _mm_mulhi_epi16(_mm_add_epi16(t, t), s);
    t = _mm_srai_epi16(_mm_add_epi16(t, one), 1);
    t = _mm_adds_epi16(t, _mm_loadu_si128((const __m128i *) (const void *)
                                          (w + i)));
    _mm_storeu_si128((__m128i *) (void *) (w + i), t);
  }
#else
  Fi(n,
    i32 v = w[i] + (((x[i] * 2 * e >> 16) + 1) >> 1);
    w[i] = (i16) CLAMP(v, -32768, 32767));
#endif
}

static INLINE i32 sk_both(const i16 * o, const i16 * x, i16 * w, int e,
                          int n) {
#if OM_SSE2
  __m128i s = _mm_set1_epi16((short) e), one = _mm_set1_epi16(1);
  __m128i r = _mm_setzero_si128();
  int i;
  for (i = 0; i < n; i += 8) {
    __m128i t = _mm_loadu_si128((const __m128i *) (const void *) (o + i));
    t = _mm_mulhi_epi16(_mm_add_epi16(t, t), s);
    t = _mm_srai_epi16(_mm_add_epi16(t, one), 1);
    t = _mm_adds_epi16(t, _mm_loadu_si128((const __m128i *) (const void *)
                                          (w + i)));
    _mm_storeu_si128((__m128i *) (void *) (w + i), t);
    r = _mm_add_epi32(r, _mm_madd_epi16(t,
          _mm_loadu_si128((const __m128i *) (const void *) (x + i))));
  }
  r = _mm_add_epi32(r, _mm_srli_si128(r, 8));
  r = _mm_add_epi32(r, _mm_srli_si128(r, 4));
  return (i32) _mm_cvtsi128_si32(r);
#else
  sk_train(o, w, e, n);
  return sk_dot(x, w, n);
#endif
}

static INLINE u32 sk_pow(int x) {
  int a = MIN(ABS(x), SK_NMAX);
  return (u32) (a * a) >> 4;
}

short * om_sk_open(int ch, int lag, int type) {
  sk->ch = ch & 1;  sk->type = type & (SK_NTYPE - 1);
  sk->lag = lag ? CLAMP(lag, SK_LAGMIN, SK_HIST - SK_LAGW) : 0;
  sk->done = 0;  sk->pend = -1;
  return sk->x[sk->ch] + SK_HIST;
}

static void sk_sync(int at) {
  i16 * x = sk->x[sk->ch] + SK_HIST;
  u32 * e = sk->e[sk->ch] + SK_HIST;
  int i;
  for (i = sk->done; i < at; i++) e[i + 1] = e[i] + sk_pow(x[i]);
  sk->done = at;
}

static INLINE i32 sk_gain(int k) {
  const u32 * e = sk->e[sk->ch] + SK_HIST + sk->pend;
  const sk_flt * f = sk->f + k;
  i32 d = sk->x[sk->ch][SK_HIST + sk->pend] - (sk->pr[k] >> SK_WQ);
  d = CLAMP(d, -SK_ERR, SK_ERR);
  d *= (i32) (f->gain / (e[0] - e[-f->n] + SK_NREG));
  return CLAMP(d, -32767, 32767);
}

static INLINE i32 sk_pred(int k, int at) {
  const i16 * x = sk->x[sk->ch] + SK_HIST, * o = x + sk->pend;
  const sk_flt * f = sk->f + k;
  i16 * c = sk->c[sk->ch][k];
  int lag = f->lag ? sk->lag + SK_LAGW / 2 : 0, wide = f->lag && sk->lag;
  i32 z, g;
  x += at;
  if (sk->pend < 0) {
    z = sk_dot(x - f->n, c, f->n);
    if (wide) z += sk_dot(x - lag, c + SK_HIST, SK_LAGW);
  } else {
    g = sk_gain(k);
    z = sk_both(o - f->n, x - f->n, c, g, f->n);
    if (wide) z += sk_both(o - lag, x - lag, c + SK_HIST, g, SK_LAGW);
  }
  return z;
}

void om_sk_close(int n) {
  i16 * x = sk->x[sk->ch];
  u32 * e = sk->e[sk->ch];
  int k, lag = sk->lag + SK_LAGW / 2;
  sk_sync(n);
  if (sk->pend >= 0)
    Fk(sk->nf,
      const sk_flt * f = sk->f + k;
      const i16 * o = x + SK_HIST + sk->pend;
      i16 * c = sk->c[sk->ch][k];
      i32 g = sk_gain(k);
      sk_train(o - f->n, c, g, f->n);
      if (f->lag && sk->lag) sk_train(o - lag, c + SK_HIST, g, SK_LAGW));
  memmove(x, x + n, SK_HIST * sizeof *x);
  memmove(e, e + n, (SK_HIST + 1) * sizeof *e);
}

int om_sign(int at, int sum, int hist, int mag, int bit) {
  int j = MIN(sum & 31, SK_NSUM - 1), n = 2, i, flip = hist & 1, m;
  int near = MIN(mag, 4), nf = sk->nf;
  u32 * s0 = &sk->s0[sk->type][j], * s3 = &sk->s3[sk->type][j][hist], p1;
  i32 * w = sk->w[sk->type], st[2 + 2 * SK_NF], err;
  int64_t dot = 0;
  sk_sync(at);
  st[0] = sk_str(*s0);
  st[1] = (sk_str(*s3) - st[0]) * (int) MIN(*s3 & SK_CMAX, SK_CONF) / SK_CONF;
  Fi(nf,
    i32 z = sk_pred(i, at);
    sk->pr[i] = z;
    z >>= SK_WQ + SK_XQ - 8;
    z = CLAMP(z, -512, 512);
    if (flip) z = -z;
    st[n++] = z * near;  st[n++] = z);
  Fi(n, dot += (int64_t) w[i] * st[i]);
  m = (int) (dot >> 16);
  p1 = cm_squash16[CLAMP(m, -2047, 2047) + 2048];
  PROF(prof_osite = OREC_S_SILK_SIGN);
  bit = sk_code(p1, bit);
  PROF(prof_osite = -1);
  err = (bit ? 65535 : 0) - (i32) p1;
  Fi(n,
    i32 v = w[i] + (i32) (((int64_t) st[i] * err + (1 << (SK_WLR - 1)))
                          >> SK_WLR);
    w[i] = CLAMP(v, -SK_WMAX, SK_WMAX));
  *s0 = sk_upd(*s0, bit, sk->rt0, SK_LIM0);
  *s3 = sk_upd(*s3, bit, sk->rt3, SK_LIM3);
  sk->pend = at;
  return bit;
}

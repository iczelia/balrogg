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
#define SK_POOL  1024
#define SK_KEYS  256
#define SK_SITES 32
#define SK_NWS   16
#define SK_PAD   48
#define SK_LIMC  250
#define SK_NC    8
#define SK_NCONF 3
#define SK_WS    13
#define SK_NUQ   4
#define SK_MAXV  64
#define SK_ONE   8192
#define SK_CSH   3
#define SK_USH   2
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
typedef struct { short kid[2], st, d, p, cut; } sk_node;

typedef struct {
  sk_node nd[SK_POOL];
  const unsigned char * key[SK_KEYS];
  short top[SK_KEYS], avg[SK_KEYS], num[SK_KEYS];
  i16 str[4096], rtc[SK_LIMC + 1], w[SK_SITES][SK_NWS][2 * SK_NC];
  i16 u[SK_POOL][2 * SK_NC];
  u32 idle[SK_PAD];
  int used, keys, bits;
  u32 tab[1];
} sk_sid;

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
  sk_sid * sd;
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
static const struct { const sk_flt * f;  int n, bits; } SK_SET[] = {
  { SK_F0, 1, 0 }, { SK_F1, 1, 0 }, { SK_F2, 2, 20 }, { SK_F3, 4, 20 },
  { SK_F3, 4, 18 }
};

typedef struct { sk_st sk;  int sk_lev, sk_due; } ost_140;
enum { OSTO_140 = OST_NEXT(OSTO_85, ost_85) };
#define sk (&OS_(ost_140, OSTO_140)->sk)
#define sk_lev (OS_(ost_140, OSTO_140)->sk_lev)
#define sk_due (OS_(ost_140, OSTO_140)->sk_due)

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

static void sk_free(void) { xfree(sk->sd);  sk->sd = NULL; }

static void sk_start(int bits) {
  sk_sid * z = xcalloc(1, sizeof *z + (((sz) 1 << bits) + SK_PAD) * sizeof(u32));
  int i;
  z->bits = bits;
  Fi(SK_LIMC + 1, z->rtc[i] = (i16) MIN(131072 / (2 * i + 3), 32767));
  Fi(4096, z->str[i] = cm_str16[16 * i + 8]);
  sk->sd = z;
}

static void sk_init(void) {
  static const unsigned char * const T[SK_NT] = {
    silk_shell_code_table0, silk_shell_code_table1, silk_shell_code_table2,
    silk_shell_code_table3
  };
  int i, j, k;
  sk_free();
  memset(sk, 0, sizeof *sk);
  cm_prepare();
  if (SK_SET[sk_lev].bits) sk_start(SK_SET[sk_lev].bits);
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
  sk_lev = c->silk ? c->silk : c->acm ? 4 : c->lev >= 7;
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
  sk_st * z = sk;
  int id = z->root[t][p], ch = orec_sfr >> 1 & 1, h = MIN(z->was[ch], SK_NHST - 1);
  PROF(prof_osite = OREC_S_SILK_SHELL);
  do {
    u32 * c = &z->shp[id][h];
    int bit = sk_code(*c >> 16, v > z->cut[id]);
    *c = sk_upd(*c, bit, z->rt0, SK_LIM0);
    id = z->kid[id][bit];
  } while (id >= 0);
  PROF(prof_osite = -1);
  z->was[ch] = (u8) (-1 - id);
  return -1 - id;
}

static int sk_grow(sk_sid * z, const int * f, int lo, int hi, int dev) {
  int id, i, s = lo, best = 1 << 30, tot = 0, acc = 0, a = 0, ma = 0, mb = 0;
  sk_node * n;
  if (lo == hi) return -1 - lo;
  id = z->used++;
  FATAL_UNLESS(id < SK_POOL, "opus: too many SILK tables");
  for (i = lo; i <= hi; i++) tot += f[i];
  for (i = lo; i < hi; i++) {
    acc += f[i];
    if (ABS(2 * acc - tot) < best) {
      best = ABS(2 * acc - tot);  s = i;  a = acc;
    }
  }
  for (i = lo; i <= hi; i++)
    if (i <= s) ma += i * f[i]; else mb += i * f[i];
  n = z->nd + id;
  i = (int) (((u32) (tot - a) << 16) / (u32) tot);
  n->cut = (short) s;  n->p = (short) (CLAMP(i, 64, 65472) >> 1);
  n->st = cm_str16[2 * n->p];
  i = (int) ((int64_t) (mb * 256 / (tot - a) - ma * 256 / a) * 4096 / dev);
  n->d = (short) MIN(i, 32767);
  i = sk_grow(z, f, lo, s, dev);  n->kid[0] = (short) i;
  i = sk_grow(z, f, s + 1, hi, dev);  n->kid[1] = (short) i;
  return id;
}

static int sk_table(sk_sid * z, const unsigned char * t) {
  u32 h = (u32) ((u32) (uintptr_t) t * 0x9E3779B1U) >> 24;
  while (z->key[h] && z->key[h] != t) h = (h + 1) & (SK_KEYS - 1);
  if (!z->key[h]) {
    int f[SK_MAXV], n = 0, mean = 0, i;
    i32 var = 0;
    do {
      FATAL_UNLESS(n < SK_MAXV, "opus: invalid SILK table");
      f[n] = 8 * ((n ? t[n - 1] : 256) - t[n]);
      f[n] = MAX(f[n], 2);
      mean += n * f[n];
    } while (t[n++]);
    mean = mean / 8;
    Fi(n, var += (i * 256 - mean) * (i * 256 - mean) / 256 * f[i] / 2048);
    for (i = 4; i * i < var && i < 4096; i++);
    z->key[h] = t;  z->avg[h] = (short) mean;
    z->num[h] = (short) ++z->keys;
    FATAL_UNLESS(z->keys < SK_KEYS, "opus: too many SILK tables");
    i = sk_grow(z, f, 0, n - 1, i);  z->top[h] = (short) i;
  }
  return (int) h;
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
  sk_st * z = sk;
  i16 * x = z->x[z->ch] + SK_HIST;
  u32 * e = z->e[z->ch] + SK_HIST;
  int i;
  for (i = z->done; i < at; i++) e[i + 1] = e[i] + sk_pow(x[i]);
  z->done = at;
}

static INLINE i32 sk_gain(int k) {
  sk_st * z = sk;
  const u32 * e = z->e[z->ch] + SK_HIST + z->pend;
  const sk_flt * f = z->f + k;
  i32 d = z->x[z->ch][SK_HIST + z->pend] - (z->pr[k] >> SK_WQ);
  d = CLAMP(d, -SK_ERR, SK_ERR);
  d *= (i32) (f->gain / (e[0] - e[-f->n] + SK_NREG));
  return CLAMP(d, -32767, 32767);
}

static INLINE i32 sk_pred(int k, int at) {
  sk_st * q = sk;
  const i16 * x = q->x[q->ch] + SK_HIST, * o = x + q->pend;
  const sk_flt * f = q->f + k;
  i16 * c = q->c[q->ch][k];
  int lag = f->lag ? q->lag + SK_LAGW / 2 : 0, wide = f->lag && q->lag;
  i32 z, g;
  x += at;
  if (q->pend < 0) {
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
  sk_st * q = sk;
  int j = MIN(sum & 31, SK_NSUM - 1), n = 2, i, flip = hist & 1, m;
  int near = MIN(mag, 4), nf = q->nf;
  u32 * s0 = &q->s0[q->type][j], * s3 = &q->s3[q->type][j][hist], p1;
  i32 * w = q->w[q->type], st[2 + 2 * SK_NF], err;
  int64_t dot = 0;
  sk_sync(at);
  st[0] = sk_str(*s0);
  st[1] = (sk_str(*s3) - st[0]) * (int) MIN(*s3 & SK_CMAX, SK_CONF) / SK_CONF;
  Fi(nf,
    i32 z = sk_pred(i, at);
    q->pr[i] = z;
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
  *s0 = sk_upd(*s0, bit, q->rt0, SK_LIM0);
  *s3 = sk_upd(*s3, bit, q->rt3, SK_LIM3);
  q->pend = at;
  return bit;
}

static INLINE int sk_miss(int bit, int st, int sh) {
  return ((bit ? 65535 : 0) - (i32) cm_squash16[st + 2048]) >> sh;
}

static INLINE void sk_seed(i16 * w, int nc) {
  int i;
  if (w[SK_NC]) return;
  w[SK_NC] = SK_ONE;
  Fi(nc, w[i] = (i16) (SK_ONE / nc));
}

typedef struct {
  u32 * c[SK_NC];
  i16 * w, * u;
  i16 nu[SK_NC], on[SK_NC];
} sk_ln;

#if OM_SSE2
#define SK_LD(p) _mm_loadu_si128((const __m128i *) (const void *) (p))
#define SK_SV(p, v) _mm_storeu_si128((__m128i *) (void *) (p), v)
#define SK_G4(c, o) \
  _mm_set_epi32((int) (c)[3][o], (int) (c)[2][o], (int) (c)[1][o], \
                (int) (c)[0][o])
#define SK_P4(c, o, v) do { \
  __m128i v_ = (v); \
  (c)[0][o] = (u32) _mm_cvtsi128_si32(v_); \
  (c)[1][o] = (u32) _mm_cvtsi128_si32(_mm_srli_si128(v_, 4)); \
  (c)[2][o] = (u32) _mm_cvtsi128_si32(_mm_srli_si128(v_, 8)); \
  (c)[3][o] = (u32) _mm_cvtsi128_si32(_mm_srli_si128(v_, 12)); \
} while (0)
#define SK_L4(t, v, a, sh) \
  _mm_unpacklo_epi32( \
    _mm_insert_epi16(_mm_cvtsi32_si128((u16) (t)[_mm_extract_epi16(v, a) \
      >> (sh)]), (t)[_mm_extract_epi16(v, (a) + 1) >> (sh)], 1), \
    _mm_insert_epi16(_mm_cvtsi32_si128((u16) (t)[_mm_extract_epi16(v, \
      (a) + 2) >> (sh)]), (t)[_mm_extract_epi16(v, (a) + 3) >> (sh)], 1))
#define SK_L8(t, v, sh) \
  _mm_unpacklo_epi64(SK_L4(t, v, 0, sh), SK_L4(t, v, 4, sh))

static INLINE __m128i sk_step(__m128i x, __m128i w, __m128i e) {
  x = _mm_mulhi_epi16(_mm_add_epi16(x, x), e);
  x = _mm_srai_epi16(_mm_add_epi16(x, _mm_set1_epi16(1)), 1);
  return _mm_adds_epi16(x, w);
}

static INLINE int sk_node_code(const sk_sid * z, const sk_ln * l,
                               const sk_node * n, int off, int v) {
  __m128i a = SK_G4(l->c, off), b = SK_G4(l->c + 4, off), x, y, k, f, p, e, s;
  __m128i wa = SK_LD(l->w), wb = SK_LD(l->w + SK_NC);
  __m128i ua = SK_LD(l->u), ub = SK_LD(l->u + SK_NC);
  int m, n1, n2, bit;
  p = _mm_packs_epi32(_mm_srai_epi32(_mm_slli_epi32(a, 16), 16),
                      _mm_srai_epi32(_mm_slli_epi32(b, 16), 16));
  k = _mm_packs_epi32(_mm_srli_epi32(a, 16), _mm_srli_epi32(b, 16));
  f = _mm_cmpeq_epi16(k, _mm_setzero_si128());
  p = _mm_or_si128(_mm_andnot_si128(f, p),
                   _mm_and_si128(f, _mm_set1_epi16(n->p)));
  x = _mm_sub_epi16(SK_L8(z->str, p, 3), _mm_set1_epi16(n->st));
  x = _mm_mullo_epi16(x, _mm_min_epi16(k, _mm_set1_epi16(SK_NCONF)));
  x = _mm_mulhi_epi16(x, _mm_set1_epi16(65536 / SK_NCONF));
  x = _mm_and_si128(x, SK_LD(l->on));
  y = _mm_mulhi_epi16(SK_LD(l->nu), _mm_set1_epi16(n->d));
  y = _mm_min_epi16(_mm_max_epi16(y, _mm_set1_epi16(-2047)),
                    _mm_set1_epi16(2047));
  y = _mm_insert_epi16(y, n->st, 0);
  s = _mm_add_epi32(_mm_madd_epi16(x, wa), _mm_madd_epi16(y, wb));
  s = _mm_add_epi32(s, _mm_srli_si128(s, 8));
  s = _mm_add_epi32(s, _mm_srli_si128(s, 4));
  m = _mm_cvtsi128_si32(s) >> SK_WS;  n1 = CLAMP(m, -2047, 2047);
  s = _mm_add_epi32(_mm_madd_epi16(x, ua), _mm_madd_epi16(y, ub));
  s = _mm_add_epi32(s, _mm_srli_si128(s, 8));
  s = _mm_add_epi32(s, _mm_srli_si128(s, 4));
  m = _mm_cvtsi128_si32(s) >> SK_WS;  n2 = CLAMP(m, -2047, 2047);
  bit = sk_code(cm_squash16[((n1 + n2) >> 1) + 2048], v > n->cut);
  e = _mm_set1_epi16((short) sk_miss(bit, n1, SK_CSH));
  SK_SV(l->w, sk_step(x, wa, e));
  SK_SV(l->w + SK_NC, sk_step(y, wb, e));
  e = _mm_set1_epi16((short) sk_miss(bit, n2, SK_USH));
  SK_SV(l->u, sk_step(x, ua, e));
  SK_SV(l->u + SK_NC, sk_step(y, ub, e));
  x = _mm_sub_epi16(_mm_set1_epi16(bit ? 32767 : 0), p);
  p = _mm_add_epi16(p, _mm_mulhi_epi16(x, SK_L8(z->rtc, k, 0)));
  k = _mm_min_epi16(_mm_add_epi16(k, _mm_set1_epi16(1)),
                    _mm_set1_epi16(SK_LIMC));
  SK_P4(l->c, off, _mm_unpacklo_epi16(p, k));
  SK_P4(l->c + 4, off, _mm_unpackhi_epi16(p, k));
  return bit;
}
#else
static INLINE int sk_node_code(const sk_sid * z, const sk_ln * l,
                               const sk_node * n, int off, int v) {
  i16 x[2 * SK_NC];
  int p[SK_NC], k[SK_NC], i, a, b, bit;
  Fi(SK_NC,
    u32 s = l->c[i][off];
    i32 y;
    k[i] = (int) (s >> 16);
    p[i] = k[i] ? (int) (s & 0xFFFF) : n->p;
    y = (z->str[p[i] >> 3] - n->st) * MIN(k[i], SK_NCONF);
    x[i] = (i16) ((y * (65536 / SK_NCONF) >> 16) & l->on[i]);
    y = l->nu[i] * n->d >> 16;
    x[SK_NC + i] = (i16) CLAMP(y, -2047, 2047));
  x[SK_NC] = n->st;
  a = sk_dot(x, l->w, 2 * SK_NC) >> SK_WS;
  b = sk_dot(x, l->u, 2 * SK_NC) >> SK_WS;
  a = CLAMP(a, -2047, 2047);  b = CLAMP(b, -2047, 2047);
  bit = sk_code(cm_squash16[((a + b) >> 1) + 2048], v > n->cut);
  sk_train(x, l->w, sk_miss(bit, a, SK_CSH), 2 * SK_NC);
  sk_train(x, l->u, sk_miss(bit, b, SK_USH), 2 * SK_NC);
  Fi(SK_NC,
    int q = p[i] + (((bit ? 32767 : 0) - p[i]) * z->rtc[k[i]] >> 16);
    l->c[i][off] = (u32) q | (u32) MIN(k[i] + 1, SK_LIMC) << 16);
  return bit;
}
#endif

int om_sk_on(void) { return sk->sd != NULL; }

static void sk_arm(void) { sk_due = 1; }

void om_sk_wake(void) {
  if (!sk_due) return;
  sk_due = 0;  sk_init();
}

int om_sk(const unsigned char * icdf, int site, int ws, const opus_int32 * cx,
          int nc, const opus_int32 * nu, int nn, int v) {
  sk_sid * z = sk->sd;
  int t = sk_table(z, icdf), top = z->top[t], id = top, i;
  u32 salt = (u32) (z->num[t] * 32 + site) * 0x9E3779B1U;
  sk_ln l;
  PROF(prof_osite = site);
  memset(l.nu, 0, sizeof l.nu);
  l.w = z->w[site][ws];
  sk_seed(l.w, nc);
  Fi(nc,
    u32 h = (u32) cx[i] * 0x2545F491U + salt + (u32) i;
    h = (h ^ h >> 15) * 0xC2B2AE35U;
    l.on[i] = -1;
    l.c[i] = z->tab + (h >> (32 - z->bits)));
  for (; i < SK_NC; i++) { l.on[i] = 0;  l.c[i] = z->idle; }
  Fi(nn,
    i32 x = nu[i];
    if (!i && site == OREC_S_SILK_NLSF_RES) x = x > 0xFFFF ? 0 : x - z->avg[t];
    l.nu[1 + i] = (i16) (SK_NUQ * CLAMP(x, -2047, 2047)));
  while (id >= 0) {
    const sk_node * n = z->nd + id;
    l.u = z->u[id];
    sk_seed(l.u, nc);
    id = n->kid[sk_node_code(z, &l, n, id - top, v)];
  }
  PROF(prof_osite = -1);
  return -1 - id;
}

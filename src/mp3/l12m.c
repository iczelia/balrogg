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

#include "mp3/l12m.h"
#include "coder/cm.h"
#include "sys/cpu.h"

#if defined(HAVE_AVX2) && defined(__AVX2__)
#include <immintrin.h>
#define LM_AVX2 1
#else
#define LM_AVX2 0
#endif
#if defined(HAVE_SSE2) && defined(__SSE2__)
#include <emmintrin.h>
#define LM_SSE2 1
#else
#define LM_SSE2 0
#endif

#if defined(BLR_CM_AVX2)
#define LM_FRAME l12_mdl_frame_avx2
#else
#define LM_FRAME frame_base
#endif

typedef int64_t i64;

#define NCH     2
#define NSB     L12_NSB
#define FP      28
#define PSH     6
#define HN      64
#define NOW     (L12_NS - 1)
#define MAXN    32
#define MAXX    12
#define SFX     10
#define SFMID   31
#define SFONE   4096
#define MAXD    (MAXN + MAXX)
#define MAXP    3
#define NIN     8
#define ST_LIM  2047
#define ST_ONE  256
#define NODES   16
#define NSIG    384
#define SIG_MIN 26
#define UNARY   12
#define WONE    (1 << 29)
#define LIM_FAST 60
#define LIM_SLOW 250
#define NRATE   256
#define VOL1    355
#define VOLMAX  1420
#define EPR     4

typedef struct { u16 p, n; } ctr;
typedef struct { i32 w[NIN]; } wset;

typedef struct { u8 n, x, fs, k; } pcfg;
typedef struct {
  u8 np;
  pcfg p[MAXP];
} mcfg;

typedef struct {
  int n, x, fs, k, cnt, rp;
  i64 r[MAXN + 1], rh[MAXN][MAXN + 1];
  i64 c[MAXN + 1], cp[MAXN + 1], g[MAXX][MAXX], bx[MAXX], bp;
  i32 w[MAXD];
  i32 e[3];
} pred;

typedef struct {
  pred p[MAXP];
  int gap;
  i32 a[2];
  i32 x[HN + L12_NS];
} band;

typedef struct {
  pred p;
  i32 mean, am;
  u8 v[4];
} sfband;

#define NEARS 11
#define NSET1 (NODES * NXO)
#define NSET2 (NODES * L12_NQ * 8)
#define NXO   40
#define NSIDE 6
#define SIDE_BITS 14
#define BYTE_BITS 16
#define NBYTECX 5

struct l12_mdl {
  mcfg c;
  int avx2;
  rc_enc * e;
  rc_dec * d;
  int lr, seen;
  band b[NCH][NSB];
  wset w1[NSET1], w2[NSET2];
  ctr cx[NODES * NXO * L12_NQ * 8];
  int vol[L12_NS];
  ctr low[8][4][4];
  sfband sb[NCH][NSB];
  pred sp[NCH];
  ctr sc[3][NODES * NEARS * NEARS * 2];
  wset sw1[NODES * 12], sw2[NODES * NCH * NSB];
  ctr odd, oddbits[1 << 9];
  u8 al[NCH][NSB], si[NCH][NSB];
  ctr side[NSIDE + 1][1 << SIDE_BITS];
  wset ws[3 * 64];
  ctr slot[L12_NSLOT][2 << 5];
  u32 hdr;
  int padlo, padhi, padrem, padrate;
  ctr hd[32][2][2], hsame, pad[4];
  ctr by[NBYTECX][1 << BYTE_BITS];
  wset wb[2][256], wt[256];
  u32 hist;
  u8 tail[L12_MAXFRAME + 8];
  ctr tz[2];
  int tz0;
};

typedef struct {
  i16 str[4096], sp[4096], spinv[4096];
  u16 rate[NRATE];
  i32 isig[NSIG];
  i64 step[L12_NQ][3], istep[L12_NQ][3];
} l12_tabs;

extern l12_tabs l12_tab;
int l12_mdl_frame_avx2(l12_mdl * m, l12_frame * f);

#define STR   l12_tab.str
#define SP    l12_tab.sp
#define SPINV l12_tab.spinv
#define RATE  l12_tab.rate
#define ISIG  l12_tab.isig
#define STEP  l12_tab.step
#define ISTEP l12_tab.istep

static INLINE int sigidx(u32 s) {
  int b;
  if (s < SIG_MIN) s = SIG_MIN;
  b = (int) blr_ilog(s) - 1;
  b = b * 16 + (int) ((s << 4 >> b) & 15);
  return MIN(b, NSIG - 1);
}

#if !defined(BLR_CM_AVX2)
static const mcfg CFGS[] = {
  { 1, { { 8, 1, 6, 32 } } },
  { 1, { { 8, 1, 6, 16 } } },
  { 2, { { 8, 1, 5, 16 }, { 16, 3, 8, 32 } } },
  { 2, { { 8, 1, 5, 8 }, { 24, 3, 8, 32 } } },
  { 2, { { 8, 1, 5, 8 }, { 32, 3, 8, 32 } } },
  { 3, { { 2, 1, 4, 8 }, { 8, 1, 5, 8 }, { 32, 3, 8, 32 } } }
};

int l12_cfg_known(int cfg) { return cfg >= 0 && cfg < (int) ARRAY_LEN(CFGS); }

l12_tabs l12_tab;

void l12_tables_init(void) {
  static const u32 CB[3] = { 2147483648u, 1704458901u, 1352829926u };
  static const u32 CBI[3] = { 1073741824u, 1352829926u, 1704458901u };
  int i, j;
  i64 s = 0;
  cm_prepare();
  Fi(4096, STR[i] = (i16) CLAMP(cm_str16[i * 16 + 8], -ST_LIM, ST_LIM));
  Fi(4096, SP[i] = (i16) ((s + 32768) >> 16);  s += cm_squash16[i]);
  for (i = 0, j = 0; i < 4096; i++) {
    while (j < 4095 && SP[j] < i) j++;
    SPINV[i] = (i16) (i < 2048 ? j - 2048 : i);
  }
  Fi(NRATE, RATE[i] = (u16) (65536 / (2 * i + 3)));
  Fi(NSIG,
    i64 v = i >= 16 ? ((i64) (16 + (i & 15)) << (i >> 4)) * 8 + ((i64) 4 << (i >> 4)) : 128;
    ISIG[i] = (i32) MIN(((i64) 1 << 24) * 128 * 100 / (72 * v), INT32_MAX));
  Fi(L12_NQ, Fj(3,
    STEP[i][j] = ((i64) CB[j] << 26) / l12_qlev[i];
    ISTEP[i][j] = ((i64) CBI[j] * l12_qlev[i] + (1 << 15)) >> 16));
}
#endif

static INLINE i32 dequant(int q, int c, int sf) {
  return (i32) ((q * STEP[c][sf % 3]) >> (55 - FP + sf / 3));
}

static INLINE void ctr_up(ctr * c, int bit, int lim) {
  i32 t = bit ? 65535 : 0;
  c->p = (u16) (c->p + ((t - c->p) * (i32) RATE[c->n] >> 15));
  c->n = (u16) (c->n + (c->n < lim));
}

static INLINE int code_p(l12_mdl * m, u32 p1, int bit) {
  u32 p0 = 65536 - p1;
  if (m->d) return rc_dec_bit_raw(m->d, p0);
  rc_enc_bit_raw(m->e, p0, bit);
  return bit;
}

static INLINE int code_ctr(l12_mdl * m, ctr * c, int bit, int lim) {
  bit = code_p(m, CLAMP(c->p, 32, 65504), bit);
  ctr_up(c, bit, lim);
  return bit;
}

#if LM_SSE2
static INLINE __m128i load8(const i16 * v) {
  return _mm_set_epi16(v[7], v[6], v[5], v[4], v[3], v[2], v[1], v[0]);
}
#endif

static INLINE i32 dot(const wset * w, const i16 * in) {
#if LM_SSE2
  __m128i a = _mm_srai_epi32(_mm_loadu_si128((const void *) w->w), 16);
  __m128i b = _mm_srai_epi32(_mm_loadu_si128((const void *) (w->w + 4)), 16);
  __m128i s = _mm_madd_epi16(_mm_packs_epi32(a, b), load8(in));
  s = _mm_add_epi32(s, _mm_shuffle_epi32(s, 0x4E));
  s = _mm_add_epi32(s, _mm_shuffle_epi32(s, 0xB1));
  return _mm_cvtsi128_si32(s) >> 13;
#else
  i32 s = 0;
  int i;
  Fi(NIN, s += (w->w[i] >> 16) * in[i]);
  return s >> 13;
#endif
}

#define WLIM ((1 << 30) - 1)

static INLINE i32 wup(i32 w, i32 t) { return CLAMP(w + t, -WLIM, WLIM); }

#if LM_SSE2
static INLINE __m128i wup4(__m128i w, __m128i t) {
  __m128i s = _mm_add_epi32(w, t), l = _mm_set1_epi32(WLIM);
#if LM_AVX2
  return _mm_max_epi32(_mm_min_epi32(s, l), _mm_set1_epi32(-WLIM));
#else
  __m128i o = _mm_cmpgt_epi32(s, l);
  s = _mm_or_si128(_mm_and_si128(o, l), _mm_andnot_si128(o, s));
  l = _mm_set1_epi32(-WLIM);
  o = _mm_cmpgt_epi32(l, s);
  return _mm_or_si128(_mm_and_si128(o, l), _mm_andnot_si128(o, s));
#endif
}
#endif

#if LM_AVX2
static INLINE __m256i wup8(__m256i w, __m256i t) {
  __m256i s = _mm256_min_epi32(_mm256_add_epi32(w, t), _mm256_set1_epi32(WLIM));
  return _mm256_max_epi32(s, _mm256_set1_epi32(-WLIM));
}
#endif

static INLINE void train(wset * w, const i16 * in, int e) {
#if LM_SSE2
  __m128i x = load8(in), k = _mm_set1_epi16((i16) e);
  __m128i lo = _mm_mullo_epi16(x, k), hi = _mm_mulhi_epi16(x, k);
  _mm_storeu_si128((void *) w->w, wup4(_mm_loadu_si128((const void *) w->w),
                                       _mm_unpacklo_epi16(lo, hi)));
  _mm_storeu_si128((void *) (w->w + 4),
                   wup4(_mm_loadu_si128((const void *) (w->w + 4)),
                        _mm_unpackhi_epi16(lo, hi)));
#else
  int i;
  Fi(NIN, w->w[i] = wup(w->w[i], in[i] * e));
#endif
}

static INLINE int squash(int d) { return cm_squash16[CLAMP(d, -ST_LIM, ST_LIM) + 2048]; }

static INLINE int err_of(const l12_mdl * m, int bit, int p) {
  int e = (int) (((i64) ((bit << 16) - p) * m->lr) >> 10);
  return CLAMP(e, -32767, 32767);
}

static INLINE int mix2(l12_mdl * m, const i16 * in, wset * a, wset * b, int bit) {
  int da = dot(a, in), db = dot(b, in);
  bit = code_p(m, (u32) squash((da + db) >> 1), bit);
  train(a, in, err_of(m, bit, squash(da)));
  train(b, in, err_of(m, bit, squash(db)));
  return bit;
}

static INLINE int mixs(l12_mdl * m, const i16 * in, wset * a, wset * b, int bit) {
  int p, e;
#if LM_AVX2
  __m256i wa = _mm256_loadu_si256((const void *) a->w);
  __m256i wb = _mm256_loadu_si256((const void *) b->w), t;
  __m256i x = _mm256_cvtepu16_epi32(load8(in));
  __m128i k;
  t = _mm256_madd_epi16(_mm256_srai_epi32(_mm256_add_epi32(wa, wb), 16), x);
  k = _mm_add_epi32(_mm256_castsi256_si128(t), _mm256_extracti128_si256(t, 1));
  k = _mm_add_epi32(k, _mm_shuffle_epi32(k, 0x4E));
  k = _mm_add_epi32(k, _mm_shuffle_epi32(k, 0xB1));
  p = squash(_mm_cvtsi128_si32(k) >> 13);
  bit = code_p(m, (u32) p, bit);
  e = err_of(m, bit, p);
  t = _mm256_madd_epi16(x, _mm256_set1_epi32(e & 0xFFFF));
  _mm256_storeu_si256((void *) a->w, wup8(wa, t));
  _mm256_storeu_si256((void *) b->w, wup8(wb, t));
#elif LM_SSE2
  __m128i a0 = _mm_loadu_si128((const void *) a->w), b0 = _mm_loadu_si128((const void *) b->w);
  __m128i a1 = _mm_loadu_si128((const void *) (a->w + 4));
  __m128i b1 = _mm_loadu_si128((const void *) (b->w + 4));
  __m128i x = load8(in), k, lo, hi;
  k = _mm_packs_epi32(_mm_srai_epi32(_mm_add_epi32(a0, b0), 16),
                      _mm_srai_epi32(_mm_add_epi32(a1, b1), 16));
  k = _mm_madd_epi16(k, x);
  k = _mm_add_epi32(k, _mm_shuffle_epi32(k, 0x4E));
  k = _mm_add_epi32(k, _mm_shuffle_epi32(k, 0xB1));
  p = squash(_mm_cvtsi128_si32(k) >> 13);
  bit = code_p(m, (u32) p, bit);
  e = err_of(m, bit, p);
  k = _mm_set1_epi16((i16) e);
  lo = _mm_mullo_epi16(x, k);  hi = _mm_mulhi_epi16(x, k);
  k = _mm_unpacklo_epi16(lo, hi);  hi = _mm_unpackhi_epi16(lo, hi);
  _mm_storeu_si128((void *) a->w, wup4(a0, k));
  _mm_storeu_si128((void *) b->w, wup4(b0, k));
  _mm_storeu_si128((void *) (a->w + 4), wup4(a1, hi));
  _mm_storeu_si128((void *) (b->w + 4), wup4(b1, hi));
#else
  i32 d = 0;
  int i;
  Fi(NIN, d += ((a->w[i] + b->w[i]) >> 16) * in[i]);
  p = squash(d >> 13);
  bit = code_p(m, (u32) p, bit);
  e = err_of(m, bit, p);
  train(a, in, e);  train(b, in, e);
#endif
  return bit;
}

static INLINE int mix1(l12_mdl * m, const i16 * in, wset * a, int bit) {
  int p = squash(dot(a, in));
  bit = code_p(m, (u32) p, bit);
  train(a, in, err_of(m, bit, p));
  return bit;
}

static INLINE i16 stc(const ctr * c) { return STR[c->p >> 4]; }

#define LQ   20
#define LMAX ((i64) 1 << 26)
#define IQ   50
#define WQ   16
#define WMAX ((i64) 1 << 24)
#define I31  ((i64) INT32_MAX)
#define RIDGE 4096

static INLINE i64 dot32(const i32 * a, const i32 * b, int n) {
  i64 s = 0;
  int i = 0;
#if LM_AVX2
  __m256i t = _mm256_setzero_si256();
  __m128i h;
  for (; i + 8 <= n; i += 8) {
    __m256i x = _mm256_loadu_si256((const void *) (a + i));
    __m256i y = _mm256_loadu_si256((const void *) (b + i));
    t = _mm256_add_epi64(t, _mm256_mul_epi32(x, y));
    t = _mm256_add_epi64(t, _mm256_mul_epi32(_mm256_srli_epi64(x, 32),
                                             _mm256_srli_epi64(y, 32)));
  }
  h = _mm_add_epi64(_mm256_castsi256_si128(t), _mm256_extracti128_si256(t, 1));
  h = _mm_add_epi64(h, _mm_unpackhi_epi64(h, h));
  _mm_storel_epi64((void *) &s, h);
#endif
  for (; i < n; i++) s += (i64) a[i] * b[i];
  return s;
}

static INLINE void lag_add(i64 * r, i32 v, const i32 * x, int fs, int n) {
  int i = 0;
#if LM_AVX2
  const __m256i top = _mm256_set1_epi64x(INT64_MIN), vv = _mm256_set1_epi64x(v);
  const __m256i fix = _mm256_set1_epi64x(((i64) 1 << (63 - fs)) - ((i64) 1 << (63 - PSH)));
  const __m128i cs = _mm_cvtsi32_si128(fs);
  for (; i + 4 <= n; i += 4) {
    __m256i c = _mm256_loadu_si256((const void *) (r + i));
    __m256i p = _mm256_mul_epi32(vv, _mm256_cvtepi32_epi64(
                                         _mm_loadu_si128((const void *) (x + i))));
    p = _mm256_srli_epi64(_mm256_add_epi64(p, top), PSH);
    p = _mm256_sub_epi64(p, _mm256_srl_epi64(_mm256_add_epi64(c, top), cs));
    c = _mm256_add_epi64(c, _mm256_add_epi64(p, fix));
    _mm256_storeu_si256((void *) (r + i), c);
  }
#endif
  for (; i < n; i++) r[i] += ((i64) v * x[i] >> PSH) - (r[i] >> fs);
}

static INLINE i64 dot64(const i64 * a, const i64 * b, int n) {
  i64 s = 0;
  int i;
#if LM_AVX2
  __m256i t = _mm256_setzero_si256();
  __m128i h;
  for (i = 0; i < n; i += 4)
    t = _mm256_add_epi64(t, _mm256_mul_epi32(_mm256_loadu_si256((const void *) (a + i)),
                                             _mm256_loadu_si256((const void *) (b + i))));
  h = _mm_add_epi64(_mm256_castsi256_si128(t), _mm256_extracti128_si256(t, 1));
  h = _mm_add_epi64(h, _mm_unpackhi_epi64(h, h));
  _mm_storel_epi64((void *) &s, h);
#else
  Fi(n, s += a[i] * b[i]);
#endif
  return s;
}

static INLINE void axpy64(i64 * y, const i64 * l, i32 w, int n) {
  int i;
#if LM_AVX2
  const __m256i v = _mm256_set1_epi64x(w);
  for (i = 0; i < n; i += 4) {
    __m256i t = _mm256_mul_epi32(_mm256_loadu_si256((const void *) (l + i)), v);
    _mm256_storeu_si256((void *) (y + i),
                        _mm256_add_epi64(_mm256_loadu_si256((const void *) (y + i)), t));
  }
#else
  Fi(n, y[i] += l[i] * w);
#endif
}

static INLINE i64 norm(i64 v, int s) {
  if (s > 0) v >>= s;
  else {
    v = CLAMP(v, -(I31 >> -s), I31 >> -s);
    v *= (i64) 1 << -s;
  }
  return CLAMP(v, -I31, I31);
}

static void solve(i64 (*A)[MAXD + 4], i64 * b, int n, i32 * w) {
  i64 L[MAXD + 4][MAXD + 4], id[MAXD], y[MAXD + 4], mx = 1, tr = 0, v, top;
  int i, j, s;
  Fi(n, mx = MAX(mx, A[i][i]));
  s = (int) blr_ilog64((uint64_t) mx) - 30;
  Fi(n,
    Fj(i + 1, A[i][j] = norm(A[i][j], s));
    b[i] = norm(b[i], s);
    tr += A[i][i]);
  tr = tr / n / 1000 + RIDGE;
  Fj(n,
    Fi(4, L[j][j + i] = 0);
    v = A[j][j] + tr - (dot64(A[j], L[j], j) >> LQ);
    top = MAX(v, tr);
    id[j] = ((i64) 1 << IQ) / top;
    top *= LMAX >> LQ;
    for (i = j + 1; i < n; i++) {
      v = A[i][j] - (dot64(A[i], L[j], j) >> LQ);
      v = CLAMP(v, -I31, I31);
      A[i][j] = v;
      L[i][j] = CLAMP(v, -top, top) * id[j] >> (IQ - LQ);
    });
  Fi(n,
    y[i] = y[i + 1] = y[i + 2] = y[i + 3] = 0;
    v = b[i] - (dot64(L[i], y, i) >> LQ);
    y[i] = CLAMP(v, -I31, I31));
  Fi(n, b[i] = (y[i] >> 4) * (id[i] >> 4) >> (IQ - WQ - 8);  y[i] = 0);
  y[n] = y[n + 1] = y[n + 2] = 0;
  for (i = n - 1; i >= 0; i--) {
    v = b[i] - (y[i] >> LQ);
    w[i] = (i32) CLAMP(v, -WMAX, WMAX);
    axpy64(y, L[i], w[i], i);
  }
}

static void pred_solve(pred * o, const i32 * x, i32 next) {
  i64 A[MAXD + 4][MAXD + 4], b[MAXD];
  int n = o->n, nx = o->x, i, j;
  Fi(n,
    const i64 * h = o->rh[(o->rp + n - 1 - i) % n];
    for (j = i; j < n; j++) A[j][i] = h[j - i];
    b[i] = o->r[i + 1]);
  Fj(nx,
    if (j == 0) Fi(n, A[n][i] = o->c[i]);
    if (j == 1) Fi(n, A[n + 1][i] = i ? o->cp[i - 1] : o->bp);
    if (j == 2)
      Fi(n, A[n + 2][i] = o->c[i + 1] - (o->c[i + 1] >> o->fs) +
                          ((i64) next * x[1 + i] >> PSH));
    Fi(j + 1, A[n + j][n + i] = o->g[j][i]);
    b[n + j] = o->bx[j]);
  solve(A, b, n + nx, o->w);
}

static INLINE i64 pred_run(const pred * o, const i32 * x, const i32 * g) {
  i64 p = dot32(o->w, x + 1, o->n) + dot32(o->w + o->n, g, o->x);
  p >>= WQ;
  return CLAMP(p, -((i64) 1 << (FP + 2)), (i64) 1 << (FP + 2));
}

static INLINE void feat_up(pred * o, i32 v, const i32 * g) {
  int j;
  Fj(o->x, lag_add(o->g[j], g[j], g, o->fs, j + 1));
  if (o->x) lag_add(o->bx, v, g, o->fs, o->x);
}

static INLINE void pred_up(pred * o, const i32 * x, const i32 * g) {
  int n = o->n, fs = o->fs, due = ++o->cnt >= o->k;
  if (o->x) {
    if (due && o->x > 1) {
      memcpy(o->cp, o->c, (sz) n * sizeof (i64));
      o->bp = o->bx[0];
    }
    lag_add(o->c, g[0], x + 1, fs, n + 1);
  }
  feat_up(o, x[0], g);
  memcpy(o->rh[o->rp], o->r, (sz) (n + 1) * sizeof (i64));
  if (++o->rp >= n) o->rp = 0;
  lag_add(o->r, x[0], x, fs, n + 1);
  if (due) { o->cnt = 0;  pred_solve(o, x, o->x > 2 ? g[2] : 0); }
}

typedef struct { wset * a, * b;  ctr * c[3];  int mid, z; } qset;

static INLINE int outward(l12_mdl * m, const qset * s, int nd, i16 * in, int ne, int nc,
                          int bit) {
  int j;
  Fj(nc, in[ne + j] = stc(s->c[j] + nd));
  bit = mixs(m, in, s->a + nd, s->b + nd, bit);
  Fj(nc, ctr_up(s->c[j] + nd, bit, LIM_SLOW));
  return bit;
}

static INLINE int code_q(l12_mdl * m, const qset * s, const i32 * mu, const int * sx, int ne,
                         int nc, int q) {
  i16 in[NIN] = { 0 };
  int c0 = (s->z + 128) >> 8, flip = s->z - c0 * 256 < 0, mid = s->mid;
  int sg = flip ? -1 : 1, cc = sg * c0, hi, qq = sg * q, bit, i, a, up, u, k, w, nd;
  int t[NIN], d[NIN];
  Fi(ne,
    i64 v = ((i64) (cc * 256 + 128 - sg * mu[i]) * ISIG[sx[i]]) >> 16;
    t[i] = (int) CLAMP(v, -ST_LIM, ST_LIM);
    in[i] = (i16) -t[i]);
  in[NIN - 1] = ST_ONE;
  hi = flip ? mid + 1 : mid;
  up = cc < hi && outward(m, s, 0, in, ne, nc, qq > cc);
  k = MAX((sx[0] >> 4) - 9, 0);
  if (up) {
    a = cc + 1;  nd = 1;
  } else {
    hi = flip ? mid : mid + 1;
    if (-cc >= hi) return sg * cc;
    Fi(ne,
      t[i] = -t[i];
      d[i] = MIN(ISIG[sx[i]] >> 8, 4095);
      u = SP[2048 - t[i]] - SPINV[d[i]];
      in[i] = (i16) CLAMP(u, -ST_LIM, ST_LIM));
    if (!outward(m, s, 8, in, ne, nc, qq < cc)) return sg * cc;
    Fi(ne, t[i] = MIN(t[i] + d[i], ST_LIM));
    a = 1 - cc;  nd = 9;  sg = -sg;  qq = -qq;
  }
  w = 1 << k;
  Fi(ne, d[i] = (int) MIN((i64) ISIG[sx[i]] * w >> 8, 4095));
  for (u = 0; a + w <= hi; u++) {
    Fi(ne,
      int v = SP[2048 - t[i]] - SPINV[d[i]];
      in[i] = (i16) CLAMP(v, -ST_LIM, ST_LIM));
    bit = outward(m, s, nd + MIN(u, 6), in, ne, nc, qq >= a + w);
    if (!bit) break;
    a += w;
    Fi(ne, t[i] = MIN(t[i] + d[i], ST_LIM));
    if (u >= UNARY) {
      k++;  w <<= 1;
      Fi(ne, d[i] = MIN(2 * d[i], 4095));
    }
  }
  if (k) {
    ctr * lw = m->low[MIN(k, 7)][MIN(u, 3)];
    int v = qq - a, r;
    r = code_ctr(m, lw + 1, v >> (k - 1) & 1, LIM_SLOW);
    if (k > 1) r = r * 2 + code_ctr(m, lw + 2 + r, v >> (k - 2) & 1, LIM_SLOW);
    for (i = k - 3; i >= 0; i--) r = r * 2 + code_p(m, 32768, v >> i & 1);
    a = MIN(a + r, hi);
  }
  return sg * a;
}

static INLINE int near_other(int sg, int c0, i32 o8) {
  int v = ((sg * o8 + 64) >> 7) - 2 * sg * c0;
  return 30 + CLAMP(v, -9, 9);
}

typedef struct { i64 st, is;  int down, up; } scale;

static INLINE void scale_of(scale * s, int c, int sf) {
  s->st = STEP[c][sf % 3];  s->is = ISTEP[c][sf % 3];
  s->down = 55 - FP + sf / 3;  s->up = 8 + FP - sf / 3;
}

static INLINE i32 to_step(const scale * s, i64 v) {
  return (i32) CLAMP(v * s->is >> s->up, -(1 << 24), 1 << 24);
}

static INLINE i32 avg_in(const scale * s, i32 v, i32 top) {
  return MIN(to_step(s, v), top) << EPR;
}

static INLINE i32 avg_out(const scale * s, i32 v) {
  return (i32) ((v * (s->st >> 8)) >> (s->down + EPR));
}

static int code_odd(l12_mdl * m, l12_frame * f, int ch, int sb, int c, int i) {
  i16 * q = f->q[ch][sb] + i;
  int j, k = l12_qbits[c] - 1;
  u32 n = 1;
  if (!code_ctr(m, &m->odd, f->odd[ch][sb] >> (i / 3) & 1, LIM_SLOW)) return 0;
  for (j = k; j >= 0; j--)
    n = n * 2 + (u32) code_ctr(m, m->oddbits + MIN(n, 511), q[0] >> j & 1, LIM_FAST);
  f->odd[ch][sb] |= 1u << (i / 3);
  q[0] = (i16) (n - (2u << k));
  q[1] = q[2] = 0;
  return 1;
}

static const u8 SW[2][4] = { { 60, 60, 60, 19 }, { 40, 100, 80, 6 } };

static INLINE int spread(const i32 * e, const u8 * w, int s0, int vol) {
  i64 s = ((i64) e[0] * w[0] + (i64) e[1] * w[1] + (i64) e[2] * w[2]) >> (8 + EPR);
  return sigidx((u32) ((s + s0) * (4096 + (vol - VOL1) * 4) >> 12));
}

static INLINE void band_any(l12_mdl * m, l12_frame * f, int ch, int sb, int np) {
  band * b = &m->b[ch][sb];
  int c = f->qc[ch][sb], i, j, k, t, mid = l12_qlev[c] >> 1;
  int lev8 = l12_qlev[c] * 128, grp = l12_grouped(f, c), have = ch && f->al[0][sb];
  int s0 = lev8 * SW[have][3] >> 8, s2 = (lev8 * 31 >> 8) + 18, lim = mid * 256;
  const i32 * o = m->b[0][sb].x + NOW;
  i32 top = (mid + 1) * 256;
  qset qs;
  qs.mid = mid;
  for (t = 0; t < f->ns; t += 12) {
    int sf = f->sf[ch][sb][t / 12];
    int same = have && f->qc[0][sb] == c && f->sf[0][sb][t / 12] == sf;
    i32 e[MAXP][3], a0, a1;
    scale s;
    scale_of(&s, c, sf);
    Fj(np, Fk(3, e[j][k] = avg_in(&s, b->p[j].e[k], top)));
    a0 = avg_in(&s, b->a[0], top);  a1 = avg_in(&s, b->a[1], top);
    for (i = t; i < t + 12; i++) {
      i32 * x = b->x + NOW - i, g[MAXX] = { 0 }, mu[NIN], z[MAXP];
      int sx[NIN], ne = 0, xo = 0, sq, v, c0, ax;
      if (grp && i % 3 == 0 && code_odd(m, f, ch, sb, c, i)) {
        x[0] = x[-1] = x[-2] = 0;
        i += 2;
        continue;
      }
      if (ch) { g[0] = o[-i];  g[1] = o[1 - i];  g[2] = i + 1 < f->ns ? o[-1 - i] : 0; }
      Fj(np,
        z[j] = CLAMP(to_step(&s, pred_run(b->p + j, x, g)), -lim, lim);
        mu[ne] = z[j];
        sx[ne++] = spread(e[j], SW[have], s0, m->vol[i]);
        mu[ne] = z[j];  sx[ne++] = sigidx((u32) (((i64) e[j][0] * 13 >> (4 + EPR)) + 13)));
      mu[ne] = 0;
      sx[ne++] = sigidx((u32) ((i32) ((a0 + (i64) a1) * 90 >> (8 + EPR)) + s2));
      qs.z = z[0];
      c0 = (z[0] + 128) >> 8;
      if (have) {
        int sg = z[0] - c0 * 256 < 0 ? -1 : 1;
        if (same) xo = 9 + CLAMP(sg * (f->q[0][sb][i] - c0), -7, 7);
        else xo = near_other(sg, c0, to_step(&s, o[-i]));
      }
      sq = MAX((sx[0] >> 5) - 2, 0);
      qs.a = m->w1 + xo * NODES;
      qs.b = m->w2 + (c * 8 + MIN(ABS(c0), 7)) * NODES;
      qs.c[0] = m->cx + ((c * NXO + xo) * 8 + MIN(sq, 7)) * NODES;
      v = code_q(m, &qs, mu, sx, 2 * np + 1, 1, f->q[ch][sb][i]);
      f->q[ch][sb][i] = (i16) v;
      x[0] = (i32) ((v * s.st) >> s.down);
      m->vol[i] += (MIN((int) ((i64) ABS(v * 256 - z[0]) * ISIG[sx[0]] >> 16), VOLMAX) -
                    m->vol[i]) >> 3;
      Fj(np,
        i32 r = ABS(v * 256 - z[j]) << EPR;
        e[j][0] += (r - e[j][0]) >> 2;
        e[j][1] += (i32) ((i64) (r - e[j][1]) * 5 >> 6);
        e[j][2] += (i32) ((i64) (r - e[j][2]) * 5 >> 8);
        pred_up(b->p + j, x, g));
      ax = ABS(v) << (8 + EPR);
      a0 += (i32) ((i64) (ax - a0) * 5 >> 4);
      a1 += (i32) ((i64) (ax - a1) * 13 >> 8);
    }
    Fj(np, Fk(3, b->p[j].e[k] = avg_out(&s, e[j][k])));
    b->a[0] = avg_out(&s, a0);  b->a[1] = avg_out(&s, a1);
  }
}

static void code_band(l12_mdl * m, l12_frame * f, int ch, int sb) {
  if (m->c.np == 1) band_any(m, f, ch, sb, 1);
  else if (m->c.np == 2) band_any(m, f, ch, sb, 2);
  else band_any(m, f, ch, sb, 3);
}

static void gap(const l12_mdl * m, band * b) {
  int i, j;
  if (b->gap) return;
  b->gap = 1;
  Fj(m->c.np,
    pred * p = b->p + j;
    Fi(p->n, memcpy(p->rh[i], p->r, sizeof p->r)));
}

static void share_band(l12_mdl * m, l12_frame * f, int sb) {
  int i, c = f->qc[0][sb];
  i32 * x = m->b[1][sb].x + NOW;
  memcpy(f->q[1][sb], f->q[0][sb], sizeof f->q[1][sb]);
  Fi(f->ns, x[-i] = c == L12_NOQ || f->odd[0][sb] >> (i / 3) & 1 ? 0
                    : dequant(f->q[0][sb][i], c, f->sf[1][sb][i / 12]));
}

static INLINE u32 hash(u32 a, u32 b, u32 c, u32 d) {
  u32 h = a * 0x9E3779B1u ^ b * 0x85EBCA77u;
  h ^= h >> 15;  h *= 0xC2B2AE3Du;
  h = (h ^ h >> 13 ^ c) * 0x9E3779B1u;
  h = (h ^ h >> 15 ^ d) * 0x85EBCA77u;
  return h ^ h >> 16;
}

static u32 code_tree(l12_mdl * m, int set, int nb, u32 v, const u32 * h) {
  u32 node = 1;
  int i, j;
  for (i = nb - 1; i >= 0; i--) {
    ctr * c[NSIDE + 1];
    i16 in[NIN] = { 0 };
    int bit;
    Fj(NSIDE + 1,
      c[j] = m->side[j] + ((h[j] + node * 40503u) & ((1 << SIDE_BITS) - 1));
      in[j] = stc(c[j]));
    in[NIN - 1] = ST_ONE;
    bit = mix1(m, in, m->ws + set * 64 + node, (int) (v >> i & 1));
    Fj(NSIDE + 1, ctr_up(c[j], bit, LIM_SLOW));
    node = node * 2 + (u32) bit;
  }
  return node - (1u << nb);
}

#define NONE 99

static int code_alloc(l12_mdl * m, l12_frame * f, u32 lc) {
  int sb, ch;
  u32 h[NSIDE + 1];
  for (sb = 0; sb < f->nsb; sb++) {
    int nb = l12_albits(f, sb);
    u32 s = lc * 32 + (u32) sb;
    for (ch = 0; ch < f->nch; ch++) {
      u32 prev = m->al[ch][sb], near = sb ? f->al[ch][sb - 1] : NONE;
      u32 other = ch ? f->al[0][sb] : NONE;
      if (ch >= l12_chans(f, sb)) f->al[ch][sb] = f->al[0][sb];
      else {
        h[0] = hash(s, prev, 1, 0);  h[1] = hash(s, near, 2, 0);
        h[2] = hash(s, other, 3, 0);  h[3] = hash(lc, prev, near, other);
        h[4] = hash(s, 0, 5, 0);
        h[5] = hash(prev, other, 6, (u32) ch);  h[6] = hash(prev, near, 7, (u32) ch);
        f->al[ch][sb] = (u8) code_tree(m, 0, nb, f->al[ch][sb], h);
      }
      f->qc[ch][sb] = (u8) l12_qclass(f, sb, f->al[ch][sb]);
      if (f->al[ch][sb] && f->qc[ch][sb] == L12_NOQ) return 0;
    }
  }
  return 1;
}

static INLINE int rel(int sg, int v) {
  return NEARS / 2 + CLAMP(sg * v, -(NEARS / 2), NEARS / 2);
}

static INLINE int before(const sfband * b, const l12_frame * f, int i) {
  return b->v[f->layer == 2 ? 3 - i : 1];
}

static int code_sf(l12_mdl * m, const l12_frame * f, int ch, int sb, int i, int mi, int v) {
  sfband * b = &m->sb[ch][sb], * o = sb ? b - 1 : NULL;
  int near = b->v[0], sx[NIN], j, c0, sg, ne = 0, rn, trend;
  i32 mu[NIN];
  int have = ch && f->al[0][sb], other = have ? f->sf[0][sb][i] : near;
  int below = o && f->al[ch][sb - 1] ? f->sf[ch][sb - 1][i] : -1;
  pred * p[2];
  qset q;
  i32 g[MAXX] = { 0 };
  Fj(3, g[j] = b->v[j] * SFONE - b->mean);
  if (below >= 0) {
    g[3] = below * SFONE - o->mean;
    g[4] = before(o, f, i) * SFONE - o->mean;
  }
  if (have) {
    g[5] = other * SFONE - m->sb[0][sb].mean;
    g[6] = before(&m->sb[0][sb], f, i) * SFONE - m->sb[0][sb].mean;
  }
  g[7] = f->al[ch][sb] * SFONE - b->am;
  g[8] = (f->al[ch][sb] - m->al[ch][sb]) * SFONE;
  g[9] = have ? f->al[0][sb] * SFONE - m->sb[0][sb].am : 0;
  p[0] = &b->p;  p[1] = m->sp + ch;
  Fj(2,
    i64 r = pred_run(p[j], g, g) + b->mean;
    mu[ne] = (i32) CLAMP((r >> 4) - (SFMID + 1) * 256, -(SFMID + 1) * 256, SFMID * 256);
    sx[ne++] = sigidx((u32) (((i64) b->p.e[0] + b->p.e[1] + b->p.e[2]) * 5 >> 8) + 140);
    mu[ne] = mu[ne - 1];
    sx[ne++] = sigidx((u32) (p[j]->e[1] * 16 >> 8) + 20));
  c0 = (mu[0] + 128) >> 8;  sg = mu[0] < c0 * 256 ? -1 : 1;  c0 += SFMID + 1;
  q.a = m->sw1 + mi * NODES;  q.b = m->sw2 + (ch * NSB + sb) * NODES;
  q.mid = SFMID;  q.z = mu[0];
  rn = rel(sg, near - c0);
  trend = below < 0 ? 0 : NEARS + rel(sg, near + below - before(o, f, i) - c0);
  q.c[0] = m->sc[0] + (mi * NEARS + rn) * NODES;
  q.c[1] = m->sc[1] + ((have * NEARS + rel(sg, other - c0)) * NEARS + rn) * NODES;
  q.c[2] = m->sc[2] + trend * NODES;
  m->lr *= 3;
  v = code_q(m, &q, mu, sx, 4, 3, v - 32) + 32;
  m->lr /= 3;
  Fj(2,
    i32 x = v * SFONE - b->mean, e = ABS((v - 32) * 256 - mu[2 * j]) * 16;
    p[j]->e[0] += (e - p[j]->e[0]) >> 2;
    p[j]->e[1] += (e - p[j]->e[1]) >> 4;
    p[j]->e[2] += (e - p[j]->e[2]) >> 6;
    feat_up(p[j], x, g);
    if (++p[j]->cnt >= p[j]->k) { p[j]->cnt = 0;  pred_solve(p[j], g, 0); });
  b->mean += (v * SFONE - b->mean) >> 5;
  b->am += (f->al[ch][sb] * SFONE - b->am) >> 5;
  return v;
}

static INLINE u32 shape(const u8 * s) {
  int a = s[1] - s[0], b = s[2] - s[1];
  return (u32) ((CLAMP(a, -2, 2) + 2) * 5 + CLAMP(b, -2, 2) + 2);
}

static int code_si(l12_mdl * m, const l12_frame * f, int ch, int sb, u32 v) {
  const u8 * w = m->sb[ch][sb].v;
  u32 h[NSIDE + 1], s = (u32) (f->tab * 64 + ch * 32 + sb);
  u32 near = sb && f->al[ch][sb - 1] ? f->si[ch][sb - 1] : 9;
  u32 other = ch && f->al[0][sb] ? f->si[0][sb] : 9;
  u32 prev = m->si[ch][sb], a = f->al[ch][sb];
  u32 sn = near < 9 ? shape(f->sf[ch][sb - 1]) : 99, so = other < 9 ? shape(f->sf[0][sb]) : 99;
  h[0] = hash(s, prev, 6, 0);  h[1] = hash(sn, near, 7, 0);
  h[2] = hash(so, other, 8, 0);  h[3] = hash(near, prev, other, a + 100);
  h[4] = hash(s, a, 10, 0);
  h[5] = hash((u32) MIN(ABS(w[0] - w[1]), 3), (u32) MIN(ABS(w[1] - w[2]), 3), 11,
              (u32) MIN(ABS(w[2] - w[3]), 3) * 4 + prev);
  h[6] = hash(near, other, 12, (u32) ch);
  return (int) code_tree(m, 1, 2, v, h);
}

static void code_scf(l12_mdl * m, l12_frame * f) {
  int sb, ch, i;
  for (sb = 0; sb < f->nsb; sb++)
    for (ch = 0; ch < f->nch; ch++) {
      u8 * sf = f->sf[ch][sb];
      sfband * b = &m->sb[ch][sb];
      int mask, si = 0;
      if (!f->al[ch][sb]) continue;
      if (f->layer == 2) f->si[ch][sb] = (u8) (si = code_si(m, f, ch, sb, f->si[ch][sb]));
      mask = l12_sfmask(f, si);
      Fi(f->layer == 1 ? 1 : 3,
        if (mask >> i & 1) sf[i] = (u8) code_sf(m, f, ch, sb, i, si * 3 + i, sf[i]);
        else sf[i] = sf[i - 1];
        b->v[3] = b->v[2];  b->v[2] = b->v[1];  b->v[1] = b->v[0];  b->v[0] = sf[i]);
    }
}

#if !defined(BLR_CM_AVX2)
static
#endif
int LM_FRAME(l12_mdl * m, l12_frame * f) {
  u32 lc = (u32) f->layer * 8 + f->tab;
  int sb, ch, i;
  m->lr = 82 + 246 * 20 / (20 + m->seen);
  m->seen = MIN(m->seen + 1, 1 << 20);
  if (m->d) memset(f->odd, 0, sizeof f->odd);
  Fi(L12_NS, m->vol[i] = VOL1);
  if (!code_alloc(m, f, lc)) return 0;
  code_scf(m, f);
  for (sb = 0; sb < f->nsb; sb++)
    for (ch = 0; ch < f->nch; ch++) {
      band * b = &m->b[ch][sb];
      if (ch < l12_chans(f, sb) && f->al[ch][sb]) {
        code_band(m, f, ch, sb);
        b->gap = 0;
        continue;
      }
      gap(m, b);
      if (ch >= l12_chans(f, sb)) share_band(m, f, sb);
      else memset(b->x, 0, L12_NS * sizeof (i32));
    }
  for (sb = 0; sb < f->nsb; sb++)
    for (ch = 0; ch < f->nch; ch++) {
      i32 * x = m->b[ch][sb].x;
      memmove(x + L12_NS, x + L12_NS - f->ns, HN * sizeof (i32));
    }
  Fi(NCH, for (sb = 0; sb < NSB; sb++) {
    int on = i < f->nch && sb < f->nsb && f->al[i][sb];
    m->al[i][sb] = on ? f->al[i][sb] : 0;
    m->si[i][sb] = on && f->layer == 2 ? f->si[i][sb] : 0;
  });
  return 1;
}

#if !defined(BLR_CM_AVX2)

int l12_mdl_frame(l12_mdl * m, l12_frame * f) {
#if defined(HAVE_AVX2)
  if (m->avx2) return l12_mdl_frame_avx2(m, f);
#endif
  return frame_base(m, f);
}

u32 l12_mdl_num(l12_mdl * m, int slot, int nb, u32 v) {
  ctr * c = m->slot[slot];
  u32 node = 1;
  int i;
  for (i = nb - 1; i >= 0; i--)
    node = node * 2 + (u32) code_ctr(m, c + MIN(node, 63), (int) (v >> i & 1), LIM_FAST);
  return node - (1u << nb);
}

#define PADBIT 9
#define HDRBITS 21

static int code_pad(l12_mdl * m, int bit) {
  int edge = m->padrate - m->padrem, cx = 3;
  if (m->padlo >= edge) cx = 0;
  else if (m->padhi <= edge) cx = 1;
  else if (m->padhi - edge > edge - m->padlo) cx = 2;
  bit = code_ctr(m, m->pad + cx, bit, LIM_FAST);
  if (bit) m->padlo = MAX(m->padlo, edge);
  else m->padhi = MIN(m->padhi, edge);
  if (m->padlo >= m->padhi) { m->padlo = 0;  m->padhi = m->padrate; }
  else {
    m->padlo += m->padrem - bit * m->padrate;
    m->padhi += m->padrem - bit * m->padrate;
  }
  return bit;
}

u32 l12_mdl_header(l12_mdl * m, u32 h) {
  u32 p = m->hdr, k = 1u << PADBIT, r = 0xFFFFFFFFu << HDRBITS;
  int i, same = 1, bit;
  l12_hdr f;
  if (code_ctr(m, &m->hsame, !((h ^ p) & ~k), LIM_SLOW)) r = p & ~k;
  else {
    for (i = HDRBITS - 1; i >= 0; i--) {
      int b = (int) (p >> i & 1);
      if (i == PADBIT) continue;
      bit = code_ctr(m, &m->hd[i][b][same], (int) (h >> i & 1), LIM_FAST);
      same &= bit == b;
      r |= (u32) bit << i;
    }
    m->padlo = m->padrem = 0;  m->padhi = m->padrate = 1;
    if (l12_header(r, L12_MAXFRAME, &f) && f.bri) {
      m->padhi = m->padrate = f.rate;
      m->padrem = f.layer == 1 ? 12 * f.br - f.bytes / 4 * f.rate
                               : 144 * f.br - f.bytes * f.rate;
    }
  }
  bit = code_pad(m, (int) (h >> PADBIT & 1));
  r |= (u32) bit << PADBIT;
  m->hdr = r;
  return r;
}

void l12_mdl_bytes(l12_mdl * m, u8 * b, sz n) {
  sz i;
  int j, k;
  Fi(n,
    u32 h[NBYTECX], c1 = m->hist & 255, node = 1;
    Fj(NBYTECX, h[j] = hash(j == 4 ? c1 : j ? m->hist & (0xFFFFFFFFu >> (32 - 8 * j)) : 0,
                            (u32) j, 21, 0));
    for (k = 7; k >= 0; k--) {
      ctr * c[NBYTECX];
      i16 in[NIN] = { 0 };
      int bit;
      Fj(NBYTECX,
        c[j] = m->by[j] + ((h[j] + node * 40503u) & ((1 << BYTE_BITS) - 1));
        in[j] = stc(c[j]));
      in[NIN - 1] = ST_ONE;
      bit = mix2(m, in, m->wb[0] + node, m->wb[1] + c1, b[i] >> k & 1);
      Fj(NBYTECX, ctr_up(c[j], bit, LIM_SLOW));
      node = node * 2 + (u32) bit;
    }
    b[i] = (u8) node;
    m->hist = m->hist << 8 | (node & 255));
}

void l12_mdl_tail(l12_mdl * m, u8 * b, int pos, int end) {
  int p, z = 1, k;
  if (pos >= end) return;
  if (!m->d) for (p = pos; p < end && z; p++) z = !(b[p >> 3] >> (7 - (p & 7)) & 1);
  z = code_ctr(m, m->tz + m->tz0, z, LIM_FAST);
  m->tz0 = z;
  if (z) return;
  for (p = pos; p < end; ) {
    int n = 8 - (p & 7), at = (end - p) >> 3;
    u32 node = 1, last = m->tail[at], c1 = m->hist & 255, h[4];
    h[0] = hash(MIN(at, 255), last, 22, 0);  h[1] = hash(c1, last, 23, 0);
    h[2] = hash(m->hist & 0xFFFF, 0, 24, 0);  h[3] = hash(MIN(at, 255), c1, 25, 0);
    n = MIN(n, end - p);
    for (k = 0; k < n; k++, p++) {
      ctr * c[4];
      i16 in[NIN] = { 0 };
      int bit = b[p >> 3] >> (7 - (p & 7)) & 1, j;
      Fj(4,
        c[j] = m->by[j] + ((h[j] + node * 40503u) & ((1 << BYTE_BITS) - 1));
        in[j] = stc(c[j]));
      in[NIN - 1] = ST_ONE;
      bit = mix1(m, in, m->wt + node, bit);
      Fj(4, ctr_up(c[j], bit, LIM_SLOW));
      node = node * 2 + (u32) bit;
      if (m->d) b[p >> 3] = (u8) (b[p >> 3] | bit << (7 - (p & 7)));
    }
    m->tail[at] = (u8) node;
    m->hist = m->hist << 8 | (node & 255);
  }
}

static void ctr_init(ctr * c, sz n) {
  sz i;
  Fi(n, c[i].p = 32768;  c[i].n = 0);
}

static void ws_init(wset * w, sz n, int nx, int nc, int one) {
  sz i;
  int j;
  Fi(n, Fj(NIN, w[i].w[j] = j < nx ? one / nx : j < nx + nc ? one / (4 * nc) : 0));
}

l12_mdl * l12_mdl_new(int cfg, rc_enc * e, rc_dec * d) {
  l12_mdl * m = xcalloc(1, sizeof *m);
  int i, j, k;
  m->avx2 = blr_cpu_avx2();
  m->c = CFGS[cfg];  m->e = e;  m->d = d;
  m->lr = 164;
  Fi(NCH, Fj(NSB, Fk(m->c.np,
    pred * p = &m->b[i][j].p[k];
    const pcfg * c = m->c.p + k;
    p->n = c->n;  p->x = i ? c->x : 0;  p->fs = c->fs;  p->k = c->k)));
  ws_init(m->w1, NSET1, 2 * m->c.np + 1, 0, WONE / 2);
  ws_init(m->w2, NSET2, 2 * m->c.np + 1, 0, WONE / 2);
  Fi(NCH,
    pred * p = m->sp + i;
    p->x = SFX;  p->fs = 7;  p->k = 16;
    Fj(NSB, p = &m->sb[i][j].p;  p->x = SFX;  p->fs = 7;  p->k = 16;
            m->sb[i][j].mean = 32 * SFONE));
  ws_init(m->sw1, ARRAY_LEN(m->sw1), 4, 0, WONE / 2);
  ws_init(m->sw2, ARRAY_LEN(m->sw2), 4, 0, WONE / 2);
  ctr_init(m->sc[0], sizeof m->sc / sizeof (ctr));
  ws_init(m->ws, ARRAY_LEN(m->ws), 0, NSIDE + 1, WONE);
  ws_init(m->wb[0], 512, 0, NBYTECX, WONE);
  ws_init(m->wt, 256, 0, 4, WONE);
  ctr_init(m->cx, ARRAY_LEN(m->cx));
  ctr_init(m->low[0][0], sizeof m->low / sizeof (ctr));
  ctr_init(&m->odd, 1);  ctr_init(m->oddbits, ARRAY_LEN(m->oddbits));
  ctr_init(m->side[0], sizeof m->side / sizeof (ctr));
  ctr_init(m->slot[0], sizeof m->slot / sizeof (ctr));
  ctr_init(m->hd[0][0], sizeof m->hd / sizeof (ctr));
  ctr_init(&m->hsame, 1);  ctr_init(m->pad, 4);  ctr_init(m->tz, 2);
  ctr_init(m->by[0], sizeof m->by / sizeof (ctr));
  return m;
}

void l12_mdl_free(l12_mdl * m) { xfree(m); }

#endif

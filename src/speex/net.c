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
#include "sys/cpu.h"

#if defined(BLR_CM_AVX2)
#include <immintrin.h>
#elif defined(BLR_CM_SSE2)
#include <emmintrin.h>
#endif

static INLINE i32 pair(const i16 * x, int k) {
  return (i32) ((u32) (u16) x[2 * k] | (u32) (u16) x[2 * k + 1] << 16);
}

#if defined(BLR_CM_AVX2)
#define LD(p) _mm256_loadu_si256((const __m256i *) (const void *) (p))
#define ST(p, v) _mm256_storeu_si256((__m256i *) (void *) (p), v)
#define MAC(s, w, x) _mm256_add_epi32(s, _mm256_madd_epi16(LD(w), x))
static INLINE i32 lane_sum(__m256i v) {
  __m128i t = _mm_add_epi32(_mm256_castsi256_si128(v),
                            _mm256_extracti128_si256(v, 1));
  t = _mm_add_epi32(t, _mm_srli_si128(t, 8));
  return _mm_cvtsi128_si32(_mm_add_epi32(t, _mm_srli_si128(t, 4)));
}

static void acc_run(i32 * s, const i16 * w, const i16 * x, int np, int n) {
  int i, k;
  for (i = 0; i + 32 <= n; i += 32) {
    __m256i a = LD(s + i), b = LD(s + i + 8), c = LD(s + i + 16),
            d = LD(s + i + 24);
    const i16 * q = w + 2 * i;
    for (k = 0; k < np; k++, q += 2 * n) {
      i32 p = pair(x, k);
      __m256i v;
      if (!p) continue;
      v = _mm256_set1_epi32(p);
      a = MAC(a, q, v);  b = MAC(b, q + 16, v);
      c = MAC(c, q + 32, v);  d = MAC(d, q + 48, v);
    }
    ST(s + i, a);  ST(s + i + 8, b);  ST(s + i + 16, c);  ST(s + i + 24, d);
  }
  for (; i < n; i += 16) {
    __m256i a = LD(s + i), b = LD(s + i + 8);
    const i16 * q = w + 2 * i;
    for (k = 0; k < np; k++, q += 2 * n) {
      __m256i v = _mm256_set1_epi32(pair(x, k));
      a = MAC(a, q, v);  b = MAC(b, q + 16, v);
    }
    ST(s + i, a);  ST(s + i + 8, b);
  }
}

static void learn_run(i16 * w, const i16 * a, const i16 * b, int np, int n,
                      const i16 * r) {
  const __m256i top = _mm256_set1_epi16(-32768);
  int i, k;
  for (k = 0; k < np; k++, w += 2 * n, r += SX_DSTEP) {
    const i32 p = pair(b, k);
    const __m256i v = _mm256_set1_epi32(p);
    if (!p) continue;
    for (i = 0; i < 2 * n; i += 16) {
      const __m256i x = LD(a + i);
      const __m256i l = _mm256_xor_si256(_mm256_mullo_epi16(x, v), top);
      const __m256i c = _mm256_cmpgt_epi16(l, LD(r + i));
      ST(w + i, _mm256_adds_epi16(LD(w + i),
                                  _mm256_sub_epi16(_mm256_mulhi_epi16(x, v), c)));
    }
  }
}

static void back_run(const i16 * w, const i16 * a, int np, int n, i32 * g) {
  const __m256i lo = _mm256_set1_epi32(0xFFFF);
  int i, k;
  for (k = 0; k < np; k++, w += 2 * n) {
    __m256i s = _mm256_setzero_si256(), t = s;
    for (i = 0; i < 2 * n; i += 16) {
      const __m256i x = LD(a + i), y = LD(w + i);
      s = _mm256_add_epi32(s, _mm256_madd_epi16(y, _mm256_and_si256(x, lo)));
      t = _mm256_add_epi32(t, _mm256_madd_epi16(y, _mm256_andnot_si256(lo, x)));
    }
    g[2 * k] = lane_sum(s);  g[2 * k + 1] = lane_sum(t);
  }
}
#elif defined(BLR_CM_SSE2)
#define LD(p) _mm_loadu_si128((const __m128i *) (const void *) (p))
#define ST(p, v) _mm_storeu_si128((__m128i *) (void *) (p), v)
#define MAC(s, w, x) _mm_add_epi32(s, _mm_madd_epi16(LD(w), x))
static void acc_run(i32 * s, const i16 * w, const i16 * x, int np, int n) {
  int i, k;
  for (i = 0; i < n; i += 16) {
    __m128i a = LD(s + i), b = LD(s + i + 4), c = LD(s + i + 8),
            d = LD(s + i + 12);
    const i16 * q = w + 2 * i;
    for (k = 0; k < np; k++, q += 2 * n) {
      i32 p = pair(x, k);
      __m128i v;
      if (!p) continue;
      v = _mm_set1_epi32(p);
      a = MAC(a, q, v);  b = MAC(b, q + 8, v);
      c = MAC(c, q + 16, v);  d = MAC(d, q + 24, v);
    }
    ST(s + i, a);  ST(s + i + 4, b);  ST(s + i + 8, c);  ST(s + i + 12, d);
  }
}

static void learn_run(i16 * w, const i16 * a, const i16 * b, int np, int n,
                      const i16 * r) {
  const __m128i top = _mm_set1_epi16(-32768);
  int i, k;
  for (k = 0; k < np; k++, w += 2 * n, r += SX_DSTEP) {
    const i32 p = pair(b, k);
    const __m128i v = _mm_set1_epi32(p);
    if (!p) continue;
    for (i = 0; i < 2 * n; i += 8) {
      const __m128i x = LD(a + i);
      const __m128i l = _mm_xor_si128(_mm_mullo_epi16(x, v), top);
      const __m128i c = _mm_cmpgt_epi16(l, LD(r + i));
      ST(w + i, _mm_adds_epi16(LD(w + i),
                               _mm_sub_epi16(_mm_mulhi_epi16(x, v), c)));
    }
  }
}
#else
static void acc_run(i32 * s, const i16 * w, const i16 * x, int np, int n) {
  int i, k;
  for (k = 0; k < np; k++, w += 2 * n) {
    const i32 a = x[2 * k], b = x[2 * k + 1];
    if (!a && !b) continue;
    Fi(n, s[i] = (i32) ((u32) s[i] + (u32) (w[2 * i] * a + w[2 * i + 1] * b)));
  }
}

static void learn_run(i16 * w, const i16 * a, const i16 * b, int np, int n,
                      const i16 * r) {
  int i, k;
  for (k = 0; k < np; k++, w += 2 * n, r += SX_DSTEP) {
    if (!pair(b, k)) continue;
    Fi(2 * n,
      const i32 v = a[i] * b[2 * k + (i & 1)] + 32767 - r[i];
      const i32 t = w[i] + (v >> 16);
      w[i] = (i16) CLAMP(t, -32768, 32767));
  }
}
#endif

#if !defined(BLR_CM_AVX2) && !defined(BLR_CM_SSE2)
static void back_run(const i16 * w, const i16 * a, int np, int n, i32 * g) {
  int i, k;
  for (k = 0; k < np; k++, w += 2 * n) {
    i32 s = 0, t = 0;
    Fi(n, s += w[2 * i] * a[2 * i];  t += w[2 * i + 1] * a[2 * i]);
    g[2 * k] = s;  g[2 * k + 1] = t;
  }
}
#endif

#if defined(BLR_CM_AVX2)
static void cor_run(const i16 * s, i32 * c0, i32 * c1) {
  __m256i a[SX_W1 / 16];
  int i, k;
  Fk(SX_W1 / 16, a[k] = LD(s - 16 * (k + 1)));
  Fi(SX_NLAG,
    const i16 * p = s - SX_LAG0 - i;
    __m256i v = _mm256_setzero_si256();
    __m128i t;
    for (k = 0; k < SX_W0 / 16; k++) v = MAC(v, p - 16 * (k + 1), a[k]);
    t = _mm_add_epi32(_mm256_castsi256_si128(v), _mm256_extracti128_si256(v, 1));
    t = _mm_add_epi32(t, _mm_srli_si128(t, 8));
    c0[i] = _mm_cvtsi128_si32(_mm_add_epi32(t, _mm_srli_si128(t, 4)));
    for (; k < SX_W1 / 16; k++) v = MAC(v, p - 16 * (k + 1), a[k]);
    t = _mm_add_epi32(_mm256_castsi256_si128(v), _mm256_extracti128_si256(v, 1));
    t = _mm_add_epi32(t, _mm_srli_si128(t, 8));
    c1[i] = _mm_cvtsi128_si32(_mm_add_epi32(t, _mm_srli_si128(t, 4))));
}
#elif defined(BLR_CM_SSE2)
static void cor_run(const i16 * s, i32 * c0, i32 * c1) {
  int i, k;
  Fi(SX_NLAG,
    const i16 * p = s - SX_LAG0 - i;
    __m128i v = _mm_setzero_si128(), t;
    for (k = 1; k <= SX_W0 / 8; k++) v = MAC(v, p - 8 * k, LD(s - 8 * k));
    t = _mm_add_epi32(v, _mm_srli_si128(v, 8));
    c0[i] = _mm_cvtsi128_si32(_mm_add_epi32(t, _mm_srli_si128(t, 4)));
    for (; k <= SX_W1 / 8; k++) v = MAC(v, p - 8 * k, LD(s - 8 * k));
    t = _mm_add_epi32(v, _mm_srli_si128(v, 8));
    c1[i] = _mm_cvtsi128_si32(_mm_add_epi32(t, _mm_srli_si128(t, 4))));
}
#else
static void cor_run(const i16 * s, i32 * c0, i32 * c1) {
  int i, k;
  Fi(SX_NLAG,
    const i16 * p = s - SX_LAG0 - i;
    i32 v = 0;
    for (k = 1; k <= SX_W0; k++) v += s[-k] * p[-k];
    c0[i] = v;
    for (; k <= SX_W1; k++) v += s[-k] * p[-k];
    c1[i] = v);
}
#endif

#if defined(BLR_CM_SSE2)
const sx_ops sx_ops_sse2 = {
  acc_run, cor_run, NULL, NULL, NULL, NULL, learn_run, NULL, NULL, NULL, NULL
};
#else
static void lags_run(const i16 * a, const i16 * b, const i16 * v, const i16 * w,
                     i32 * q) {
  int k;
  Fk(SX_NLAG,
    const i32 x = MAX(a[k], 0), y = MAX(b[k], 0);
    const i32 x2 = x * x >> 8, y2 = y * y >> 8;
    q[k] = v[k] * 256 + a[k] * w[0] + b[k] * w[1] + x2 * w[2] + y2 * w[3] +
           (x2 * x2 >> 8) * w[4] + (y2 * y2 >> 8) * w[5]);
}

#if defined(BLR_CM_AVX2)
static i32 dot(const i16 * a, const i16 * b) {
  __m256i s = _mm256_madd_epi16(LD(a), LD(b));
  s = MAC(s, a + 16, LD(b + 16));
  return lane_sum(MAC(s, a + 32, LD(b + 32)));
}

static uint64_t power_run(const i32 * y) {
  __m256i s = _mm256_setzero_si256();
  uint64_t t[4];
  int k;
  for (k = 0; k < SX_SUB; k += 8) {
    const __m256i a = LD(y + k), b = _mm256_srli_epi64(a, 32);
    s = _mm256_add_epi64(s, _mm256_mul_epi32(a, a));
    s = _mm256_add_epi64(s, _mm256_mul_epi32(b, b));
  }
  ST(t, s);
  return t[0] + t[1] + t[2] + t[3];
}
#else
static i32 dot(const i16 * a, const i16 * b) {
  i32 s = 0;
  int k;
  Fk(SX_TAPS, s += a[k] * b[k]);
  return s;
}

static uint64_t power_run(const i32 * y) {
  uint64_t s = 0;
  int k;
  Fk(SX_SUB, s += (uint64_t) ((int64_t) y[k] * y[k]));
  return s;
}
#endif

static void taps_run(const i16 (* t)[SX_TAPS], i32 * q) {
  int i, k;
  Fi(3, for (k = i; k < 3; k++) *q++ = dot(t[i], t[k]));
}

#define SX_EXTOP 2047
#define SX_EXONE 4096

static INLINE u32 decay(u32 d) {
  const u32 u = d * 1477 >> 10, f = u & 255;
  const u32 v = (SX_EXONE - (f * (2751 - (f * 703 >> 8)) >> 8)) >> (u >> 8);
  return MAX(v, 1);
}

#if defined(BLR_CM_AVX2)
static u32 soft_run(const i32 * s, int n, int shift, u32 * f) {
  const __m256i top = _mm256_set1_epi32(SX_EXTOP), one = _mm256_set1_epi32(1);
  const __m256i lo = _mm256_set1_epi32(255);
  const __m128i sh = _mm_cvtsi32_si128(shift);
  __m256i m = LD(s), t = _mm256_setzero_si256();
  int i;
  if (n < 8) {
    u32 r = 0;
    i32 h = s[0];
    for (i = 1; i < n; i++) if (s[i] > h) h = s[i];
    Fi(n, r += f[i] = decay(MIN(((u32) h - (u32) s[i]) >> shift, SX_EXTOP)));
    return r;
  }
  for (i = 8; i < n; i += 8) m = _mm256_max_epi32(m, LD(s + i));
  m = _mm256_max_epi32(m, _mm256_permute2x128_si256(m, m, 1));
  m = _mm256_max_epi32(m, _mm256_shuffle_epi32(m, 0x4E));
  m = _mm256_max_epi32(m, _mm256_shuffle_epi32(m, 0xB1));
  for (i = 0; i < n; i += 8) {
    __m256i d = _mm256_srl_epi32(_mm256_sub_epi32(m, LD(s + i)), sh), u, q, v;
    d = _mm256_min_epu32(d, top);
    u = _mm256_srli_epi32(_mm256_mullo_epi32(d, _mm256_set1_epi32(1477)), 10);
    q = _mm256_and_si256(u, lo);
    v = _mm256_srli_epi32(_mm256_mullo_epi32(q, _mm256_set1_epi32(703)), 8);
    v = _mm256_sub_epi32(_mm256_set1_epi32(2751), v);
    v = _mm256_srli_epi32(_mm256_mullo_epi32(q, v), 8);
    v = _mm256_sub_epi32(_mm256_set1_epi32(SX_EXONE), v);
    v = _mm256_srlv_epi32(v, _mm256_srli_epi32(u, 8));
    v = _mm256_max_epi32(v, one);
    t = _mm256_add_epi32(t, v);
    ST(f + i, v);
  }
  return (u32) lane_sum(t);
}

static u32 upto_run(const u32 * f, int n) {
  __m256i t = _mm256_setzero_si256();
  u32 s = 0;
  int i;
  for (i = 0; i + 8 <= n; i += 8) t = _mm256_add_epi32(t, LD(f + i));
  for (; i < n; i++) s += f[i];
  return s + (u32) lane_sum(t);
}

static int find_run(const u32 * f, u32 t, u32 * lo) {
  u32 s = 0;
  int i = 0;
  for (;; i += 8) {
    const u32 v = s + (u32) lane_sum(LD(f + i));
    if (v > t) break;
    s = v;
  }
  for (; t - s >= f[i]; i++) s += f[i];
  *lo = s;
  return i;
}

static void norm_run(const i32 * c, const u32 * f, int sh, int m, i32 te,
                     const u16 * rsq, i16 * r) {
  const __m128i rs = _mm_cvtsi32_si128(MAX(m - 4, 0));
  const __m128i ls = _mm_cvtsi32_si128(MAX(4 - m, 0));
  const __m128i fs = _mm_cvtsi32_si128(sh);
  const __m256i t = _mm256_set1_epi32(te), lim = _mm256_set1_epi32(256);
  int k;
  for (k = 0; k < SX_NLAG; k += 8) {
    __m256i v = _mm256_sll_epi32(_mm256_sra_epi32(LD(c + k), rs), ls);
    __m256i q = _mm256_max_epi32(_mm256_srl_epi32(LD(f + k), fs),
                                 _mm256_set1_epi32(1));
    v = _mm256_srai_epi32(_mm256_mullo_epi32(v, t), 15);
    q = _mm256_and_si256(_mm256_i32gather_epi32((const int *) (const void *) rsq,
                                                q, 2),
                         _mm256_set1_epi32(0xFFFF));
    v = _mm256_srai_epi32(_mm256_mullo_epi32(v, q), 19);
    v = _mm256_min_epi32(v, lim);
    v = _mm256_max_epi32(v, _mm256_sub_epi32(_mm256_setzero_si256(), lim));
    _mm_storeu_si128((__m128i *) (void *) (r + k),
                     _mm_packs_epi32(_mm256_castsi256_si128(v),
                                     _mm256_extracti128_si256(v, 1)));
  }
}

const sx_ops sx_ops_avx2 = {
  acc_run, cor_run, soft_run, upto_run, find_run, norm_run, learn_run, back_run,
  lags_run, taps_run, power_run
};
#else
static u16 ex[SX_EXTOP + 1];
static i16 dith[SX_DN];

static u32 soft_run(const i32 * s, int n, int shift, u32 * f) {
  i32 top = s[0];
  u32 t = 0;
  int i;
  for (i = 1; i < n; i++) if (s[i] > top) top = s[i];
  Fi(n,
    const u32 d = ((u32) top - (u32) s[i]) >> shift;
    t += f[i] = ex[MIN(d, SX_EXTOP)]);
  return t;
}

static u32 upto_run(const u32 * f, int n) {
  u32 s = 0;
  int i;
  Fi(n, s += f[i]);
  return s;
}

static int find_run(const u32 * f, u32 t, u32 * lo) {
  u32 s = 0;
  int i;
  for (i = 0; t - s >= f[i]; i++) s += f[i];
  *lo = s;
  return i;
}

static void norm_run(const i32 * c, const u32 * f, int sh, int m, i32 te,
                     const u16 * rsq, i16 * r) {
  int k;
  Fk(SX_NLAG,
    i32 v = m > 4 ? c[k] >> (m - 4) : c[k] * (1 << (4 - m));
    v = (v * te >> 15) * (i32) rsq[MAX(f[k] >> sh, 1)] >> 19;
    r[k] = (i16) CLAMP(v, -256, 256));
}

static const sx_ops ops_base = {
  acc_run, cor_run, soft_run, upto_run, find_run, norm_run, learn_run, back_run,
  lags_run, taps_run, power_run
};
#if defined(HAVE_SSE2)
static sx_ops ops_mix;
#endif
const sx_ops * sx_op = &ops_base;

void sx_net_prepare(void) {
  int i;
  u32 v = 1;
  Fi(SX_EXTOP + 1, ex[i] = (u16) decay((u32) i));
  Fi(SX_DN,
    v ^= v << 13;  v ^= v >> 17;  v ^= v << 5;
    dith[i] = (i16) ((int) (v & 0xFFFF) - 32768));
#if defined(HAVE_SSE2)
  if (blr_cpu_sse2()) {
    ops_mix = ops_base;
    ops_mix.acc = sx_ops_sse2.acc;  ops_mix.cor = sx_ops_sse2.cor;
    ops_mix.learn = sx_ops_sse2.learn;
    sx_op = &ops_mix;
  }
#endif
#if defined(HAVE_AVX2)
  if (blr_cpu_avx2()) sx_op = &sx_ops_avx2;
#endif
}

#define SX_ATOP 14
#define SX_AMIN 10
#define SX_QTOP 12
#define SX_QMIN 10
#define SX_HTOP 16383
#define SX_DBITS 12
static int lanes(int n) { return (n + 15) & ~15; }

void sx_net_first(const sx_nets * q, int id, const i16 * x, int from, int upto,
                  i32 * s) {
  const sx_net * m = q->net + id;
  const sz at = (sz) from * (sz) m->nh;
  int k;
  Fk(q->nw, sx_op->acc(s + k * SX_HMAX, m->a[k] + at, x + from,
                       (upto - from) / 2, m->nh));
}

u32 sx_net_last(const sx_nets * q, int id, const i32 * s, i16 * h, u32 * f) {
  const sx_net * m = q->net + id;
  const int n = lanes(m->no);
  i32 o[SX_OMAX];
  int i, k;
  memset(o, 0, (sz) n * sizeof *o);
  Fk(q->nw,
    Fi(m->nh, i32 v = s[i] >> m->sh[i];  h[i] = (i16) CLAMP(v, 0, SX_HTOP));
    h[m->nh] = SX_HONE;  h[m->nh + 1] = 0;
    sx_op->acc(o, m->b[k], h, m->nh / 2 + 1, n);
    s += SX_HMAX;  h += SX_HMAX + 2);
  return sx_op->soft(o, m->no, m->q + q->nw, f);
}

static const i16 * noise(sx_nets * q) {
  q->seq = q->seq * 1664525u + 1013904223u;
  return dith + (q->seq >> 22);
}

void sx_net_learn(sx_nets * q, int id, const i16 * x, const i16 * h,
                  const u32 * f, u32 tot, int v, int nw) {
  sx_net * m = q->net + id;
  const int n = lanes(m->no), np = m->nh / 2 + 1;
  const u32 r = ((u32) 1 << (16 + SX_DBITS)) / tot;
  i16 d[2 * SX_OMAX], u[SX_HMAX + 2], e[2 * SX_HMAX];
  i32 g[SX_HMAX + 2];
  int i, k;
  memset(d + 2 * m->no, 0, (sz) (n - m->no) * 2 * sizeof *d);
  Fi(m->no, d[2 * i] = d[2 * i + 1] = (i16) -(i32) ((f[i] * r + 32768) >> 16));
  d[2 * v] = d[2 * v + 1] = (i16) (d[2 * v] + (1 << SX_DBITS));
  Fk(nw,
    sx_op->back(m->b[k], d, np, n, g);
    Fi(m->nh + 2, u[i] = (i16) (h[i] >> (14 - m->q)));
    sx_op->learn(m->b[k], d, u, np, n, noise(q));
    Fi(m->nh,
      const i32 t = h[i] ? g[i] >> (m->q + 14 + q->la[k] - m->sh[i]) : 0;
      e[2 * i] = e[2 * i + 1] = (i16) CLAMP(t, -32767, 32767));
    sx_op->learn(m->a[k], e, x, m->ni / 2, m->nh, noise(q));
    h += SX_HMAX + 2);
}

typedef struct { u8 ni, nh;  u16 no;  u8 book, wa, wb; } shape;

#include "speex/shape.h"

typedef struct { const u8 * b;  sz at; } packed;

static int take(packed * p, int n) {
  int v = 0;
  while (n--) { v = v << 1 | (p->b[p->at >> 3] >> (7 - (p->at & 7)) & 1);  p->at++; }
  return v;
}

static const u16 steps[8] = {
  4096, 4467, 4871, 5312, 5793, 6317, 6889, 7512
};

static const u16 bend[9][2] = {
  { 1, 0 }, { 1, 0 }, { 1, 0 }, { 16, 1 }, { 32, 1 }, { 512, 3 }, { 1024, 1 },
  { 1, 0 }, { 1, 0 }
};

static void row(packed * p, int n, int bits, i32 * w) {
  const int e = take(p, 7), half = 1 << (bits - 1);
  const int64_t d = (int64_t) bend[bits][0] << 16;
  int i;
  Fi(n,
    const int v = take(p, bits) - half;
    const int64_t t = (int64_t) v * bend[bits][0] +
                      (int64_t) v * v * v * bend[bits][1];
    w[i] = (i32) blr_fdiv(t * steps[e & 7] * ((int64_t) 16 << (e >> 3)) + d / 2, d));
}

static i16 fit(int64_t v, int n) {
  v = (v + (1 << (n - 1))) >> n;
  return (i16) CLAMP(v, -32767, 32767);
}

static int terms(int book, int c, i32 * f) {
  int g[SX_SUB], d, k, l, z, r = 0, span = 5;
  if (book == SB_GAIN) {
    d = 3;
    Fk(d, g[k] = sx_gain7[c * d + k] + 32);
  } else if (book == SB_HIGH) {
    d = SX_NHP;
    Fk(d, g[k] = sx_highs[4].book[(c & 127) * d + k] * (c > 127 ? -1 : 1));
  } else {
    const sx_low * m = sx_lows + (book - SB_LOW);
    d = SX_SUB / m->ns;
    Fk(d, g[k] = m->book[c * d + k]);
  }
  if (d > 5) span = 3;
  Fk(d, f[r++] = g[k] * 32);
  Fk(d, for (l = k; l < MIN(d, k + span); l++) f[r++] = g[k] * g[l]);
  if (book == SB_GAIN)
    Fk(d, for (l = k; l < d; l++)
      for (z = l; z < d; z++) f[r++] = g[k] * g[l] * g[z] >> 5);
  return r;
}

static void net_read(sx_net * m, const shape * s, packed * p, i16 * mem) {
  const int nh = s->nh, n1 = nh + 1, L = lanes(s->no);
  i32 w[SX_XMAX], * z = xcalloc((sz) s->no * (sz) n1, sizeof *z);
  i32 top = 0;
  int i, j, k;
  m->ni = s->ni;  m->nh = nh;  m->no = s->no;
  m->a[0] = mem;  m->b[0] = mem + (sz) s->ni * (sz) nh;
  Fj(nh,
    i32 t = 0;
    row(p, s->ni, s->wa, w);
    Fi(s->ni, t = MAX(t, ABS(w[i])));
    for (k = SX_ATOP; k > SX_AMIN && t >> (29 - k); k--) {}
    m->sh[j] = (u8) (k - 1);
    Fi(s->ni, m->a[0][(i >> 1) * 2 * nh + 2 * j + (i & 1)] = fit(w[i], 15 - k)));
  if (s->book) {
    i32 f[SX_TERMS], a[SX_TERMS][SX_HMAX + 1], b[SX_OMAX];
    const int r = terms(s->book, 0, f);
    Fk(r, row(p, n1, s->wb, a[k]));
    row(p, s->no, s->wb, b);
    Fi(s->no,
      terms(s->book, i, f);
      Fj(n1,
        int64_t v = 0;
        Fk(r, v += (int64_t) f[k] * a[k][j]);
        z[i * n1 + j] = (i32) (v >> 11));
      z[i * n1 + nh] += b[i]);
  } else Fi(s->no, row(p, n1, s->wb, z + i * n1));
  Fj(n1,
    int64_t v = 0;
    Fi(s->no, v += z[i * n1 + j]);
    v = blr_fdiv(v, s->no);
    Fi(s->no, z[i * n1 + j] = (i32) (z[i * n1 + j] - v);
       top = MAX(top, ABS(z[i * n1 + j]))));
  for (m->q = SX_QTOP; m->q > SX_QMIN && top >> (30 - m->q); m->q--) {}
  Fj(n1,
    Fi(s->no,
      m->b[0][(j >> 1) * 2 * L + 2 * i + (j & 1)] =
        fit(z[i * n1 + j], 15 - m->q)));
  xfree(z);
}

void sx_nets_init(sx_nets * q, int nw) {
  sz n = 0, at[SN_N];
  packed p;
  i32 w[SX_NLAG];
  int i, j;
  p.b = sx_weights;  p.at = 0;
  Fi(SN_N,
    const shape * s = shapes + i;
    at[i] = n;
    n += (sz) s->ni * s->nh + (sz) (s->nh + 2) * (sz) lanes(s->no));
  q->mem = xcalloc(n * (sz) nw, sizeof *q->mem);  q->nw = nw;
  row(&p, SX_NLAG, 8, w);
  Fi(SX_NLAG, q->lag[i] = fit(w[i], 4));
  Fj(SX_NLG,
    row(&p, SX_NLW, 8, w);
    Fi(SX_NLW, q->lagw[j][i] = fit(w[i], 4)));
  Fi(SN_N, if (shapes[i].no) net_read(q->net + i, shapes + i, &p, q->mem + at[i]));
  for (j = 1; j < nw; j++) {
    const sz to = n * (sz) j;
    memcpy(q->mem + to, q->mem, n * sizeof *q->mem);
    Fi(SN_N,
      sx_net * m = q->net + i;
      if (!m->no) continue;
      m->a[j] = m->a[0] + to;  m->b[j] = m->b[0] + to);
  }
}

void sx_nets_free(sx_nets * q) { xfree(q->mem);  q->mem = NULL; }
#endif
#endif

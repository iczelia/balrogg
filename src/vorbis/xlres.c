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

#include "vorbis/xc.h"

#if defined(BLR_CM_AVX2)
#include <immintrin.h>
#define XL(n) n##_avx2
#elif defined(BLR_CM_SSE2)
#include <emmintrin.h>
#define XL(n) n##_sse2
#else
#define XL(n) n##_scalar
#endif
#if defined(BLR_CM_AVX2) || defined(BLR_CM_SSE2)
#define XL_VEC
#define LX(p) _mm_loadu_si128((const __m128i *) (const void *) (p))
#define SX(p, v) _mm_storeu_si128((__m128i *) (void *) (p), v)
#define LQ(p) _mm_loadl_epi64((const __m128i *) (const void *) (p))
#endif
#if defined(BLR_CM_AVX2)
#define LY(p) _mm256_loadu_si256((const __m256i *) (const void *) (p))
#define SY(p, v) _mm256_storeu_si256((__m256i *) (void *) (p), v)
#endif

#define XX_HIT   96
#define LIM11(x) CLAMP(x, -2047, 2047)
#define SGN(v)   ((u32) ((v) < 0) + 2 * (u32) ((v) > 0))

#if defined(XL_VEC)
static INLINE __m128i mrs(__m128i x, __m128i e) {
#if defined(BLR_CM_AVX2)
  return _mm_mulhrs_epi16(x, e);
#else
  const __m128i l = _mm_mullo_epi16(x, e),
                c = _mm_srli_epi16(_mm_and_si128(l, _mm_slli_epi16(l, 1)), 15),
                h = _mm_add_epi16(_mm_mulhi_epi16(x, e), c),
                t = _mm_add_epi16(l, _mm_set1_epi16(0x4000));
  return _mm_or_si128(_mm_slli_epi16(h, 1), _mm_srli_epi16(t, 15));
#endif
}
#endif

typedef struct {
#if defined(BLR_CM_AVX2)
  __m256i a, b, x;
#elif defined(BLR_CM_SSE2)
  __m128i a, b, c, d, x, y;
#else
  i16 x[48];
#endif
} xin;

static INLINE void inlow(xin * x, const int * v) {
#if defined(XL_VEC)
  const uint64_t
    p = (uint64_t) (u16) v[0] | (uint64_t) (u16) v[1] << 16 |
        (uint64_t) (u16) v[2] << 32 | (uint64_t) (u16) v[3] << 48,
    q = (uint64_t) (u16) v[4] | (uint64_t) (u16) v[5] << 16 |
        (uint64_t) (u16) v[6] << 32 | (uint64_t) (u16) v[7] << 48;
  const __m128i t = _mm_unpacklo_epi64(LQ(&p), LQ(&q));
#if defined(BLR_CM_AVX2)
  x->a = _mm256_blend_epi32(x->a, _mm256_castsi128_si256(t), 15);
#else
  x->a = t;
#endif
#else
  int i;
  Fi(8, x->x[i] = (i16) v[i]);
#endif
}

static INLINE void inrest(xin * x, const xrow * r, int j, int fl) {
#if defined(XL_VEC)
  const __m128i t = LX(r->cu + j - 6),
                f = _mm_min_epi16(_mm_subs_epi16(LQ(r->fx + j - 2),
                                  _mm_set1_epi16((short) (fl + 192))),
                                  _mm_set1_epi16(2047)),
                b = _mm_unpacklo_epi64(LQ(r->co + j - 2), f),
                c = _mm_unpacklo_epi64(LQ(r->rm + j - 2), LQ(r->pq + j - 2));
#if defined(BLR_CM_AVX2)
  x->a = _mm256_inserti128_si256(_mm256_castsi128_si256(t), t, 1);
  x->b = _mm256_inserti128_si256(_mm256_castsi128_si256(b), c, 1);
#else
  x->b = t;  x->c = b;  x->d = c;
#endif
#else
  int i;
  memcpy(x->x + 8, r->cu + j - 6, 8 * sizeof (i16));
  memcpy(x->x + 16, r->co + j - 2, 4 * sizeof (i16));
  Fi(4,
    x->x[20 + i] = (i16) CLAMP(r->fx[j - 2 + i] - (fl + 192), -32768, 2047));
  memcpy(x->x + 24, r->rm + j - 2, 4 * sizeof (i16));
  memcpy(x->x + 28, r->pq + j - 2, 4 * sizeof (i16));
#endif
}

static INLINE void inmore(xin * x, const i16 * v) {
#if defined(BLR_CM_AVX2)
  x->x = LY(v);
#elif defined(BLR_CM_SSE2)
  x->x = LX(v);  x->y = LX(v + 8);
#else
  memcpy(x->x + 32, v, 16 * sizeof *v);
#endif
}

static INLINE void insixth(xin * x, int v) {
#if defined(BLR_CM_AVX2)
  x->x = _mm256_insert_epi16(x->x, (short) v, 8);
#elif defined(BLR_CM_SSE2)
  x->y = _mm_insert_epi16(x->y, v, 0);
#else
  x->x[40] = (i16) v;
#endif
}

static INLINE void inlast(xin * x, int v) {
#if defined(BLR_CM_AVX2)
  x->x = _mm256_insert_epi16(x->x, (short) v, 0);
#elif defined(BLR_CM_SSE2)
  x->x = _mm_insert_epi16(x->x, v, 0);
#else
  x->x[32] = (i16) v;
#endif
}

#if defined(BLR_CM_AVX2)
#define MA(a, w) _mm256_madd_epi16(a, LY(w))
#elif defined(BLR_CM_SSE2)
#define MA(a, w) _mm_madd_epi16(a, LX(w))
#endif

static INLINE void dots(const xin * x, const int full, const i16 * w,
                        const i16 * u, const i16 * wx, const i16 * ux, int * s,
                        int * t) {
#if defined(BLR_CM_AVX2)
  __m256i y = _mm256_add_epi32(MA(x->a, w), MA(x->b, w + 16)),
          z = _mm256_add_epi32(MA(x->a, u), MA(x->b, u + 16));
  __m128i h;
  if (full) {
    y = _mm256_add_epi32(y, MA(x->x, wx));  z = _mm256_add_epi32(z, MA(x->x, ux));
  }
  y = _mm256_hadd_epi32(y, z);
  h = _mm_add_epi32(_mm256_castsi256_si128(y), _mm256_extracti128_si256(y, 1));
  h = _mm_srai_epi32(_mm_hadd_epi32(h, h), 14);
  *s = _mm_cvtsi128_si32(h);  *t = _mm_extract_epi32(h, 1);
#elif defined(BLR_CM_SSE2)
  __m128i y = _mm_add_epi32(_mm_add_epi32(MA(x->a, w), MA(x->b, w + 8)),
                            _mm_add_epi32(MA(x->c, w + 16), MA(x->d, w + 24))),
          z = _mm_add_epi32(_mm_add_epi32(MA(x->a, u), MA(x->b, u + 8)),
                            _mm_add_epi32(MA(x->c, u + 16), MA(x->d, u + 24)));
  if (full) {
    y = _mm_add_epi32(y, _mm_add_epi32(MA(x->x, wx), MA(x->y, wx + 8)));
    z = _mm_add_epi32(z, _mm_add_epi32(MA(x->x, ux), MA(x->y, ux + 8)));
  }
  y = _mm_add_epi32(_mm_unpacklo_epi32(y, z), _mm_unpackhi_epi32(y, z));
  y = _mm_srai_epi32(_mm_add_epi32(y, _mm_shuffle_epi32(y, 0x4E)), 14);
  *s = _mm_cvtsi128_si32(y);  *t = _mm_cvtsi128_si32(_mm_shuffle_epi32(y, 0x55));
#else
  u32 a = 0, b = 0;
  int i;
  Fi(32, a += (u32) (x->x[i] * w[i]);  b += (u32) (x->x[i] * u[i]));
  if (full)
    Fi(16, a += (u32) (x->x[32 + i] * wx[i]);  b += (u32) (x->x[32 + i] * ux[i]));
  *s = (i32) a >> 14;  *t = (i32) b >> 14;
#endif
}

static INLINE void learn(const xin * x, const int full, i16 * w, i16 * wx,
                         int e) {
#if defined(BLR_CM_AVX2)
  const __m256i k = _mm256_set1_epi16((short) e);
  SY(w, _mm256_adds_epi16(LY(w), _mm256_mulhrs_epi16(x->a, k)));
  SY(w + 16, _mm256_adds_epi16(LY(w + 16), _mm256_mulhrs_epi16(x->b, k)));
  if (full) SY(wx, _mm256_adds_epi16(LY(wx), _mm256_mulhrs_epi16(x->x, k)));
#elif defined(BLR_CM_SSE2)
  const __m128i k = _mm_set1_epi16((short) e);
  SX(w, _mm_adds_epi16(LX(w), mrs(x->a, k)));
  SX(w + 8, _mm_adds_epi16(LX(w + 8), mrs(x->b, k)));
  SX(w + 16, _mm_adds_epi16(LX(w + 16), mrs(x->c, k)));
  SX(w + 24, _mm_adds_epi16(LX(w + 24), mrs(x->d, k)));
  if (full) {
    SX(wx, _mm_adds_epi16(LX(wx), mrs(x->x, k)));
    SX(wx + 8, _mm_adds_epi16(LX(wx + 8), mrs(x->y, k)));
  }
#else
  int i;
  Fi(full ? 48 : 32,
    i16 * p = i < 32 ? w + i : wx + i - 32;
    const int v = *p + ((x->x[i] * e + 16384) >> 15);
    *p = (i16) CLAMP(v, -32768, 32767));
#endif
}

static INLINE int adj(const u16 * t, u16 * n) {
  const int k = *n;
  *n = (u16) (k + (k < XL_N * XL_STEP - 1));
  return t[k / XL_STEP];
}

static INLINE int lcode(vbx * m, const int enc, int bit, u32 p) {
  const u32 z = 65536 - p;
  if (enc) {
    rc_enc * e = m->e;
    const u32 s = (e->range >> 16) * z, k = 0u - (u32) bit;
    rc_addlow(e, s & k);
    e->range = s + ((e->range - 2 * s) & k);
    rc_norm(e);
    return bit;
  } else {
    rc_dec * d = m->d;
    u32 s, k;
    rc_dec_norm(d);
    s = (d->range >> 16) * z;  k = 0u - (u32) (d->code >= s);
    d->code -= s & k;
    d->range = s + ((d->range - 2 * s) & k);
    return (int) (k & 1);
  }
}

static INLINE u32 bump(u32 v, u32 k, u32 p0, u32 lim) {
  const u32 n = v & 255;
  int p;
  if (!n) v = p0;
  p = (int) (v >> 8);
  p += (((int) (k >> 8) - p + 256) >> 9) * (int) acm_rec[n] >> 7;
  return (u32) p << 8 | (n + (n < lim));
}

#define EACH5(M) M(0) M(1) M(2) M(3) M(4)
#define EACH8(M) EACH5(M) M(5) M(6) M(7)

static INLINE int lean(u32 v, int prior) {
  return prior + ((vbx_st[v >> 20] - prior) * vbx_cf[v & 255] >> 8);
}

static INLINE int lrbit(vbx * m, const int enc, const int full, int bit,
                        u32 * const * l, xin * x, int node, int prior, int fl,
                        u32 r0, u32 r1, u32 r2) {
  i16 * w = m->w + (sz) r0 * XC_LI, * u = m->w + (sz) r1 * XC_LI,
      * y = m->w3 + (sz) r2 * 48, * wx = m->wx + (sz) r0 * 16,
      * ux = m->wx + (sz) r1 * 16;
  u32 * c[XC_NC + 1], v[XC_NC + 1], i0, i1 = 0;
  int z = 0, zz;
  const u32 a1 = (r1 & 1023) * 4 + (u32) MIN(node, 3);
  int in[8], s, t, fs, q, tgt;
#define M(i) c[i] = l[i] + node;  v[i] = *c[i];  in[i] = lean(v[i], prior);
  EACH5(M)
#undef M
  in[5] = prior;  in[6] = 256;  in[7] = fl - 700;
  inlow(x, in);
  if (full) {
    c[5] = l[5] + node;  v[5] = *c[5];
    insixth(x, lean(v[5], prior));
  }
  dots(x, full, w, u, wx, ux, &s, &t);
  s = LIM11(s);  t = LIM11(t);
  if (full) {
    dots(x, 1, y, y, y + 32, y + 32, &z, &zz);
    z = LIM11(z);  fs = (s + t + z) * 85 >> 8;
  } else fs = (s + t) >> 1;
  q = XC_SQ(fs) + vbx_apm(m->ap[0], fs, r0 & (XC_AP0 - 1), &i0);
  if (full) q = (q + XC_SQ(fs) + vbx_apm(m->ap[1], fs, a1, &i1)) >> 2;
  else q >>= 1;
  bit = lcode(m, enc, bit, (u32) CLAMP(q, 32, 65504));
  tgt = bit ? 65535 : 0;
  learn(x, full, w, wx, (tgt - XC_SQ(s)) * adj(m->rr, m->wn + r0) >> 7);
  learn(x, full, u, ux, (tgt - XC_SQ(t)) * adj(m->rr, m->wn + r1) >> 7);
  vbx_apu(m->ap[0], i0, tgt);
  if (full) {
    learn(x, 1, y, y + 32, (tgt - XC_SQ(z)) * adj(m->rr, m->w3n + r2) >> 7);
    vbx_apu(m->ap[1], i1, tgt);
  }
  { const u32 k = 0u - (u32) bit, p0 = (u32) XC_SQ(prior) << 16;
#define M(i) *c[i] = bump(v[i], k, p0, XC_CLIM);
    EACH5(M)
#undef M
    if (full) *c[5] = bump(v[5], k, p0, XC_CLIM); }
  return bit;
}

static INLINE void sdots(const i16 * x, const int full, const i16 * w, int * s) {
#if defined(BLR_CM_AVX2)
  __m256i y = MA(LY(x), w);
  __m128i h;
  if (full) y = _mm256_add_epi32(y, MA(LY(x + 16), w + 16));
  h = _mm_add_epi32(_mm256_castsi256_si128(y), _mm256_extracti128_si256(y, 1));
  h = _mm_add_epi32(h, _mm_shuffle_epi32(h, 0x4E));
  h = _mm_add_epi32(h, _mm_shuffle_epi32(h, 0xB1));
  *s = _mm_cvtsi128_si32(h) >> 14;
#elif defined(BLR_CM_SSE2)
  __m128i h = _mm_add_epi32(MA(LX(x), w), MA(LX(x + 8), w + 8));
  if (full)
    h = _mm_add_epi32(h, _mm_add_epi32(MA(LX(x + 16), w + 16),
                                       MA(LX(x + 24), w + 24)));
  h = _mm_add_epi32(h, _mm_shuffle_epi32(h, 0x4E));
  h = _mm_add_epi32(h, _mm_shuffle_epi32(h, 0xB1));
  *s = _mm_cvtsi128_si32(h) >> 14;
#else
  u32 h = 0;
  int i;
  Fi(full ? 32 : 16, h += (u32) (x[i] * w[i]));
  *s = (i32) h >> 14;
#endif
}

static INLINE void slearn(const i16 * x, const int full, i16 * w, int e) {
  int i;
#if defined(BLR_CM_AVX2)
  const __m256i k = _mm256_set1_epi16((short) e);
  Fi(full ? 2 : 1,
    SY(w + 16 * i, _mm256_adds_epi16(LY(w + 16 * i),
                                     _mm256_mulhrs_epi16(LY(x + 16 * i), k))));
#elif defined(BLR_CM_SSE2)
  const __m128i k = _mm_set1_epi16((short) e);
  Fi(full ? 4 : 2,
    SX(w + 8 * i, _mm_adds_epi16(LX(w + 8 * i), mrs(LX(x + 8 * i), k))));
#else
  Fi(full ? 32 : 16,
    const int v = w[i] + ((x[i] * e + 16384) >> 15);
    w[i] = (i16) CLAMP(v, -32768, 32767));
#endif
}

static INLINE int lsbit(vbx * m, const int enc, const int full, int bit,
                        int prior, const u32 * cx, u32 sel, u32 sel2, u32 acx,
                        i16 * x) {
  i16 * w = m->ws + (sz) sel * 32, * u = m->ws + (sz) sel2 * 32;
  const int nc = full ? XL_SNF : XL_SNC;
  u32 * c[XL_SNF], v[XL_SNF], i0 = 0;
  int s, t = 0, p, i;
  Fi(nc,
    int n;
    c[i] = m->sg[i] + (cx[i] >> m->gs);
    v[i] = *c[i];  n = (int) (v[i] & 255);
    x[i < XL_SNC ? i : 11 + i] =
      (i16) (prior + ((vbx_st[v[i] >> 20] - prior) * MIN(n, 8) >> 3)));
  x[5] = (i16) prior;
  sdots(x, full, w, &s);  s = LIM11(s);
  if (full && sel2 != sel) {
    int fs;
    sdots(x, full, u, &t);  t = LIM11(t);
    fs = (s + t) >> 1;
    p = (XC_SQ(fs) + vbx_apm(m->sa, fs, acx, &i0)) >> 1;
    bit = lcode(m, enc, bit, (u32) CLAMP(p, 32, 65504));
    slearn(x, full, u,
           ((bit << 16) - XC_SQ(t)) * adj(m->rs, m->wsn + sel2) >> XL_SSH);
    vbx_apu(m->sa, i0, bit ? 65535 : 0);
  } else bit = lcode(m, enc, bit, (u32) XC_SQ(s));
  slearn(x, full, w,
         ((bit << 16) - XC_SQ(s)) * adj(m->rs, m->wsn + sel) >> XL_SSH);
  { const u32 k = 0u - (u32) bit, p0 = (u32) XC_SQ(prior) << 16;
    Fi(nc, *c[i] = bump(v[i], k, p0, XC_CLIM)); }
  return bit;
}

static INLINE int rnk(int64_t want, const xbook * B) {
  const int64_t w = CLAMP(want, -(1 << 30), 1 << 30);
  return (int) ((w * (int64_t) B->rdel + ((int64_t) 1 << 31)) >> 32);
}

#define SDQ(v) ((u32) (CLAMP(rnk(v, B), -4, 4) + 4))

#define XL_H(a, k) (((a) * (k)) >> m->ts << 4)

static INLINE int ldigit(vbx * m, const int enc, const int full,
                         const xbook * B, const i16 * rc, xpart * g, xrow * r,
                         int j, int rem, int target) {
  const int bin = j - XC_PAD, pz = rc[1], fl = XC_FLV(r->flo[bin]);
  const i32 e0 = r->acc[j];
  const u32 l0 = XC_LV(r->cu[j]) | (u32) (e0 < 0) << 5,
            lp = XC_LV(r->co[j + r->oj]), la = XC_LV(r->cu[j - 1]),
            qp = XC_LV(MAX(r->cu[j], r->pq[j])), b = r->base;
  const u32 r1 = XL_NS + r->cb * 2048;
  int rf = m->kn != 0, dv = 0, nz, neg = 0, dr = 0, dt = 0, dq = 0, hq = XC_NOHQ,
      sq = 15, rk, hot;
  i32 kv = 0;
  int64_t want = 0, wt = 0, giv = 0;
  u32 * l[XC_NC + 1], a4, r3 = 0;
  xin x;
  if (rf) {
    kv = r->kz * XK_ONE;  want = (int64_t) kv - e0;  dr = rnk(want, B);
    hq = m->hr * 3 >> 6;
  }
  if (full && r->pc) {
    const int gl = r->gl[bin];
    wt = (int64_t) r->pc[bin] - e0;  dt = rnk(wt, B);
    if (gl >= 0) {
      sq = (gl - B->ld + 224) >> 6;  sq = CLAMP(sq, 0, 7);
      giv = vbx_iv[MIN(MAX(gl, B->ld - XC_GFL), XC_GLN - 1)];
    }
    if (!rf) { want = wt;  dr = dt;  hq = 16 + sq; }
  }
  if (r->xa) {
    const int hx = m->hx[r->c];
    dq = rnk((int64_t) r->xa[j] - e0, B);
    if (hx >= XX_HIT && (!m->kn || hx >= m->hr)) {
      rf = 2;  kv = r->xa[j];  want = (int64_t) kv - e0;  dr = dq;
      hq = hx * 3 >> 6;  r->kz = kv / XK_ONE;
    }
  }
  rk = CLAMP(dr, -15, 15);  hot = rf && hq >= XC_HQSEL;
  a4 = (u32) (rk + 16) | (u32) hq << 5;
  if (full && giv && !hot) {
    const int ex = r->po ? rnk((int64_t) r->ao[j] - r->po[bin], B) : 0;
    a4 = (u32) (CLAMP(dt, -15, 15) + 16) | (u32) (16 + sq) << 5 |
         (u32) (CLAMP(ex, -2, 2) + 2) << 10;
  }
  l[0] = m->t[0] + XL_H(b + (lp | la << 6), 0x9E3779B1u);
  l[1] = m->t[1] + XL_H(b + ((u32) bin | l0 << 13), 0xD6E8FEB9u);
  l[2] = m->t[2] + XL_H(b + (l0 | lp << 6 | XK_LV(r->rm[j]) << 11), 0xA9C5D3B5u);
  l[3] = m->t[3] +
         XL_H(b + (blr_ilog((u32) rem) | (u32) MIN(g->nzp, 7) << 5 |
                   XC_LV(g->mxp + XC_Z0) << 8), 0xC2B2AE35u);
  l[4] = m->t[4] + XL_H(b + a4, 0x85EBCA77u);
  PREFETCH(l[0]);  PREFETCH(l[1]);  PREFETCH(l[2]);  PREFETCH(l[3]);
  PREFETCH(l[4]);
  inrest(&x, r, j, fl);
  if (full) {
    i16 v[16];
    v[0] = 0;  v[1] = r->pl[j - 1];  v[2] = r->pl[j];  v[3] = r->pl[j + 1];
    v[4] = (i16) (r->pc ? vbx_lvl(wt) + XC_Z0 : XC_Z0);  v[5] = r->plo[j];
    v[6] = (i16) (rf ? vbx_lvl(want) + XC_Z0 : XC_Z0);
    v[7] = (i16) (rf ? vbx_lvl(kv) + XC_Z0 : XC_Z0);
    memset(v + 8, 0, 8 * sizeof *v);
    { const i16 * cu = r->cu + j, * co = r->co + j, * pq = r->pq + j;
      const int s1 = 3 * cu[-1] + 2 * cu[-2] + 2 * co[0] + co[-1] + co[1] + 9 * 192,
                s2 = 2 * pq[0] + pq[-1] + pq[1] +
                     2 * MAX(r->fx[j] - fl - 192, -192) + 6 * 192;
      const u32 q1 = (u32) MIN(s1 / 144, 63), q2 = (u32) MIN(s2 / 192, 31);
      l[5] = m->t[5] + XL_H(b + (q1 | q2 << 6), 0x1B56C4E9u);
      PREFETCH(l[5]);
      r3 = (q1 >> 1) + 32 * r->cb; }
    inmore(&x, v);
  }
  if (rc[0] & XF_Z) {
    if (full && giv) {
      const int pq = XC_SQ(vbx_z(B->del - 2 * wt, giv)) -
                     XC_SQ(vbx_z(-B->del - 2 * wt, giv));
      inlast(&x, vbx_st[CLAMP(65536 - pq, 0, 65535) >> 4]);
    }
    nz = lrbit(m, enc, full, target != 0, l, &x, 0, pz, fl,
               r->cb * 2048 + (B->id & 15) * 64 + ((u32) bin >> 3 & 63),
               hot ? 2 * XL_NS + r->cb * 512 +
                     (u32) (hq - XC_HQSEL) * 32 + (u32) (rk < 0) * 16 + (u32) MIN(ABS(rk), 15)
                   : r1 + (u32) ((pz + 2048) >> 7) * 32 + qp, r3);
  } else nz = (rc[0] & XF_NZ) != 0;
  if (nz) {
    const i16 * pm;
    int mag, i, t;
    if (rc[0] & XF_S) {
      const int sk = vbx_lvl(want);
      const u32 so = r->ot ? SGN(r->so[j + r->oj]) | SGN(r->so[j + r->oj - 1]) << 2
                           : 0,
                tq = (u32) (CLAMP(dr, -7, 7) + 8),
                sel = (u32) ((hq > 3) + 2 * (hq > 8)) * 16 + 64 * SGN(e0) +
                      192 * (so & 3) + 576 * r->cb + tq;
      u32 cx[XL_SNF], sel2 = sel, acx = 0;
      i16 v[32];
      cx[0] = (b + l0 + (1u << 28)) * 0x9E3779B1u;
      cx[1] = (r->cb + ((r->sh & 4095) << 1 | so << 13) + (2u << 28)) * 0xD6E8FEB9u;
      cx[2] = (r->cb + (r->nz << 1) + (3u << 28)) * 0xA9C5D3B5u;
      cx[3] = rf ? (r->cb + ((r->ag & 255) << 1 | SGN(kv) << 9 | (u32) hq << 11) +
                    (4u << 28)) * 0xC2B2AE35u
                 : (b + (r->sh & 15) + (5u << 28)) * 0xC2B2AE35u;
      cx[4] = (b + (tq | (u32) hq << 4 | SGN(want) << 8) + (6u << 28)) * 0x85EBCA77u;
      v[6] = (i16) (want < 0 ? -sk : sk);  v[7] = r->so[j];
      memcpy(v + 8, r->sc + j - 6, 8 * sizeof *v);
      if (full) {
        const i32 * ac = r->acc + j;
        const int sl = vbx_lvl(wt);
        const u32 d1 = SDQ(ac[-1]), d2 = SDQ(ac[-2]), d3 = SDQ(ac[-3]),
                  d4 = SDQ(ac[-4]);
        cx[5] = (b + (d1 | d2 << 4 | d3 << 8 | d4 << 12) + (7u << 28)) * 0xB5297A4Du;
        cx[6] = (b + (r->ot ? SDQ(r->ao[j + r->oj]) + 1 : 0) + (d1 << 4) +
                 (8u << 28)) * 0x68E31DA5u;
        cx[7] = (r->cb * 2 + (u32) g->bf + ((u32) bin << 2 | SGN(r->s1[j]) << 15 |
                 SGN(r->s2[j]) << 17) + (9u << 28)) * 0x1B56C4E9u;
        cx[8] = (b + (l0 | d1 << 8 | SDQ(ac[1]) << 12) + (10u << 28)) * 0x9E3779B1u;
        cx[9] = (r->cb + ((r->sh & 0xFFFF) << 1) + (11u << 28)) * 0xD6E8FEB9u;
        if (giv) {
          const u32 y = SGN(wt) | (u32) MIN(ABS(dt), 7) << 2 | (u32) sq << 5,
                    qf = (u32) (CLAMP(rnk(4 * wt, B), -15, 15) + 16),
                    gq = r->gg[bin],
                    pn = (u32) XC_SQ(vbx_z(-B->del - 2 * wt, giv)),
                    pp = 65536 - (u32) XC_SQ(vbx_z(B->del - 2 * wt, giv));
          cx[9] = (r->cb + (y << 1) + (12u << 28)) * 0xD6E8FEB9u;
          if (!hot) cx[4] = (b + y + (13u << 28)) * 0x85EBCA77u;
          sel2 = XC_SG2 + qf + 32 * gq;  acx = qf + 32 * gq + 320 * r->cb;
          v[21] = vbx_st[(u32) (((uint64_t) pn << 12) / (pn + pp + 1))];
        } else v[21] = 0;
        v[22] = (i16) (wt < 0 ? -sl : sl);  v[23] = r->so[j - 1];
        v[24] = r->ps[j - 1];  v[25] = r->ps[j + 1];  v[26] = r->pso[j];
        v[27] = 256;  v[28] = r->s1[j];  v[29] = r->s2[j];
        v[30] = r->s1[j - 1];  v[31] = r->s1[j + 1];
      }
      neg = lsbit(m, enc, full, target < 0, rc[2], cx, sel, sel2, acx, v);
    } else neg = (rc[0] & XF_NEG) != 0;
    pm = rc + 3 + (neg ? B->mm : 0) - 1;  t = neg ? -1 : 1;
    for (mag = 1; mag < (int) B->mm && pm[mag] != XP_END; mag++) {
      const int q = pm[mag];
      if (q == XP_YES) continue;
      i = mag - 1;
      if (full && giv) {
        const int64_t d2 = 2 * wt, lo = (2 * mag - 1) * B->del,
                      hi = (2 * mag + 1) * B->del;
        const int ta = neg ? XC_SQ(vbx_z(-hi - d2, giv))
                           : 65536 - XC_SQ(vbx_z(hi - d2, giv)),
                  te = neg ? XC_SQ(vbx_z(-lo - d2, giv))
                           : 65536 - XC_SQ(vbx_z(lo - d2, giv));
        const u32 p = te > 0 ? (u32) (((uint64_t) ta << 12) / (u32) te) : 2048;
        inlast(&x, vbx_st[MIN(p, 4095)]);
      }
      if (!lrbit(m, enc, full, ABS(target) > mag, l, &x, 1 + MIN(i, 14), q, fl,
                 r->cb * 2048 + 1024 + (B->id & 31) * 32 + (u32) MIN(i, 15) * 2 +
                 (u32) neg,
                 hot ? 2 * XL_NS + r->cb * 512 + 256 +
                       (u32) (hq - XC_HQSEL) * 32 + (u32) MIN(i, 3) * 8 +
                       (u32) CLAMP(rk * t - mag + 4, 0, 7)
                     : r1 + 1024 + (u32) ((q + 2048) >> 7) * 32 + qp,
                 r3 + 64 * (u32) MIN(mag, 3))) break;
    }
    dv = neg ? -mag : mag;
  }
  if (rf == 1) {
    const int h = ((dv == dr ? 255 : 0) - m->hr) / 8;
    m->hr += dv | dr ? h : 0;
  }
  if (r->xa && (dv || dq))
    m->hx[r->c] += ((dv == dq ? 255 : 0) - m->hx[r->c]) / 8;
  return dv;
}

static INLINE void lrows(vbx * m, const xpart * g, const xbook * B, xrow * r) {
  int i;
  Fi(g->nch,
    const int c = g->chs[i], nch = g->nch, bf = g->bf,
              o = nch > 1 ? g->chs[i ? i - 1 : 1] : m->oc[c];
    xrow * q = r + i;
    q->c = c;  q->cu = m->cu[c];  q->sc = m->sc[c];  q->acc = m->acc[c];
    q->q8 = m->q8[c];  q->fx = m->fx[bf][c];  q->rm = m->rm[c];
    q->pq = m->pq[bf][c];  q->flo = m->f[m->ci].flo[c];  q->kb = m->kx[c];
    q->co = o >= 0 ? m->cu[o] : m->nul;  q->so = o >= 0 ? m->sc[o] : m->nul;
    q->ao = o >= 0 ? m->acc[o] : NULL;
    q->ot = o >= 0;  q->oj = nch > 1 && !i ? -1 : 0;  q->cb = c > 0;
    q->xa = g->xr[c] >= 0 ? m->acc[g->xr[c]] : NULL;
    q->pc = m->pcok ? m->pc[c] : NULL;
    q->po = m->pcok && o >= 0 && !q->oj ? m->pc[o] : NULL;
    q->pl = m->pl[c];  q->plo = o >= 0 ? m->pl[o] : m->nul;
    q->ps = m->ps[c];  q->pso = o >= 0 ? m->ps[o] : m->nul;
    q->s1 = m->s1[bf][c];  q->s2 = m->s2[bf][c];
    q->gl = m->gl[c];  q->gg = m->gg[c];
    q->base = vbx_mx(((u32) g->book * 2 + q->cb) * 8 + (u32) g->pass);
    q->sh = m->sr[c].sh;  q->ag = m->sr[c].ag;  q->nz = m->sr[c].nz);
}

static INLINE void lpart(vbx * m, const int enc, const int full,
                         const vb_book * b, xpart * g, u32 * sym,
                         u32 cnt, u32 p0, u32 step, u32 adv) {
  const xbook * B = b->xc;
  const u32 nch = (u32) g->nch, dim = B->dim, nv = b->nv, fwd = nch > 1 ? 1 : step;
  xrow * const r = m->rw;
  u32 i, k;
  lrows(m, g, B, r);
  Fi(cnt,
    const u32 at = p0 + i * adv;
    u32 bin = nch > 1 ? at / nch : at, ci = at - bin * nch, pre = 0, pw = 1,
        e = sym[i], x;
    const i16 * known = b->dig ? b->dig + (sz) e * dim : NULL;
    Fk(dim,
      const i16 * rc = B->rec + (B->pw[0] ? (sz) (B->roff[k] + pre) * B->rs : 0);
      xrow * q = r + ci;
      const int j = (int) MIN(bin, XC_BIN - 1) + XC_PAD;
      int dv, target = 0;
      if (enc) {
        if (known) target = known[k];
        else {
          const u32 nx = (u32) ((uint64_t) e * b->divmul >> b->divshift);
          target = (int) b->mult[e - nx * nv] - (int) b->off;  e = nx;
        }
      }
      q->kz = q->kb[j];
      dv = rc[0] & XF_FIX ? rc[1]
         : ldigit(m, enc, full, B, rc, g, q, j, g->psz - g->posp - (int) k, target);
      x = (u32) (dv + (int) b->off) < b->base ? b->inv[dv + (int) b->off]
                                              : (u32) -1;
      FATAL_IF_HOT(x >= nv)
        ("vorbis: decoded digit %d is not a multiplicand", dv);
      pre += x * pw;  pw *= nv;
      { i32 v = q->acc[j];
        int lv = q->cu[j] - XC_Z0, kv;
        if (dv) {
          int64_t t = v + (int64_t) dv * B->del;
          t = CLAMP(t, -0x3FFFFFFF, 0x3FFFFFFF);  v = (i32) t;
          q->acc[j] = v;  lv = vbx_lvl(v);
          q->cu[j] = (i16) (lv + XC_Z0);  q->sc[j] = (i16) (v < 0 ? -lv : lv);
          v /= XK_ONE;  q->q8[j] = (i8) CLAMP(v, -127, 127);
          v = (i32) t;  g->nzp++;
        }
        g->mxp = MAX(g->mxp, lv);  kv = q->kz;
        q->sh = q->sh << 2 | SGN(v);
        q->ag = q->ag << 2 | (v && kv ? 1u + ((v ^ kv) < 0) : 0);
        q->nz = v ? (q->nz << 1 | (v < 0)) & 511 : q->nz; }
      if (++ci == nch) { ci = 0;  bin += fwd; });
    g->posp += (int) dim;
    sym[i] = pre);
  Fi((u32) nch,
    const int c = g->chs[i];
    m->sn[c].sh = r[i].sh;  m->sn[c].ag = r[i].ag;  m->sn[c].nz = r[i].nz);
}

static HOT void XL(part)(vbx * m, const vb_book * b, xpart * g, u32 * sym,
                         u32 cnt, u32 p0, u32 step, u32 adv) {
  if (m->full) {
    if (m->e) lpart(m, 1, 1, b, g, sym, cnt, p0, step, adv);
    else lpart(m, 0, 1, b, g, sym, cnt, p0, step, adv);
  } else if (m->e) lpart(m, 1, 0, b, g, sym, cnt, p0, step, adv);
  else lpart(m, 0, 0, b, g, sym, cnt, p0, step, adv);
}

static INLINE int osbit(vbx * m, const int enc, int bit, u32 * const * c,
                        int prior, const i16 * num, u32 r0, u32 r1, u32 ra) {
  i16 * w = m->ow + (sz) (r0 & (XC_OSEL - 1)) * 16,
      * u = m->ow + (sz) (XC_OSEL + (r1 & (XC_OSEL - 1))) * 16;
  i16 x[16];
  u32 v[XL_ONC], i0;
  int s, t, fs, q, tgt;
#define M(i) v[i] = *c[i];                                                     \
             x[i] = (i16) (vbx_st[v[i] >> 20] * (int) MIN(v[i] & 255, 2) >> 1);
  EACH8(M)
#undef M
  x[8] = (i16) prior;  x[9] = 256;
  memcpy(x + 10, num, XL_ONV * sizeof *x);
#if defined(XL_VEC)
  { const __m128i a = LX(x), b = LX(x + 8);
    __m128i y = _mm_add_epi32(_mm_madd_epi16(a, LX(w)),
                              _mm_madd_epi16(b, LX(w + 8))),
            z = _mm_add_epi32(_mm_madd_epi16(a, LX(u)),
                              _mm_madd_epi16(b, LX(u + 8)));
    y = _mm_add_epi32(_mm_unpacklo_epi32(y, z), _mm_unpackhi_epi32(y, z));
    y = _mm_srai_epi32(_mm_add_epi32(y, _mm_shuffle_epi32(y, 0x4E)), 14);
    s = _mm_cvtsi128_si32(y);  t = _mm_cvtsi128_si32(_mm_shuffle_epi32(y, 0x55));
#else
  { u32 a = 0, b = 0;
    int i;
    Fi(16, a += (u32) (x[i] * w[i]);  b += (u32) (x[i] * u[i]));
    s = (i32) a >> 14;  t = (i32) b >> 14;
#endif
    s = LIM11(s);  t = LIM11(t);  fs = (s + t) >> 1;
    q = (XC_SQ(fs) + vbx_apm(m->oa, fs, ra & (XC_OSEL - 1), &i0)) >> 1;
    bit = lcode(m, enc, bit, (u32) CLAMP(q, 32, 65504));
    tgt = bit ? 65535 : 0;
    s = (tgt - XC_SQ(s)) * XO_RATE >> 7;  t = (tgt - XC_SQ(t)) * XO_RATE >> 7;
#if defined(XL_VEC)
    { const __m128i k = _mm_set1_epi16((short) s), h = _mm_set1_epi16((short) t);
      SX(w, _mm_adds_epi16(LX(w), mrs(a, k)));
      SX(w + 8, _mm_adds_epi16(LX(w + 8), mrs(b, k)));
      SX(u, _mm_adds_epi16(LX(u), mrs(a, h)));
      SX(u + 8, _mm_adds_epi16(LX(u + 8), mrs(b, h))); }
#else
    Fi(16,
      const int a1 = w[i] + ((x[i] * s + 16384) >> 15),
                b1 = u[i] + ((x[i] * t + 16384) >> 15);
      w[i] = (i16) CLAMP(a1, -32768, 32767);
      u[i] = (i16) CLAMP(b1, -32768, 32767));
#endif
  }
  vbx_apu(m->oa, i0, tgt);
  { const u32 k = 0u - (u32) bit, p0 = (u32) XC_SQ(prior) << 16;
#define M(i) *c[i] = bump(v[i], k, p0, XC_OLIM);
    EACH8(M) }
#undef M
  return bit;
}

static INLINE u32 lsym(vbx * m, const int enc, u32 val, u32 n, const xask * a) {
  u32 lo = 0, hi = n, node = 1, * c[XL_ONC], * l[XL_ONC];
  const i16 * o[XL_ONV];
  int i, d = 0;
  Fi(XL_ONC,
    l[i] = m->ot[i] + (a->h[i] >> m->os << 4);
    PREFETCH(l[i]));
  Fi(XL_ONV,
    const int v = a->v[i];
    o[i] = v < 0 ? m->nul + XL_OLH : vbx_ol + XL_OLH + MIN(v, XL_OLH - 1));
  while (hi - lo > 1) {
    const u32 mid = (lo + hi + 1) / 2, dd = (u32) MIN(d, 15), k = node & 15;
    const int pr = a->pr ? a->pr[node] : 0, at = (int) MIN(mid, XL_OLH - 1);
    i16 num[XL_ONV];
    int bit;
    d++;
    if (pr >= XP_YES) {
      bit = pr == XP_YES;
      if (bit) lo = mid;
      else hi = mid;
      node = node * 2 + (u32) bit;
      continue;
    }
    if (node >= 16) {
      Fi(XL_ONC,
        c[i] = m->ot[i] +
               ((a->h[i] + (node >> 4) * 0x9E3779B1u) >> m->os << 4) + k);
    } else { Fi(XL_ONC, c[i] = l[i] + k); }
    Fi(XL_ONV, num[i] = o[i][-at]);
    bit = osbit(m, enc, val >= mid, c, pr, num,
                a->node ? a->r0 + k : a->r0 + dd * 2,
                a->node ? a->r1 + k : a->r1 + dd * 4,
                a->ra + (a->node ? k : dd));
    lo = bit ? mid : lo;  hi = bit ? hi : mid;
    node = node * 2 + (u32) bit;
  }
  return lo;
}

static HOT int XL(flag)(vbx * m, int bit, u32 node, const xask * a) {
  const i16 none[XL_ONV] = { 0 };
  u32 * c[XL_ONC];
  int i;
  Fi(XL_ONC,
    c[i] = m->ot[i] + ((a->h[i] + (node >> 4) * 0x9E3779B1u) >> m->os << 4) +
           (node & 15));
  return m->e ? osbit(m, 1, bit, c, 0, none, a->r0, a->r1, a->ra)
              : osbit(m, 0, bit, c, 0, none, a->r0, a->r1, a->ra);
}

static HOT u32 XL(sym)(vbx * m, u32 val, u32 n, const xask * a) {
  return m->e ? lsym(m, 1, val, n, a) : lsym(m, 0, val, n, a);
}

static INLINE int apart(const u8 * a, const u8 * b, int n) {
  int i, s = 0;
#if defined(BLR_CM_AVX2)
  __m256i t = _mm256_setzero_si256();
  __m128i h;
  for (i = 0; i < n; i += 32)
    t = _mm256_add_epi32(t, _mm256_sad_epu8(LY(a + i), LY(b + i)));
  h = _mm_add_epi32(_mm256_castsi256_si128(t), _mm256_extracti128_si256(t, 1));
  s = _mm_cvtsi128_si32(_mm_add_epi32(h, _mm_unpackhi_epi64(h, h)));
#elif defined(BLR_CM_SSE2)
  __m128i t = _mm_setzero_si128();
  for (i = 0; i < n; i += 16)
    t = _mm_add_epi32(t, _mm_sad_epu8(LX(a + i), LX(b + i)));
  s = _mm_cvtsi128_si32(_mm_add_epi32(t, _mm_unpackhi_epi64(t, t)));
#else
  Fi(n, s += ABS((int) a[i] - (int) b[i]));
#endif
  return s;
}

static INLINE void rough(const u8 * t, const u8 * q, u16 * o) {
#if defined(BLR_CM_AVX2)
  const __m256i k = _mm256_broadcastq_epi64(LQ(q));
  __m256i a = _mm256_sad_epu8(LY(t), k), b = _mm256_sad_epu8(LY(t + 32), k),
          c = _mm256_sad_epu8(LY(t + 64), k), d = _mm256_sad_epu8(LY(t + 96), k);
  a = _mm256_or_si256(a, _mm256_slli_epi64(b, 32));
  c = _mm256_or_si256(c, _mm256_slli_epi64(d, 32));
  SY(o, _mm256_or_si256(a, _mm256_slli_epi64(c, 16)));
#elif defined(BLR_CM_SSE2)
  const __m128i k = _mm_unpacklo_epi64(LQ(q), LQ(q));
  int i;
  Fi(2,
    __m128i a = _mm_sad_epu8(LX(t + 16 * i), k),
            b = _mm_sad_epu8(LX(t + 32 + 16 * i), k),
            c = _mm_sad_epu8(LX(t + 64 + 16 * i), k),
            d = _mm_sad_epu8(LX(t + 96 + 16 * i), k);
    a = _mm_or_si128(a, _mm_slli_epi64(b, 32));
    c = _mm_or_si128(c, _mm_slli_epi64(d, 32));
    SX(o + 8 * i, _mm_or_si128(a, _mm_slli_epi64(c, 16))));
#else
  int i, j;
  Fi(16,
    int s = 0;
    Fj(8, s += ABS((int) t[8 * i + j] - (int) q[j]));
    o[(i & 3) * 4 + ((i >> 2 & 1) << 1 | i >> 3)] = (u16) s);
#endif
}

static INLINE u32 under(const u16 * a, const u16 * b, int lim) {
#if defined(BLR_CM_AVX2)
  const __m256i v = _mm256_adds_epu16(LY(a), LY(b)),
                t = _mm256_cmpgt_epi16(_mm256_set1_epi16((short) lim), v);
  const __m128i r = _mm_packs_epi16(_mm256_castsi256_si128(t),
                                    _mm256_extracti128_si256(t, 1));
  return (u32) _mm_movemask_epi8(r);
#elif defined(BLR_CM_SSE2)
  const __m128i k = _mm_set1_epi16((short) lim);
  return (u32) _mm_movemask_epi8(_mm_packs_epi16(
    _mm_cmpgt_epi16(k, _mm_adds_epu16(LX(a), LX(b))),
    _mm_cmpgt_epi16(k, _mm_adds_epu16(LX(a + 8), LX(b + 8)))));
#else
  u32 r = 0;
  int i;
  Fi(16, r |= (u32) (a[i] + b[i] < lim) << i);
  return r;
#endif
}

static INLINE void keep(xhits * h, int K, int d, int at) {
  int j;
  if (h->n == K && d >= h->d[K - 1]) return;
  h->n += h->n < K;
  for (j = h->n - 1; j > 0 && h->d[j - 1] > d; j--) {
    h->d[j] = h->d[j - 1];  h->at[j] = h->at[j - 1];
  }
  h->d[j] = d;  h->at[j] = at;
}

static HOT void XL(find)(vbx * m, const xpast * s, int both, int first, int K,
                         xhits * h) {
  static const u8 POS[16] = { 0, 8, 4, 12, 1, 9, 5, 13, 2, 10, 6, 14, 3, 11, 7,
                              15 };
  const int len = both ? 2 * XK_SG : XK_SG, top = s->hi, low = s->lo;
  int b, lim = 32767;
  h->n = 0;
  if (first >= 0)
    keep(h, K, apart(m->ksg, m->sig + (sz) first * 2 * XK_SG, len), first);
  for (b = (top - 1) >> 4; top > low && b >= low >> 4; b--) {
    const int r = (b & (XK_HMAX / 16 - 1)) * 16;
    u16 * f = m->lf + r, c[16];
    u32 z;
    if (!both || b < m->lfb) rough(s->fc + 8 * r, m->kcs, f);
    if (both) rough(s->cc + 8 * r, m->kcs + 8, c);
    else memset(c, 0, sizeof c);
    for (z = under(f, c, lim); z; z &= z - 1) {
      const int t = POS[blr_ilog(z & (0u - z)) - 1], e = b * 16 + t;
      const int at = s->id[r + t];
      if (e < low || e >= top || at == first) continue;
      keep(h, K, apart(m->ksg, m->sig + (sz) at * 2 * XK_SG, len), at);
      if (h->n == K) lim = (h->d[K - 1] + 7 + XL_SLK) >> 3;
    }
    if (h->n == K && !h->d[K - 1]) { b--;  break; }
  }
  if (!both) m->lfb = b + 1;
}

static HOT void XL(past)(const i16 * sc, const u8 * flo, i16 * fa, i16 * fx,
                         int n) {
  int j = 0;
#if defined(XL_VEC)
  const __m128i z = _mm_setzero_si128(), k = _mm_set1_epi16(93),
                o = _mm_set1_epi16(128);
  for (; j + 8 <= n; j += 8) {
    const __m128i s = LX(sc + j), g = _mm_srai_epi16(s, 15),
                  a = _mm_sub_epi16(_mm_xor_si128(s, g), g),
                  f = _mm_srli_epi16(_mm_mullo_epi16(
                        _mm_unpacklo_epi8(LQ(flo + j), z), k), 4),
                  l = _mm_slli_epi16(_mm_add_epi16(_mm_add_epi16(a, f),
                        _mm_and_si128(o, _mm_cmpgt_epi16(a, z))), 3);
    __m128i p = LX(fa + j);
    p = _mm_add_epi16(p, _mm_srai_epi16(_mm_sub_epi16(l, p), 3));
    SX(fa + j, p);  SX(fx + j, _mm_srai_epi16(p, 3));
  }
#endif
  for (; j < n; j++) {
    const int x = ABS(sc[j]), l = (x + (x ? 128 : 0) + XC_FLV(flo[j])) * 8;
    fa[j] = (i16) (fa[j] + ((l - fa[j]) >> 3));
    fx[j] = (i16) (fa[j] >> 3);
  }
}

static HOT int XL(like)(const i8 * a, const i8 * b, int n) {
  int i = 0, same = 0, off = 0;
#if defined(XL_VEC)
  const __m128i z = _mm_setzero_si128(), one = _mm_set1_epi8(1);
  __m128i u = z, v = z;
  for (; i + 8 <= n; i += 8) {
    const __m128i x = LQ(a + i), y = LQ(b + i),
                  e = _mm_cmpeq_epi8(x, y), k = _mm_cmpeq_epi8(x, z);
    u = _mm_add_epi32(u, _mm_sad_epu8(_mm_and_si128(_mm_andnot_si128(k, e), one), z));
    v = _mm_add_epi32(v, _mm_sad_epu8(_mm_andnot_si128(e, one), z));
  }
  same = _mm_cvtsi128_si32(u);  off = _mm_cvtsi128_si32(v);
#endif
  for (; i < n; i++) { same += a[i] == b[i] && a[i];  off += a[i] != b[i]; }
  return 3 * same - off;
}

static HOT u32 XL(mass)(const i32 * a, int n) {
  u32 e = 0;
  int i;
  Fi(n, e += MIN((u32) ABS(a[i]) >> 8, 1u << 18));
  return e;
}

const vbx_lkern XL(vbx_lkern) = {
  XL(part), XL(sym), XL(flag), XL(find), XL(past), XL(like), XL(mass)
};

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

#include "flac/fm.h"
#include "coder/acm.h"
#include "sys/cpu.h"

#if defined(HAVE_SSE2) && defined(__SSE2__)
#include <emmintrin.h>
#define FM_SSE2 1
#else
#define FM_SSE2 0
#endif

#if defined(BLR_CM_AVX2)
#include <immintrin.h>
#define FM_AVX2 1
#else
#define FM_AVX2 0
#endif

typedef int64_t i64;

#define NO 32
#define NK (2 * NO)
#define OBMAX 256
#define HN 512
#define NNWIN 1024
#define NS FL_NS
#define GN 8
#define YB 20
#define OREG 28
#define ORC 2
#define ODMIN ((i64) 1 << 22)
#define FO 6
#define FB 6
#define FL 2
#define FSTART 16
#define FPER 8
#define FSTEP 4
#define FES 2
#define FUP 40
#define FDOWN 8
#define RHI 5
#define RHD 4
#define GSD 8
#define GK 5
#define GV 4
#define GREG 20
#define GRD 32768
#define NCL 512
#define NED 7
#define NGMAX (32767 * 256 / NCL)
#define NLOW 3
#define RSQ_IT 2
#define XLIM (1 << 20)
#define GSETS 9
#define GR 16
#define GQ 16
#define GCTX (GSETS * 2 * GR * 2 * GR * GQ)
#define GLIM 250
#define GSTEPS 60
#define GMJ 16
#define GML 8
#define GGROW 8
#define KSH 14
#define EQ 4
#define EBIAS 1024
#define ED1 3
#define ED2 5
#define ED3 7
#define NX 3
#define XSH 5
#define XM 18
#define XQ 16
#define XSTART 8
#define XPER 16
#define XGAIN 8
#define MGAIN 6
#define ZT 12
#define ZS 9
#define ZB 256
#define KLOW 2
#define KMAX 30
#define DRL 2
#define DRA 1
#define PKN 3
#define PKNO ((i64) 1 << 40)
#define VR 3
#define VN (2 * VR + 1)
#define VJ 8
#define NM 3
#define WMX (1 << 23)
#define WINIT 26000

typedef struct {
  i16 * w, * h;
  int n, qw, mu, q, p, g, inv, ea, win;
  i64 pw;
} nlf;

typedef struct {
  i64 c[GN][GN], b[GN];
  i32 w[GN];
  int n, cnt, lr, ls, v1, v2;
  i64 a1, a2, a3, e[NX], pq[2];
} knd;

typedef struct {
  nlf f[NS];
  i32 hx[2 * HN], w[NK];
  int pos, lr, nlow, npk[2];
  i64 lev, sum, low, zl, pk[2], lim[2];
} chs;

typedef struct {
  int nc, n, nf, c0, fill, k, bl, at, start, fast, per, cmp;
  i64 * cv[3], * cf[3], acc, bal;
  i32 alt[2][NK];
  knd kd[3], mx[2];
  i64 e00, e01;
  int rho;
} grp;

typedef struct {
  int on, ct;
  i64 e[2];
} prb;

struct fl_mdl {
  fl_cfg c;
  int nch, ng, bps, bh, avx;
  prb px, pm;
  chs ch[FL_MAXCH];
  grp g[FL_MAXCH];
  u32 * t1, * t2, gs[3][64], gp[2][2], gm[GMJ][GML], vs[KLOW][VN][VN],
      vt[KLOW][2][VN][VN][VJ];
  i32 vw[KLOW][VJ + 1][NM];
  i64 A[NK][NK], T[NO + 1][NO + 1];
  i32 now[FL_MAXCH];
  i32 L[NK][NK], hb[2][OBMAX + NO + 1];
};

#if !FM_AVX2
static const fl_cfg CFGS[] = {
  { 8, 16, 8, 3, { 0, 0, 0, 16 }, 0 },
  { 16, 32, 8, 3, { 0, 0, 32, 16 }, 0 },
  { 16, 32, 8, 3, { 0, 256, 32, 16 }, 0 },
  { 16, 32, 8, 3, { 512, 256, 32, 16 }, 0 },
  { 24, 32, 8, 3, { 768, 256, 32, 16 }, 0 },
  { 24, 32, 8, 3, { 1024, 256, 32, 16 }, 1 },
  { 24, 32, 8, 3, { 1536, 256, 32, 16 }, 1 },
  { 24, 32, 8, 3, { 256, 256, 32, 16 }, 1 },
};
static const u8 NQW[NS] = { 17, 16, 15, 14 };
static const u16 NMU[NS] = { 2048, 3276, 2458, 3276 };

const fl_cfg * fl_cfg_of(int cfg) {
  return cfg >= 0 && cfg < (int) ARRAY_LEN(CFGS) ? CFGS + cfg : NULL;
}
#endif

static INLINE int ilogp(uint64_t v) {
#if defined(__GNUC__) && !defined(BLR_NO_ATTRS)
  return 64 - __builtin_clzll(v);
#else
  return (int) blr_ilog64(v);
#endif
}

static INLINE int sat16(i64 v) { return (int) blr_cl64(v, 32767); }

static INLINE int ilog64(uint64_t v) {
#if defined(__GNUC__) && !defined(BLR_NO_ATTRS)
  return v ? 64 - __builtin_clzll(v) : 0;
#else
  return (int) blr_ilog64(v);
#endif
}

static INLINE i64 shs(i64 v, int s) {
  if (s >= 0) return s > 62 ? 0 : (i64) ((uint64_t) v << s);
  return v >> MIN(-s, 63);
}

static const u8 RSQ[96] = {
  252, 244, 237, 230, 223, 217, 211, 205, 199, 194, 188, 183, 178, 173, 169, 164,
  160, 156, 152, 148, 144, 140, 136, 133, 129, 126, 123, 119, 116, 113, 110, 107,
  105, 102,  99,  97,  94,  91,  89,  87,  84,  82,  80,  77,  75,  73,  71,  69,
   67,  65,  63,  61,  59,  57,  55,  54,  52,  50,  48,  47,  45,  44,  42,  40,
   39,  37,  36,  34,  33,  31,  30,  29,  27,  26,  25,  23,  22,  21,  20,  18,
   17,  16,  15,  13,  12,  11,  10,   9,   8,   7,   6,   5,   4,   3,   2,   1
};

static INLINE u32 rsq(uint64_t v, int * e) {
  int z = (64 - ilog64(v)) & ~1, k;
  uint64_t m = (v << z) >> 32,
           y = (uint64_t) (256 + RSQ[(m >> 25) - 32]) << 21, t;
  Fk(RSQ_IT,
    t = y * y >> 30;
    t = t * m >> 30;
    y = y * (((uint64_t) 3 << 30) - t) >> 31);
  *e = z >> 1;
  return (u32) MIN(y, (uint64_t) 1 << 30);
}

static INLINE i64 mulr(i64 s, int e, i32 y) {
  s = blr_cl64(s, ((i64) 1 << 62) >> e) * ((i64) 1 << e);
  return blr_cl64(((s >> 32) * y) >> 29, (i64) 1 << 30);
}

static INLINE i64 ldot(const i32 * a, const i32 * b, int n) {
  uint64_t s = 0;
  int k = 0;
#if FM_AVX2
  __m256i t = _mm256_setzero_si256();
  __m128i u;
  for (; k + 4 <= n; k += 4)
    t = _mm256_add_epi64(t, _mm256_mul_epi32(
          _mm256_cvtepu32_epi64(_mm_loadu_si128((const void *) (a + k))),
          _mm256_cvtepu32_epi64(_mm_loadu_si128((const void *) (b + k)))));
  u = _mm_add_epi64(_mm256_castsi256_si128(t), _mm256_extracti128_si256(t, 1));
  u = _mm_add_epi64(u, _mm_unpackhi_epi64(u, u));
  _mm_storel_epi64((void *) &s, u);
#endif
  for (; k < n; k++) s += (uint64_t) ((i64) a[k] * b[k]);
  return (i64) s;
}

static INLINE void lcol(i32 * l, const i64 * a, int lo, int hi, int e, i32 y) {
  int i = lo;
#if FM_AVX2
  const __m256i lim = _mm256_set1_epi64x(((i64) 1 << 62) >> e),
                nlim = _mm256_sub_epi64(_mm256_setzero_si256(), lim),
                vy = _mm256_set1_epi64x(y),
                bias = _mm256_set1_epi64x((i64) 1 << 61),
                unb = _mm256_set1_epi64x((i64) 1 << 32),
                one = _mm256_set1_epi64x((i64) 1 << 30),
                neg = _mm256_sub_epi64(_mm256_setzero_si256(), one),
                idx = _mm256_setr_epi32(0, 2, 4, 6, 0, 2, 4, 6);
  const __m128i cnt = _mm_cvtsi32_si128(e);
  for (; i + 4 <= hi; i += 4) {
    __m256i s = _mm256_loadu_si256((const void *) (a + i));
    s = _mm256_blendv_epi8(s, lim, _mm256_cmpgt_epi64(s, lim));
    s = _mm256_blendv_epi8(s, nlim, _mm256_cmpgt_epi64(nlim, s));
    s = _mm256_mul_epi32(_mm256_srli_epi64(_mm256_sll_epi64(s, cnt), 32), vy);
    s = _mm256_sub_epi64(_mm256_srli_epi64(_mm256_add_epi64(s, bias), 29), unb);
    s = _mm256_blendv_epi8(s, one, _mm256_cmpgt_epi64(s, one));
    s = _mm256_blendv_epi8(s, neg, _mm256_cmpgt_epi64(neg, s));
    _mm_storeu_si128((void *) (l + i), _mm256_castsi256_si128(
      _mm256_permutevar8x32_epi32(s, idx)));
  }
#endif
  for (; i < hi; i++) l[i] = (i32) mulr(a[i], e, y);
}

static INLINE void lsub(i64 * a, const i32 * l, int lo, int hi, i32 v) {
  int i = lo;
#if FM_AVX2
  const __m256i vv = _mm256_set1_epi64x(v);
  for (; i + 4 <= hi; i += 4)
    _mm256_storeu_si256((void *) (a + i), _mm256_sub_epi64(
      _mm256_loadu_si256((const void *) (a + i)), _mm256_mul_epi32(vv,
        _mm256_cvtepu32_epi64(_mm_loadu_si128((const void *) (l + i))))));
#endif
  for (; i < hi; i++)
    a[i] = (i64) ((uint64_t) a[i] - (uint64_t) ((i64) l[i] * v));
}

static void chol(fl_mdl * m, int n, int nb, i64 (*b)[NK], i32 (*w)[NK],
                 const i64 * rd) {
  i64 (*A)[NK] = m->A, s;
  i32 (*L)[NK] = m->L, y[NK], z;
  int e[NK], i, j, k, t;
  Fj(n,
    s = MAX((i64) ((uint64_t) A[j][j] + (uint64_t) rd[j]), rd[j] >> 2);
    y[j] = (i32) rsq((uint64_t) s, e + j);
    lcol(L[j], A[j], j + 1, n, e[j], y[j]);
    for (k = j + 1; k < n; k++) lsub(A[k], L[j], k, n, L[j][k]);
    for (t = 0; t < nb; t++) {
      z = (i32) mulr(b[t][j], e[j], y[j]);
      lsub(b[t], L[j], j + 1, n, z);
      b[t][j] = z;
    });
  for (t = 0; t < nb; t++)
    for (i = n - 1; i >= 0; i--) {
      s = (i64) ((uint64_t) b[t][i] * ((u32) 1 << 24) -
                 (uint64_t) ldot(L[i] + i + 1, w[t] + i + 1, n - 1 - i));
      w[t][i] = (i32) mulr(s, e[i], y[i]);
    }
}

static INLINE int flog8(i64 v) {
  int n = ilogp((uint64_t) v);
  return n < 4 ? (int) v : n * 8 + (int) ((v >> (n - 4)) & 7);
}

#define CV(a, i, j) (a)[(i) * n1 + (j)]

static void ols_load(fl_mdl * m, const grp * gp, int len) {
  int i, k;
  Fk(gp->nc,
    const chs * s = m->ch + gp->c0 + k;
    const i32 * h = s->hx + s->pos;
    Fi(len, m->hb[k][i] = h[i] >> m->bh));
}

static void ols_acc(fl_mdl * m, const grp * gp, i64 * const * cvs, int n,
                    int B, int lam) {
  int n1 = n + 1, c, i, j, t;
  i64 (*T)[NO + 1] = m->T, u;
  for (c = 0; c < (gp->nc == 2 ? 3 : 1); c++) {
    const i32 * x = m->hb[c == 1], * y = m->hb[c >= 1];
    i64 * cv = cvs[c];
    Fj(n1,
      u = 0;
      for (t = 0; t < B; t++) u += (i64) x[t] * y[t + j];
      T[0][j] = u);
    if (c == 2)
      for (j = 1; j < n1; j++) {
        u = 0;
        for (t = 0; t < B; t++) u += (i64) x[t + j] * y[t];
        T[j][0] = u;
      }
    Fi(n,
      for (j = c == 2 ? 0 : i; j < n; j++)
        T[i + 1][j + 1] = T[i][j] - (i64) x[i] * y[j] + (i64) x[B + i] * y[B + j]);
    Fi(n1,
      for (j = c == 2 ? 0 : i; j < n1; j++)
        CV(cv, i, j) += T[i][j] - (lam ? CV(cv, i, j) >> lam : 0));
  }
}

static void ols_fit(fl_mdl * m, grp * gp, i64 * const * cv, int n, int alt) {
  int n1 = n + 1, nc = gp->nc, ysh = m->bh, sc[2] = { 0, 0 },
      d, i, j, k;
  i64 (*A)[NK] = m->A, b[2][NK], rd[NK] = { 0 }, rg[2], u = 0;
  i32 w[2][NK];
  Fk(nc,
    i64 mx = 1, lv = m->ch[gp->c0 + k].lev >> (8 + ysh);
    Fi(n1, mx = MAX(mx, CV(cv[k], i, i)));
    sc[k] = (60 - ilog64((uint64_t) mx)) >> 1;
    u += (lv * lv) >> 16);
  u = ((u / nc) * ORC >> 4) + 1;
  Fk(nc, rg[k] = MIN(shs(u, 2 * sc[k]), (i64) 1 << 58));
  Fi(n,
    Fj(i + 1, A[j][i] = shs(CV(cv[0], j + 1, i + 1), 2 * sc[0]));
    b[0][i] = shs(CV(cv[0], 0, i + 1), 2 * sc[0]);
    rd[i] = (A[i][i] >> OREG) + rg[0] + ODMIN);
  if (nc == 2) {
    int s2 = sc[0] + sc[1];
    Fi(n,
      Fj(n, A[j][n + i] = shs(CV(cv[2], j + 1, i + 1), s2));
      Fj(i + 1, A[n + j][n + i] = shs(CV(cv[1], j + 1, i + 1), 2 * sc[1]));
      b[0][n + i] = shs(CV(cv[2], 0, i + 1), s2);
      b[1][i] = shs(CV(cv[2], i + 1, 0), s2);
      b[1][n + i] = shs(CV(cv[1], 0, i + 1), 2 * sc[1]);
      rd[n + i] = (A[n + i][n + i] >> OREG) + rg[1] + ODMIN);
  }
  chol(m, n * nc, nc, b, w, rd);
  Fk(nc,
    i32 * o = alt ? gp->alt[k] : m->ch[gp->c0 + k].w;
    memset(o, 0, NK * sizeof *o);
    for (d = 0; d < nc; d++)
      Fi(n,
        i64 v = sc[d] - sc[k] > 30 ? 0 : shs(w[k][d * n + i], sc[d] - sc[k]);
        o[(d ^ k) * gp->n + i] = (i32) blr_cl64(v, INT32_MAX)));
}

static i64 ols_cost(const fl_mdl * m, const grp * gp, int alt, int B) {
  int n = gp->n, c = 0, k, t;
  i64 d[2][OBMAX / FSTEP], e = 0, xx = 1, xy = 0, r;
  for (t = 0; t < B; t += FSTEP, c++)
    Fk(gp->nc,
      const i32 * w = alt ? gp->alt[k] : m->ch[gp->c0 + k].w;
      i64 s = ldot(w, m->hb[k] + t + 1, n);
      if (gp->nc == 2) s += ldot(w + n, m->hb[1 - k] + t + 1, n);
      d[k][c] = blr_cl64((i64) m->hb[k][t] * 256 - (s >> 16), (i64) 1 << 27));
  if (gp->nc == 2) {
    for (t = 0; t < c; t++) {
      xx += d[0][t] * d[0][t] >> 8;  xy += d[0][t] * d[1][t] >> 8;
    }
    r = xy / ((xx >> 12) + 1);
    r = blr_cl64(r, 1 << 14);
    for (t = 0; t < c; t++) d[1][t] -= d[0][t] * r >> 12;
  }
  Fk(gp->nc, for (t = 0; t < c; t++) e += flog8(ABS(d[k][t]) + 256));
  return e;
}

static void ols_recent(fl_mdl * m, grp * gp, int B) {
  int c;
  for (c = 0; c < (gp->nc == 2 ? 3 : 1); c++)
    memset(gp->cf[c], 0, (sz) ((gp->nf + 1) * (gp->nf + 1)) * sizeof (i64));
  ols_acc(m, gp, gp->cf, gp->nf, B, 0);
}

static void ols_block(fl_mdl * m, grp * gp) {
  int B = gp->bl, bm = 1 << m->c.ob, end, sw = 0;
  gp->at += B;
  end = gp->at == bm;
  if (end) gp->at = 0;
  ols_load(m, gp, (end ? bm : B) + gp->n + 1);
  if (gp->cmp) gp->acc += ols_cost(m, gp, 0, B) - ols_cost(m, gp, 1, B);
  if (gp->start) ols_acc(m, gp, gp->cv, gp->n, B, end ? m->c.ol : 0);
  else if (end) ols_acc(m, gp, gp->cv, gp->n, bm, m->c.ol);
  if (gp->cmp && end) {
    gp->bal += (gp->acc * 64 * FSTEP / (gp->nc * bm) - gp->bal) >> FES;
    gp->acc = 0;  gp->cmp = 0;
    if (gp->bal > (gp->fast ? -FDOWN : FUP)) {
      gp->fast ^= 1;  gp->bal = 0;  gp->per = 0;  sw = 1;
      gp->bl = gp->fast ? 1 << FB : bm;
    }
  }
  if (gp->fast) {
    if (sw) ols_recent(m, gp, bm);
    else ols_acc(m, gp, gp->cf, gp->nf, B, FL);
    ols_fit(m, gp, gp->cf, gp->nf, 0);
  } else ols_fit(m, gp, gp->cv, gp->n, 0);
  if (gp->start) {
    if (!--gp->start) gp->bl = bm;
  } else if (end && ++gp->per == FPER) {
    gp->per = 0;  gp->cmp = 1;
    if (!gp->fast) ols_recent(m, gp, bm);
    ols_fit(m, gp, gp->fast ? gp->cv : gp->cf, gp->fast ? gp->n : gp->nf, 1);
  }
}

static void gsolve(fl_mdl * m, knd * g) {
  int n = g->n, i, j, z;
  i64 mx = 1, b[1][NK], rd[GN] = { 0 };
  i32 w[1][NK];
  Fi(n, mx = MAX(mx, g->c[i][i]));
  z = (60 - ilog64((uint64_t) mx)) & ~1;
  Fi(n,
    Fj(i + 1, m->A[j][i] = shs(g->c[i][j], z));
    b[0][i] = shs(g->b[i], z);
    rd[i] = (m->A[i][i] >> GREG) + shs(GRD, CLAMP(z, 0, 40)) + ODMIN);
  chol(m, n, 1, b, w, rd);
  Fi(n, g->w[i] = w[0][i]);
}

static INLINE int nl_round(int v, int q) {
  return (int) ((u32) v + ((u32) 1 << (q - 1))) >> q;
}

static INLINE int nl_run(i16 * w, const i16 * h, int n, int g) {
  int j;
#if FM_AVX2
  __m256i k = _mm256_set1_epi16((short) g), t = _mm256_setzero_si256(),
          t2 = t, x, x2;
  __m128i u;
  for (j = 0; j + 32 <= n; j += 32) {
    x = _mm256_mulhrs_epi16(_mm256_loadu_si256((const void *) (h + j + 1)), k);
    x2 = _mm256_mulhrs_epi16(_mm256_loadu_si256((const void *) (h + j + 17)), k);
    x = _mm256_adds_epi16(x, _mm256_loadu_si256((const void *) (w + j)));
    x2 = _mm256_adds_epi16(x2, _mm256_loadu_si256((const void *) (w + j + 16)));
    _mm256_storeu_si256((void *) (w + j), x);
    _mm256_storeu_si256((void *) (w + j + 16), x2);
    t = _mm256_add_epi32(t, _mm256_madd_epi16(x,
          _mm256_loadu_si256((const void *) (h + j))));
    t2 = _mm256_add_epi32(t2, _mm256_madd_epi16(x2,
           _mm256_loadu_si256((const void *) (h + j + 16))));
  }
  if (j < n) {
    x = _mm256_mulhrs_epi16(_mm256_loadu_si256((const void *) (h + j + 1)), k);
    x = _mm256_adds_epi16(x, _mm256_loadu_si256((const void *) (w + j)));
    _mm256_storeu_si256((void *) (w + j), x);
    t = _mm256_add_epi32(t, _mm256_madd_epi16(x,
          _mm256_loadu_si256((const void *) (h + j))));
  }
  t = _mm256_add_epi32(t, t2);
  u = _mm_add_epi32(_mm256_castsi256_si128(t), _mm256_extracti128_si256(t, 1));
  u = _mm_add_epi32(u, _mm_shuffle_epi32(u, 0x4E));
  u = _mm_add_epi32(u, _mm_shuffle_epi32(u, 0xB1));
  return _mm_cvtsi128_si32(u);
#elif FM_SSE2
  __m128i k = _mm_set1_epi16((short) g), o = _mm_set1_epi16(1),
          t = _mm_setzero_si128(), x;
  for (j = 0; j < n; j += 8) {
    __m128i y = _mm_loadu_si128((const void *) (h + j + 1));
    x = _mm_or_si128(_mm_slli_epi16(_mm_mulhi_epi16(y, k), 2),
                     _mm_srli_epi16(_mm_mullo_epi16(y, k), 14));
    x = _mm_adds_epi16(_mm_srai_epi16(_mm_add_epi16(x, o), 1),
                       _mm_loadu_si128((const void *) (w + j)));
    _mm_storeu_si128((void *) (w + j), x);
    t = _mm_add_epi32(t, _mm_madd_epi16(x, _mm_loadu_si128((const void *) (h + j))));
  }
  t = _mm_add_epi32(t, _mm_shuffle_epi32(t, 0x4E));
  t = _mm_add_epi32(t, _mm_shuffle_epi32(t, 0xB1));
  return _mm_cvtsi128_si32(t);
#else
  u32 t = 0;
  Fj(n,
    int u = w[j] + ((((h[j + 1] * g) >> 14) + 1) >> 1);
    w[j] = (i16) CLAMP(u, -32768, 32767);
    t += (u32) (w[j] * h[j]));
  return (int) t;
#endif
}

static INLINE int nl_dot(const i16 * w, const i16 * h, int n) {
  int j;
#if FM_AVX2
  __m256i t = _mm256_setzero_si256(), t2 = t;
  __m128i u;
  for (j = 0; j + 32 <= n; j += 32) {
    t = _mm256_add_epi32(t, _mm256_madd_epi16(
          _mm256_loadu_si256((const void *) (w + j)),
          _mm256_loadu_si256((const void *) (h + j))));
    t2 = _mm256_add_epi32(t2, _mm256_madd_epi16(
           _mm256_loadu_si256((const void *) (w + j + 16)),
           _mm256_loadu_si256((const void *) (h + j + 16))));
  }
  if (j < n)
    t = _mm256_add_epi32(t, _mm256_madd_epi16(
          _mm256_loadu_si256((const void *) (w + j)),
          _mm256_loadu_si256((const void *) (h + j))));
  t = _mm256_add_epi32(t, t2);
  u = _mm_add_epi32(_mm256_castsi256_si128(t), _mm256_extracti128_si256(t, 1));
  u = _mm_add_epi32(u, _mm_shuffle_epi32(u, 0x4E));
  u = _mm_add_epi32(u, _mm_shuffle_epi32(u, 0xB1));
  return _mm_cvtsi128_si32(u);
#elif FM_SSE2
  __m128i t = _mm_setzero_si128();
  for (j = 0; j < n; j += 8)
    t = _mm_add_epi32(t, _mm_madd_epi16(_mm_loadu_si128((const void *) (w + j)),
                                        _mm_loadu_si128((const void *) (h + j))));
  t = _mm_add_epi32(t, _mm_shuffle_epi32(t, 0x4E));
  t = _mm_add_epi32(t, _mm_shuffle_epi32(t, 0xB1));
  return _mm_cvtsi128_si32(t);
#else
  u32 t = 0;
  Fj(n, t += (u32) (w[j] * h[j]));
  return (int) t;
#endif
}

static INLINE void nl_rate(nlf * f) {
  int e;
  uint64_t y = rsq((uint64_t) (f->pw + f->n) * (u32) f->n, &e);
  y = y * (u32) f->mu >> (60 - e - f->qw);
  f->g = (int) MIN(y, NGMAX);
  f->inv = (int) (((u32) 1 << 31) / (u32) (f->ea + 128));
}

static INLINE int nl_upd(nlf * f, int v) {
  int er = v - f->p, q = f->q, n = f->n, r;
  r = (int) blr_cl64(((i64) er * f->inv) >> 16, NCL);
  f->ea += ((ABS(er) << 7) - f->ea) >> NED;
  if (!q) {
    memcpy(f->h + f->win, f->h, (sz) (n + 1) * sizeof (i16));
    q = f->win;
  }
  f->q = --q;
  f->h[q] = (i16) v;
  f->pw += v * v - f->h[q + n] * f->h[q + n];
  f->p = nl_round(nl_run(f->w, f->h + q, n, (f->g * r) >> 10), f->qw);
  return sat16(er);
}

static void rescale(chs * s, int want) {
  int d = want - s->lr, i, j;
  if (s->lr >= 0 && d)
    Fj(NS,
      nlf * f = s->f + j;
      if (!f->n) continue;
      f->pw = 0;
      Fi(f->n + 1,
        int v = sat16(shs(f->h[f->q + i], -d));
        f->h[f->q + i] = (i16) v;
        if (i < f->n) f->pw += v * v);
      f->ea = (int) MIN(shs(f->ea, -d), 1 << 23);
      f->p = (int) blr_cl64(shs(f->p, -d), 1 << 17));
  s->lr = want;
}

static void level(chs * s, int bps) {
  int w;
  if (s->lr < 0) s->lev = (i64) 1 << (bps + 3);
  else if (s->sum < s->lev >> 4) {
    s->low = MAX(s->low, s->sum);
    if (++s->nlow == NLOW) {
      if (s->low >= 1 << 16) s->lev = s->low;
      s->low = 0;  s->nlow = 0;
    }
  } else { s->low = 0;  s->nlow = 0; }
  s->sum = 0;
  w = MAX(ilog64((uint64_t) s->lev >> 8) - 9, 0);
  if (s->lr < 0 || w > s->lr || w < s->lr - 1) rescale(s, w);
}

static void gscale(knd * g, int want) {
  int sh = 2 * (g->lr - want), i, j;
  i64 mx = 0;
  if (g->lr >= 0 && sh) {
    Fi(g->n, mx = MAX(mx, g->c[i][i]));
    if (sh > 0 && ilog64((uint64_t) mx) + sh > 40)
      sh = 40 - ilog64((uint64_t) mx);
    Fi(g->n, Fj(i + 1, g->c[i][j] = shs(g->c[i][j], sh));
             g->b[i] = shs(g->b[i], sh));
  }
  g->lr = want;
}

#if !FM_AVX2
static const u8 PAIRS[FL_MAXCH + 1] = { 0, 0, 1, 1, 5, 9, 17, 33, 81 };

fl_mdl * fl_mdl_new(const fl_cfg * c, int nch, int bps) {
  fl_mdl * m = xcalloc(1, sizeof *m);
  int i, j, k, g = 0;
  m->c = *c;  m->nch = nch;  m->bps = bps;
  m->bh = MAX(bps - YB, 0);  m->px.on = m->pm.on = XSTART;
  for (k = 0; k < nch; g++) {
    grp * gp = m->g + g;
    gp->nc = 1 + (PAIRS[nch] >> k & 1);
    gp->n = gp->nc == 2 ? c->on : c->o1;
    gp->nf = MIN(gp->n, FO);
    gp->c0 = k;  gp->start = FSTART;  gp->bl = 1 << FB;
    Fi(gp->nc == 2 ? 3 : 1,
      gp->cv[i] = xcalloc((sz) (gp->n + 1) * (sz) (gp->n + 1), sizeof (i64));
      gp->cf[i] = xcalloc((sz) (gp->nf + 1) * (sz) (gp->nf + 1), sizeof (i64)));
    Fi(3, gp->kd[i].lr = -1;  gp->kd[i].n = NS + 1 + (i > 0));
    Fj(gp->nc, gp->mx[j].n = k > 1 ? k + j : 0);
    Fj(gp->nc,
      chs * s = m->ch + k++;
      s->lr = -1;
      s->pk[0] = s->lim[1] = PKNO;  s->pk[1] = s->lim[0] = -PKNO;
      Fi(NS,
        nlf * f = s->f + i;
        if (!c->nn[i]) continue;
        f->n = c->nn[i];  f->qw = NQW[i];  f->mu = NMU[i];
        f->win = f->q = MAX(NNWIN, f->n + 1);
        f->w = xcalloc((sz) f->n, sizeof (i16));
        f->h = xcalloc((sz) (f->win + f->n + 1), sizeof (i16))));
  }
  m->ng = g;
  m->t1 = xcalloc(GCTX, sizeof (u32));
  m->t2 = xcalloc(GCTX, sizeof (u32));
  Fi(KLOW, Fj(VJ + 1, Fk(NM, m->vw[i][j][k] = WINIT)));
#if defined(HAVE_AVX2)
  m->avx = blr_cpu_avx2();
#endif
  return m;
}

void fl_mdl_free(fl_mdl * m) {
  int i, k;
  if (!m) return;
  Fk(m->nch,
    Fi(NS, xfree(m->ch[k].f[i].w);  xfree(m->ch[k].f[i].h));
    Fi(3, xfree(m->g[k].cv[i]);  xfree(m->g[k].cf[i])));
  xfree(m->t1);  xfree(m->t2);
  xfree(m);
}

#endif

#if FM_AVX2 || defined(HAVE_AVX2)
fl_group_fn fl_mdl_group_avx2, fl_mdl_groupx_avx2;
#endif

#define SC(v) ((i32) blr_cl64(((v) * 8) >> lm, XLIM))

static INLINE int gbit(fl_rc * c, u32 * x, u32 * y, int bit) {
  u32 p = (rc_packed_prob(*x) + rc_packed_prob(*y) + 1) >> 1;
  bit = fl_bitp(c, CLAMP(p, 32, 65504), bit);
  *x = rc_adapt_packed(*x, GLIM, bit);
  *y = rc_adapt_packed(*y, GLIM, bit);
  return bit;
}

static INLINE int mbit(fl_rc * c, u32 ** cs, int n, i32 * w, int bit) {
  int st[NM], p, err, i;
  i64 dot = 0;
  Fi(n, st[i] = acm_str[(65536 - rc_packed_prob(*cs[i])) >> 4];
        dot += (i64) w[i] * st[i]);
  p = acm_squash((int) blr_cl64(dot >> 16, 2047));
  bit = fl_bitp(c, (u32) CLAMP(65536 - p * 16, 32, 65504), bit);
  err = ((bit << 12) - p) * 2;
  Fi(n, w[i] = CLAMP(w[i] + ((st[i] * err) >> 14), -WMX, WMX);
        *cs[i] = rc_adapt_packed(*cs[i], GLIM, bit));
  return bit;
}

static INLINE void gacc(knd * g, const i32 * xs, i32 es) {
  int i, j;
#if FM_AVX2
  const __m256i x = _mm256_cvtepu32_epi64(_mm_loadu_si128((const void *) xs));
  Fi(g->n,
    _mm256_storeu_si256((void *) g->c[i], _mm256_add_epi64(
      _mm256_loadu_si256((const void *) g->c[i]),
      _mm256_mul_epi32(_mm256_set1_epi64x(xs[i]), x)));
    for (j = GV; j <= i; j++) g->c[i][j] += (i64) xs[i] * xs[j]);
  _mm256_storeu_si256((void *) g->b, _mm256_add_epi64(
    _mm256_loadu_si256((const void *) g->b),
    _mm256_mul_epi32(_mm256_set1_epi64x(es), x)));
  for (i = GV; i < g->n; i++) g->b[i] += (i64) xs[i] * es;
#else
  Fi(g->n, Fj(i + 1, g->c[i][j] += (i64) xs[i] * xs[j]);
           g->b[i] += (i64) xs[i] * es);
#endif
}

static INLINE i32 resid(fl_mdl * m, fl_rc * rc, knd * s, int t, fl_hint hint,
                         i32 x, int bps, i64 p, i64 pmin, i64 pmax) {
  int dec = rc->d != NULL, k, r1, r2, r3, l2, base, set, up = 0, j, kj, b, fr,
      lo = -(1 << (bps - 1 - t)), hi = (1 << (bps - 1 - t)) - 1, v = x >> t;
  u32 d = 0, tt = 0, * t1, * t2, * cs[NM];
  i64 pi, e;
  int c1, c2, low;
  if (hint.on == 2) {
    s->v2 = s->v1;  s->v1 = (int) hint.v >> t;
    return (i32) hint.v;
  }
  p >>= t;
  pi = p >> 8;  fr = (int) (p & 255);
  if (UNLIKELY(pi >= pmax >> t || pi <= pmin >> t)) {
    int top = pi >= pmax >> t;
    i64 pv = top ? pmax : pmin, u = pv >> t;
    if (u >= lo && u <= hi &&
        fl_bit(rc, &m->gp[top][s->v1 == u], !dec && x == pv)) {
      s->v2 = s->v1;  s->v1 = (int) u;
      return (i32) pv;
    }
  }
  k = CLAMP(ilog64((uint64_t) (s->a1 + 2 * s->a2 + s->a3) >> KSH) - 1, 0,
            KMAX);
  base = (k + 12) * 8;
  l2 = flog8(s->a2 + EBIAS) - base;
  r1 = CLAMP((flog8(s->a1 + EBIAS) - base) >> 1, 1 - GR, GR - 1) + GR;
  r2 = CLAMP(l2, 1 - GR, GR - 1) + GR;
  r3 = CLAMP(flog8(s->a3 + EBIAS) - base, 1 - GR, GR - 1) + GR;
  if (!dec) {
    up = v > pi;
    d = up ? (u32) v - (u32) pi - 1 : (u32) pi - (u32) v;
  }
  low = k < KLOW;
  c1 = (int) blr_cl64(s->v1 - pi, VR) + VR;
  c2 = (int) blr_cl64(s->v2 - pi, VR) + VR;
  FL_SITE(P_LSIGN);
  if (k >= 3) up = fl_bit_even(rc, &m->gs[2][s->ls], up);
  else if (low) {
    cs[0] = &m->gs[0][k * 32 + (fr >> 5) * 4 + CLAMP(l2 >> 2, -1, 1) + 1];
    cs[1] = &m->vs[k][c1][c2];
    up = mbit(rc, cs, 2, m->vw[k][VJ], up);
  } else up = fl_bit(rc, &m->gs[k > 1][(k > 1 ? 0 : k * 32) + (fr >> 5) * 4 +
                                       CLAMP(l2 >> 2, -1, 1) + 1], up);
  s->ls = 1 + up;
  set = k >= 2 ? 0 : 1 + k * 4 + (up ? fr >> 6 : 3 - (fr >> 6));
  t1 = m->t1 + ((set * 2 * GR + r2) * 2 * GR + r1) * GQ;
  t2 = m->t2 + ((set * 2 * GR + r2) * 2 * GR + r3) * GQ;
  FL_SITE(P_LLEN);
  for (j = 0, kj = k;;) {
    int q = MIN(j, GQ - 1);
    if (low) {
      cs[0] = t1 + q;  cs[1] = t2 + q;
      cs[2] = &m->vt[k][up][c1][c2][MIN(j, VJ - 1)];
      b = mbit(rc, cs, 3, m->vw[k][MIN(j, VJ - 1)], d - tt >= (u32) 1 << kj);
    } else b = gbit(rc, t1 + q, t2 + q, d - tt >= (u32) 1 << kj);
    if (!b) break;
    tt += (u32) 1 << kj;
    j++;
    if (j >= GGROW && !(j & 1) && kj < KMAX + 1) kj++;
    if (UNLIKELY(j > GSTEPS)) FATAL("corrupt FLAC sample");
  }
  FL_SITE(P_LMANT);
  if (kj) {
    u32 rem = d - tt;
    b = fl_bit_even(rc,
                    &m->gm[MIN(j, GMJ - 1)][(l2 + 4 * GML - 1) & (GML - 1)],
                    (int) (rem >> (kj - 1) & 1));
    tt += (u32) b << (kj - 1);
    if (kj > 1)
      tt += (u32) fl_raw(rc, rem & (((u32) 1 << (kj - 1)) - 1), kj - 1);
  }
  if (dec) {
    v = (int) (up ? (u32) pi + 1 + tt : (u32) pi - tt);
    v = CLAMP(v, lo, hi);
  }
  e = (i64) v * 256 - p;
  e = ABS(e) * (1 << EQ);
  s->a1 += (e - s->a1) >> ED1;
  s->a2 += (e - s->a2) >> ED2;
  s->a3 += (e - s->a3) >> ED3;
  if (UNLIKELY(s->a1 < s->a3 >> DRL)) {
    s->a3 = MIN(s->a3, (s->a1 + 256) << DRA);
    s->a2 = MIN(s->a2, s->a3);
  }
  s->v2 = s->v1;  s->v1 = v;
  return (i32) ((u32) v << t);
}

static void gstep(fl_mdl * m, knd * g) {
  int i, j;
  gsolve(m, g);
  Fi(g->n, Fj(i + 1, g->c[i][j] -= g->c[i][j] >> (GSD - GK));
           g->b[i] -= g->b[i] >> (GSD - GK));
}

static i64 mix_pred(const fl_mdl * m, knd * g, i64 q, i64 lim) {
  i64 s = 0;
  int j;
  if (!g->n) return q;
  Fj(g->n, s += (i64) g->w[j] * m->now[j]);
  g->pq[0] = q;  g->pq[1] = blr_cl64(s >> 16, lim);
  return g->pq[g->e[1] * XM < g->e[0] * XQ];
}

static void mix_upd(fl_mdl * m, knd * g, int c, i32 v) {
  i32 z[GN] = { 0 };
  int j;
  if (g->n) {
    i64 x8 = v * (i64) 256;
    m->pm.e[0] += ABS(x8 - g->pq[0]);
    m->pm.e[1] += ABS(x8 - g->pq[g->e[1] * XM < g->e[0] * XQ]);
    Fj(2, g->e[j] += (ABS(x8 - g->pq[j]) - g->e[j]) >> XSH);
    Fj(g->n, z[j] = m->now[j] >> m->bh);
    gacc(g, z, v >> m->bh);
    if (!(++g->cnt & ((1 << GK) - 1))) gstep(m, g);
  }
  m->now[c] = v;
}

static INLINE void peak(chs * s, i64 y) {
  if (UNLIKELY(y <= s->pk[0])) {
    s->npk[0] = y < s->pk[0] ? 1 : MIN(s->npk[0] + 1, PKN);
    s->pk[0] = y;  s->lim[0] = s->npk[0] == PKN ? y : -PKNO;
  }
  if (UNLIKELY(y >= s->pk[1])) {
    s->npk[1] = y > s->pk[1] ? 1 : MIN(s->npk[1] + 1, PKN);
    s->pk[1] = y;  s->lim[1] = s->npk[1] == PKN ? y : PKNO;
  }
}

static INLINE void condition(grp * gp, i64 a, i64 b) {
  a = blr_cl64(a, 1 << 28);  b = blr_cl64(b, 1 << 28);
  gp->e00 += (a * a) >> 8;  gp->e01 += (a * b) >> 8;
  if (!(gp->k & ((1 << RHI) - 1))) {
    gp->rho = (int) blr_cl64(gp->e01 / ((gp->e00 >> 12) + 1), 1 << 14);
    gp->e00 -= gp->e00 >> RHD;  gp->e01 -= gp->e01 >> RHD;
  }
}

static INLINE i64 pick(const knd * g, i64 p, i64 ph, i64 pz, int hon) {
  i64 lo = g->e[0] * XQ;
  if (hon && g->e[1] * XM < lo) { p = ph;  lo = g->e[1] * XM; }
  return g->e[2] * XM < lo ? pz : p;
}

static INLINE void track(knd * g, i64 x8, i64 p, i64 ph, i64 pz, int hon) {
  g->e[0] += (ABS(x8 - p) - g->e[0]) >> XSH;
  if (hon) g->e[1] += (ABS(x8 - ph) - g->e[1]) >> XSH;
  g->e[2] += (ABS(x8 - pz) - g->e[2]) >> XSH;
}

static INLINE void group_any(fl_mdl * m, fl_rc * rc, int gi, int md,
                             const int * t, const fl_hint * hin, i32 * v,
                             const int * bps, int x) {
  grp * gp = m->g + gi;
  fl_hint hint[2];
  chs * s0 = m->ch + gp->c0;
  i64 p1[2], pb[2], qs[2][NS], y[2], ef = 0, cd = 0;
  int nc = gp->nc, n = gp->n, lm = 0, mc = x && m->pm.on, c, i, j;
  Fi(nc, hint[i] = hin[i]);
  if (!(gp->k & 255)) Fi(nc, level(s0 + i, m->bps));
  if (!(gp->k & 15)) Fi(nc, Fj(NS, if (s0[i].f[j].n) nl_rate(s0[i].f + j)));
  for (c = 0; c < nc; c++) {
    const chs * s = s0 + c;
    const i32 * h = s->hx + s->pos;
    i64 d = ldot(s->w, h, n);
    if (nc == 2) d += ldot(s->w + n, s0[1 - c].hx + s0[1 - c].pos, n);
    p1[c] = blr_cl64(d >> 16, (i64) 1 << (m->bps + 9));
    pb[c] = p1[c];
    Fj(NS, qs[c][j] = s->f[j].n ? (i64) s->f[j].p * ((i64) 1 << s->lr) : 0;
           pb[c] += qs[c][j]);
    lm = MAX(lm, s->lr);
  }
  for (c = 0; c < nc; c++) {
    i64 x0 = v[0] * (i64) 256;
    knd * g = gp->kd + (c ? 1 + md : 0);
    i32 xs[GN], es;
    i64 base = pb[c], p, cor = 0, q, ph = 0, pz = 0,
        x8, lim = (i64) 1 << (bps[c] + 7), lo, hi, qx;
    int hon = 0;
    if (hint[c].on & FL_HREL) {
      hint[c].on &= ~FL_HREL;  hint[c].v = v[0] - hint[c].v;
    }
    if (c) {
      cd = ((x0 - p1[0]) * gp->rho) >> 12;
      base += cd;
      if (md) base = x0 - base;
    }
    if (g->lr != lm) gscale(g, lm);
    xs[0] = hint[c].on ? SC(hint[c].v * 256 - base) : 0;
    Fj(NS, xs[1 + j] = SC(c && md ? -qs[1][j] : qs[c][j]));
    xs[1 + NS] = c ? SC(ef) : 0;
    Fj(g->n, cor += (i64) g->w[j] * xs[j]);
    p = blr_cl64(base + (((cor >> 16) * ((i64) 1 << lm)) >> 11), lim);
    q = p;
    if (x) {
      hon = hint[c].on == 1;
      ph = hon ? blr_cl64(hint[c].v * 256, lim) : p;
      pz = blr_cl64(base, lim);
      q = pick(g, p, ph, pz, hon);
    }
    qx = mc ? mix_pred(m, gp->mx + c, q, lim) : q;
    if (c && md) { lo = v[0] - s0[1].lim[1];  hi = v[0] - s0[1].lim[0]; }
    else { lo = s0[c].lim[0];  hi = s0[c].lim[1]; }
    v[c] = resid(m, rc, g, t[c], hint[c], v[c], bps[c], qx, lo, hi);
    x8 = (i64) v[c] * 256;
    ef = x8 - p;
    if (x) {
      track(g, x8, p, ph, pz, hon);
      m->px.e[0] += ABS(ef);  m->px.e[1] += ABS(x8 - q);
    }
    if (mc) mix_upd(m, gp->mx + c, gp->c0 + c, v[c]);
    es = SC(x8 - base);
    gacc(g, xs, es);
    if (!(++g->cnt & ((1 << GK) - 1))) gstep(m, g);
  }
  y[0] = v[0];
  if (nc == 2) {
    y[1] = md ? (i64) v[0] - v[1] : v[1];
    condition(gp, (y[0] * 256 - p1[0]) >> m->bh, (y[1] * 256 - p1[1]) >> m->bh);
  }
  for (c = 0; c < nc; c++) {
    chs * s = s0 + c;
    i64 e = y[c] * 256 - p1[c] - (c ? cd : 0), ae = ABS(e), zt = ZT * s->zl + ZB;
    int u;
    s->pos = (s->pos + HN - 1) & (HN - 1);
    s->hx[s->pos] = s->hx[s->pos + HN] = (i32) y[c];
    peak(s, y[c]);
    s->sum += ae;
    s->lev += (ae * 256 - s->lev) >> 10;
    if (x) {
      s->zl += (ae - s->zl) >> ZS;
      e = CLAMP(e, -zt, zt);
    }
    u = sat16(e >> s->lr);
    Fj(NS, if (s->f[j].n) u = nl_upd(s->f + j, u));
  }
  gp->k = (gp->k + 1) & 255;
  if (++gp->fill == gp->bl) {
    gp->fill = 0;
    ols_block(m, gp);
  }
}

#define GROUP_FN(name, x) \
  void name(fl_mdl * m, fl_rc * rc, int gi, int md, const int * t, \
            const fl_hint * hint, i32 * v, const int * bps) { \
    group_any(m, rc, gi, md, t, hint, v, bps, x); \
  }

#if FM_AVX2
GROUP_FN(fl_mdl_groupx_avx2, 1)
GROUP_FN(fl_mdl_group_avx2, 0)
#else
static GROUP_FN(groupx, 1)
static GROUP_FN(group, 0)
#endif

#if !FM_AVX2
int fl_mdl_groups(const fl_mdl * m) { return m->ng; }

void fl_mdl_skip(fl_mdl * m, int gi, const i32 * a, const i32 * b, u32 n,
                 int inc) {
  const grp * gp = m->g + gi;
  const i32 * y[2];
  u32 i;
  int c, j, k;
  y[0] = a;  y[1] = b;
  Fk(gp->nc,
    chs * s = m->ch + gp->c0 + k;
    for (i = n > HN ? n - HN : 0; i < n; i++) {
      s->pos = (s->pos + HN - 1) & (HN - 1);
      s->hx[s->pos] = s->hx[s->pos + HN] = y[k][i * (u32) inc];
    }
    Fj(NS,
      nlf * f = s->f + j;
      if (!f->n) continue;
      for (i = 0; i < MIN(n, (u32) f->n + 1); i++) {
        if (!f->q) {
          memcpy(f->h + f->win, f->h, (sz) (f->n + 1) * sizeof (i16));
          f->q = f->win;
        }
        f->h[--f->q] = 0;
      }
      f->pw = 0;
      for (c = 0; c < f->n; c++) f->pw += f->h[f->q + c] * f->h[f->q + c];
      f->p = nl_round(nl_dot(f->w, f->h + f->q, f->n), f->qw)));
}

int fl_mdl_span(const fl_mdl * m, int gi, int * c0) {
  *c0 = m->g[gi].c0;
  return m->g[gi].nc;
}

static int probe(prb * p, int gain) {
  if (p->on > 1) p->on--;
  else if (p->on) {
    p->on = p->e[0] - p->e[1] > p->e[0] >> gain;
    p->ct = 0;
  } else p->on = ++p->ct == XPER;
  p->e[0] = p->e[1] = 0;
  return p->on;
}

fl_group_fn * fl_mdl_fn(fl_mdl * m) {
  int x = probe(&m->px, XGAIN) || m->c.x;
  if (m->ng == 1) m->pm.on = 0;
  else if (probe(&m->pm, MGAIN)) x = 1;
#if defined(HAVE_AVX2)
  if (m->avx) return x ? fl_mdl_groupx_avx2 : fl_mdl_group_avx2;
#endif
  return x ? groupx : group;
}
#endif

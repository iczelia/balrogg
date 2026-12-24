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

/*  The samples of a FLAC stream, coded one at a time.  A least-squares
    predictor over the channel's past and its neighbour's, a cascade of
    sign-LMS filters over what it leaves, and a second least-squares stage
    that weighs those against FLAC's own predictor give a guess; the miss is
    coded by its length, top bits and sign, each bit from a mix of counters
    chosen by how large the misses have lately been.  Integers only, so the
    same on every machine.  */

#include "flac/fm.h"
#include "coder/acm.h"
#include "sys/cpu.h"

#if defined(HAVE_SSE2) && defined(__SSE2__)
#include <emmintrin.h>
#define FM_SSE2 1
#else
#define FM_SSE2 0
#endif

/*  Built a second time for AVX2, which runs when the CPU has it: integers
    only, so the two give the same numbers.  */
#if defined(BLR_CM_AVX2)
#include <immintrin.h>
#define FM_AVX2 1
#define FM_SAMPLE fl_mdl_sample_avx2
#else
#define FM_AVX2 0
#define FM_SAMPLE sample
#endif

typedef int64_t i64;

#define NM 32
#define NX 32
#define NA (NM + NX)
#define HN 64
#define NNWIN 1024
#define GN 6
#define GFS 8
#define RS 20
#define SFE 4096
#define NQ 64
#define NB 32
#define NI 6
#define WMX (1 << 23)

typedef struct { i64 m;  int e; } sf;

typedef struct {
  int n, m, kk, fs, cnt, rp;
  i64 r[NM + 1], rh[NM][NM + 1], c[NX][NM], g[NX][NX], bx[NX];
  i32 w[NA];
} ols;

typedef struct {
  int n, cnt, k;
  i64 r[GN][GN], b[GN];
  i32 w[GN];
} gls;

typedef struct {
  i16 * w, * h, * ad;
  int n, q, avg, sh, dt;
} nlf;

typedef struct {
  ols o, o2;
  gls g;
  nlf f[3];
  i32 hx[2 * HN];
  int pos, ef, es, eu, b1, s1, fe;
} chs;

typedef struct {
  u32 bt[NQ][NB], b1[NQ][NB][NB], b2[NQ][16][NB], b3[16][NQ / 4][NB],
      b4[2][16][NQ / 4][NB], mt[NB][NQ][4], sg[8][16][3];
  i32 mw[NQ][NB][NI];
  u16 apm[NQ][NB][33];
} rcm;

struct fl_mdl {
  fl_cfg c;
  int nch, nsh, sc, avx;
  chs ch[FL_MAXCH];
  i32 cur[FL_MAXCH];
  rcm r;
  i64 A[NA][NA];
  sf L[NA][NA];
  i64 Um[NA][NA + 4], Ue[NA][NA + 4], ym[NA + 4], ye[NA + 4];
};

#if !FM_AVX2
static const fl_cfg CFGS[] = {
  /* on om kk fs   nn                ns            gn gk sse o2
     o2: a second OLS for the GLS, its forgetting shift in the low four
     bits and a quarter of its order above them (none: the first's).  */
  {  8,  2, 6, 9, {   16,   0,  0 }, { 11,  0,  0 }, 5, 4, 0, 0 },
  {  8,  8, 6, 9, {  256,  16,  0 }, { 13, 11,  0 }, 5, 4, 0, 0 },
  { 12,  8, 7, 9, { 1024, 256, 16 }, { 15, 13, 11 }, 5, 4, 0, 0 },
  { 16,  8, 6, 9, { 1024, 256, 16 }, { 15, 13, 11 }, 5, 4, 0, 0 },
  { 16, 16, 6, 9, { 1024, 256, 16 }, { 15, 13, 11 }, 5, 4, 0, 7 },
  { 32, 16, 6, 9, { 1024, 256, 16 }, { 15, 13, 11 }, 5, 4, 0, 71 },
  { 32, 16, 5, 9, { 1024, 256, 16 }, { 15, 13, 11 }, 5, 4, 1, 71 },
};

const fl_cfg * fl_cfg_of(int cfg) {
  return cfg >= 0 && cfg < (int) ARRAY_LEN(CFGS) ? CFGS + cfg : NULL;
}
#endif

/*  Soft floats for the solves: m * 2^e, |m| in [2^61, 2^62) or zero.  */
static INLINE i64 cl64(i64 v, i64 b) { return v < -b ? -b : v > b ? b : v; }

static INLINE int ilog64(uint64_t v) {
#if defined(__GNUC__) && !defined(BLR_NO_ATTRS)
  return 64 - __builtin_clzll(v);
#else
  return (int) blr_ilog64(v);
#endif
}

/*  m * 2^e brought to the form, given s = ilog2|m| - 62: both shifts are
    made and one kept, so that no branch waits on m.  */
static INLINE sf sfsh(i64 m, int e, int s) {
  sf r;
  i64 dn = m >> (s & 63), up = (i64) ((uint64_t) m << (-s & 63));
  r.m = 0;  r.e = -SFE;
  if (e + s < -SFE) return r;
  r.m = s > 0 ? dn : up;  r.e = MIN(e + s, SFE);
  return r;
}

static INLINE uint64_t uabs64(i64 m) {
  return m < 0 ? 0 - (uint64_t) m : (uint64_t) m;
}

static INLINE sf sfn(i64 m, int e) {
  sf r;
  r.m = 0;  r.e = -SFE;
  if (!m) return r;
  return sfsh(m, e, ilog64(uabs64(m)) - 62);
}

/*  The same for |m| <= 2^62, by compares where m is near the top.  */
static INLINE sf sfn62(i64 m, int e) {
  uint64_t a = uabs64(m);
  sf r;
  r.m = 0;  r.e = -SFE;
  if (!m) return r;
  if (a >> 58)
    return sfsh(m, e, (a >> 59 != 0) + (a >> 60 != 0) + (a >> 61 != 0) +
                      (a >> 62 != 0) - 3);
  return sfsh(m, e, ilog64(a) - 62);
}

/*  The halves are within [2^30, 2^31], their product within [2^60, 2^62].  */
static INLINE sf sfmul(sf a, sf b) {
  i64 p = (a.m >> 31) * (b.m >> 31);
  uint64_t u = uabs64(p);
  sf r;
  r.m = 0;  r.e = -SFE;
  if (!p) return r;
  return sfsh(p, a.e + b.e + 62, (u >> 61 != 0) + (u >> 62 != 0) - 1);
}

static INLINE sf sfsub(sf a, sf b) {
  int d;
  b.m = -b.m;
  if (!b.m) return a;
  if (!a.m) return b;
  { int sw = a.e < b.e;
    i64 hm = sw ? b.m : a.m, lm = sw ? a.m : b.m;
    int he = sw ? b.e : a.e, le = sw ? a.e : b.e;
    d = he - le;
    if (d > 62) { a.m = hm;  a.e = he;  return a; }
    return sfn62((hm >> 1) + (lm >> 1 >> d), he + 1); }
}

static INLINE sf sfinv(sf a) {
  return sfn(((i64) 1 << 62) / (a.m >> 30), -92 - a.e);
}

static INLINE int sfgt(sf a, sf b) {
  if (a.m <= 0 || b.m <= 0) return a.m > b.m;
  return a.e != b.e ? a.e > b.e : a.m > b.m;
}

static INLINE i64 sffix(sf a, int q, i64 lim) {
  int sh = a.e + q;
  if (!a.m || sh < -62) return 0;
  if (sh >= 0) return a.m < 0 ? -lim : lim;
  return cl64(a.m >> -sh, lim);
}

/*  A w = b for the symmetric A in m->A (lower triangle), by LDL' with a
    small ridge; w keeps its old value when the answer is out of range.
    Each entry of L starts as A's and has its terms taken off in the order
    of k as soon as column k is done, so the rows' chains run side by side
    and come out as they would one at a time.  */
#if !FM_AVX2
static void ldl(fl_mdl * m, const i64 * b, int n, i32 * w) {
  i64 (*A)[NA] = m->A, em = 1;
  sf (*L)[NA] = m->L, D[NA], y[NA], v, id, nreg, reg, dmin;
  int i, j, k;
  Fi(n, em = MAX(em, A[i][i]));
  reg = sfn(em, -RS);  dmin = sfn(em, -RS - 2);
  nreg = sfn(-reg.m, reg.e);
  Fj(n,
    L[j][j] = sfsub(sfn(A[j][j], 0), nreg);
    for (i = j + 1; i < n; i++) L[i][j] = sfn(A[i][j], 0));
  Fk(n,
    D[k] = sfgt(L[k][k], dmin) ? L[k][k] : dmin;
    id = sfinv(D[k]);
    for (i = k + 1; i < n; i++) L[i][k] = sfmul(L[i][k], id);
    for (j = k + 1; j < n; j++) {
      v = sfmul(L[j][k], D[k]);
      for (i = j; i < n; i++) L[i][j] = sfsub(L[i][j], sfmul(L[i][k], v));
    }
    D[k] = id);
  Fi(n, y[i] = sfn(b[i], 0));
  Fk(n, for (i = k + 1; i < n; i++) y[i] = sfsub(y[i], sfmul(L[i][k], y[k])));
  Fi(n, y[i] = sfmul(y[i], D[i]));
  for (i = n - 1; i >= 0; i--) {
    sf t = y[i];
    for (k = i + 1; k < n; k++) t = sfsub(t, sfmul(L[k][i], y[k]));
    y[i] = t;
  }
  Fi(n, if (y[i].m && y[i].e >= -51) return);
  Fi(n, w[i] = (i32) sffix(y[i], 16, (i64) 1 << 26));
}
#else
/*  The same four rows at a time: L by columns, mantissas and exponents
    apart.  Lanes above the diagonal or past n compute what is not used.  */
typedef struct { __m256i m, e; } sf4;

#define V1(x) _mm256_set1_epi64x(x)

static INLINE __m256i vsgn(__m256i x) {
  return _mm256_cmpgt_epi64(_mm256_setzero_si256(), x);
}

static INLINE __m256i vsra(__m256i x, __m256i n) {
  __m256i s = vsgn(x);
  return _mm256_xor_si256(_mm256_srlv_epi64(_mm256_xor_si256(x, s), n), s);
}

static INLINE __m256i vsra1(__m256i x) {
  __m256i s = vsgn(x);
  return _mm256_xor_si256(_mm256_srli_epi64(_mm256_xor_si256(x, s), 1), s);
}

static INLINE __m256i vabs64(__m256i x) {
  __m256i s = vsgn(x);
  return _mm256_sub_epi64(_mm256_xor_si256(x, s), s);
}

/*  ilog2 of each lane in [1, 2^63), from the exponents of its halves made
    into doubles, which hold them exactly.  */
static INLINE __m256i vilog(__m256i u) {
  const __m256i k = V1(0x4330000000000000);
  const __m256d kd = _mm256_castsi256_pd(k);
  __m256i hi = _mm256_srli_epi64(u, 32), lo = _mm256_and_si256(u, V1(0xFFFFFFFF));
  __m256i eh = _mm256_srli_epi64(_mm256_castpd_si256(_mm256_sub_pd(
                 _mm256_castsi256_pd(_mm256_or_si256(hi, k)), kd)), 52);
  __m256i el = _mm256_srli_epi64(_mm256_castpd_si256(_mm256_sub_pd(
                 _mm256_castsi256_pd(_mm256_or_si256(lo, k)), kd)), 52);
  return _mm256_blendv_epi8(_mm256_sub_epi64(eh, V1(990)),
                            _mm256_sub_epi64(el, V1(1022)),
                            _mm256_cmpeq_epi64(hi, _mm256_setzero_si256()));
}

/*  sfsh on four lanes, s at most 1; z marks the lanes that are zero.  */
static INLINE sf4 vsh(__m256i m, __m256i e, __m256i s, __m256i z) {
  sf4 r;
  __m256i up = _mm256_sllv_epi64(m, _mm256_sub_epi64(_mm256_setzero_si256(), s));
  __m256i dn = vsra1(m);
  e = _mm256_add_epi64(e, s);
  z = _mm256_or_si256(z, _mm256_cmpgt_epi64(V1(-SFE), e));
  e = _mm256_blendv_epi8(e, V1(SFE), _mm256_cmpgt_epi64(e, V1(SFE)));
  r.m = _mm256_andnot_si256(z, _mm256_blendv_epi8(up, dn,
          _mm256_cmpgt_epi64(s, _mm256_setzero_si256())));
  r.e = _mm256_blendv_epi8(e, V1(-SFE), z);
  return r;
}

/*  a times b, given b's half mantissa in every lane and b.e + 62.  */
static INLINE sf4 vmul(sf4 a, __m256i bh, __m256i be) {
  __m256i p = _mm256_mul_epi32(_mm256_srli_epi64(a.m, 31), bh);
  __m256i u = vabs64(p);
  __m256i s = _mm256_sub_epi64(_mm256_sub_epi64(V1(-1),
                _mm256_cmpgt_epi64(u, V1(((i64) 1 << 61) - 1))),
                _mm256_cmpgt_epi64(u, V1(((i64) 1 << 62) - 1)));
  return vsh(p, _mm256_add_epi64(a.e, be), s,
             _mm256_cmpeq_epi64(p, _mm256_setzero_si256()));
}

static INLINE sf4 vsub(sf4 a, sf4 b) {
  const __m256i z = _mm256_setzero_si256();
  __m256i bm = _mm256_sub_epi64(z, b.m), sw = _mm256_cmpgt_epi64(b.e, a.e);
  __m256i hm = _mm256_blendv_epi8(a.m, bm, sw), lm = _mm256_blendv_epi8(bm, a.m, sw);
  __m256i he = _mm256_blendv_epi8(a.e, b.e, sw), le = _mm256_blendv_epi8(b.e, a.e, sw);
  __m256i d = _mm256_sub_epi64(he, le), sum, k;
  sf4 r;
  sum = _mm256_add_epi64(vsra1(hm), vsra(lm, _mm256_add_epi64(d, V1(1))));
  r = vsh(sum, _mm256_add_epi64(he, V1(1)),
          _mm256_sub_epi64(vilog(vabs64(sum)), V1(62)), _mm256_cmpeq_epi64(sum, z));
  k = _mm256_cmpgt_epi64(d, V1(62));
  r.m = _mm256_blendv_epi8(r.m, hm, k);  r.e = _mm256_blendv_epi8(r.e, he, k);
  k = _mm256_cmpeq_epi64(a.m, z);
  r.m = _mm256_blendv_epi8(r.m, bm, k);  r.e = _mm256_blendv_epi8(r.e, b.e, k);
  k = _mm256_cmpeq_epi64(bm, z);
  r.m = _mm256_blendv_epi8(r.m, a.m, k);  r.e = _mm256_blendv_epi8(r.e, a.e, k);
  return r;
}

static INLINE sf4 vld(const i64 * m, const i64 * e) {
  sf4 r;
  r.m = _mm256_loadu_si256((const void *) m);
  r.e = _mm256_loadu_si256((const void *) e);
  return r;
}

static INLINE void vst(i64 * m, i64 * e, sf4 a) {
  _mm256_storeu_si256((void *) m, a.m);
  _mm256_storeu_si256((void *) e, a.e);
}

static INLINE sf sfat(const i64 * m, const i64 * e, int i) {
  sf r;
  r.m = m[i];  r.e = (int) e[i];
  return r;
}

static void ldl(fl_mdl * m, const i64 * b, int n, i32 * w) {
  i64 (*A)[NA] = m->A, (*Um)[NA + 4] = m->Um, (*Ue)[NA + 4] = m->Ue,
      * ym = m->ym, * ye = m->ye, em = 1;
  sf D[NA], y[NA], v, id, nreg, reg, dmin, t;
  __m256i vh, ve, ix;
  int i, j, k, n4 = (n + 3) & ~3;
  Fi(n, em = MAX(em, A[i][i]));
  reg = sfn(em, -RS);  dmin = sfn(em, -RS - 2);
  nreg = sfn(-reg.m, reg.e);
  Fj(n,
    t = sfsub(sfn(A[j][j], 0), nreg);
    Um[j][j] = t.m;  Ue[j][j] = t.e;
    for (i = j + 1; i < n; i++) {
      t = sfn(A[i][j], 0);
      Um[j][i] = t.m;  Ue[j][i] = t.e;
    }
    for (i = n; i < n4; i++) { Um[j][i] = 0;  Ue[j][i] = -SFE; });
  Fk(n,
    t = sfat(Um[k], Ue[k], k);
    D[k] = sfgt(t, dmin) ? t : dmin;
    id = sfinv(D[k]);
    vh = V1(id.m >> 31);  ve = V1(id.e + 62);
    for (i = (k + 1) & ~3; i < n4; i += 4)
      vst(Um[k] + i, Ue[k] + i, vmul(vld(Um[k] + i, Ue[k] + i), vh, ve));
    for (j = k + 1; j < n; j++) {
      v = sfmul(sfat(Um[k], Ue[k], j), D[k]);
      vh = V1(v.m >> 31);  ve = V1(v.e + 62);
      for (i = j & ~3; i < n4; i += 4)
        vst(Um[j] + i, Ue[j] + i, vsub(vld(Um[j] + i, Ue[j] + i),
                                       vmul(vld(Um[k] + i, Ue[k] + i), vh, ve)));
    }
    D[k] = id);
  Fi(n, t = sfn(b[i], 0);  ym[i] = t.m;  ye[i] = t.e);
  for (i = n; i < n4; i++) { ym[i] = 0;  ye[i] = -SFE; }
  Fk(n,
    vh = V1(ym[k] >> 31);  ve = V1(ye[k] + 62);
    for (i = (k + 1) & ~3; i < n4; i += 4) {
      sf4 o = vld(ym + i, ye + i),
          r = vsub(o, vmul(vld(Um[k] + i, Ue[k] + i), vh, ve));
      ix = _mm256_cmpgt_epi64(_mm256_add_epi64(V1(i), _mm256_set_epi64x(3, 2, 1, 0)),
                              V1(k));
      r.m = _mm256_blendv_epi8(o.m, r.m, ix);
      r.e = _mm256_blendv_epi8(o.e, r.e, ix);
      vst(ym + i, ye + i, r);
    });
  Fi(n, y[i] = sfmul(sfat(ym, ye, i), D[i]));
  for (i = n - 1; i >= 0; i--) {
    t = y[i];
    for (k = i + 1; k < n; k++) t = sfsub(t, sfmul(sfat(Um[i], Ue[i], k), y[k]));
    y[i] = t;
  }
  Fi(n, if (y[i].m && y[i].e >= -51) return);
  Fi(n, w[i] = (i32) sffix(y[i], 16, (i64) 1 << 26));
}
#endif

static void ols_solve(fl_mdl * m, ols * o) {
  i64 (*A)[NA] = m->A, b[NA];
  int n = o->n, x = o->m, i, j;
  Fi(n,
    const i64 * h = o->rh[(o->rp + n - 1 - i) % n];
    for (j = i; j < n; j++) A[j][i] = h[j - i];
    b[i] = o->r[i + 1]);
  Fj(x,
    Fi(n, A[n + j][i] = o->c[j][i]);
    Fi(j + 1, A[n + j][n + i] = o->g[j][i]);
    b[n + j] = o->bx[j]);
  ldl(m, b, n + x, o->w);
}

/*  c[k] += u[k] v - c[k] / 2^fs, the sums the solves are made of.  */
static INLINE void decay(i64 * c, const i32 * u, i32 v, int n, int fs) {
  int k = 0;
#if FM_AVX2
  __m256i vv = _mm256_set1_epi64x(v), z = _mm256_setzero_si256(), x, t;
  __m128i sh = _mm_cvtsi32_si128(fs);
  for (; k + 4 <= n; k += 4) {
    x = _mm256_loadu_si256((const void *) (c + k));
    t = _mm256_cmpgt_epi64(z, x);
    t = _mm256_xor_si256(_mm256_srl_epi64(_mm256_xor_si256(x, t), sh), t);
    x = _mm256_add_epi64(x, _mm256_sub_epi64(_mm256_mul_epi32(
          _mm256_cvtepi32_epi64(_mm_loadu_si128((const void *) (u + k))), vv),
          t));
    _mm256_storeu_si256((void *) (c + k), x);
  }
#endif
  for (; k < n; k++) c[k] += (i64) u[k] * v - (c[k] >> fs);
}

static void ols_upd(fl_mdl * m, ols * o, const i32 * h, const i32 * g) {
  int n = o->n, x = o->m, j, v = h[0], fs = o->fs;
  Fj(x,
    decay(o->c[j], h + 1, g[j], n, fs);
    decay(o->g[j], g, g[j], j + 1, fs));
  decay(o->bx, g, v, x, fs);
  memcpy(o->rh[o->rp], o->r, (sz) (n + 1) * sizeof (i64));
  o->rp = (o->rp + 1) % n;
  decay(o->r, h, v, n + 1, fs);
  if (++o->cnt >= 1 << o->kk) { o->cnt = 0;  ols_solve(m, o); }
}

static INLINE i64 ols_pred(const ols * o, const i32 * h, const i32 * g) {
  i64 p = 0;
  int j;
  Fj(o->n, p += (i64) o->w[j] * h[j]);
  Fj(o->m, p += (i64) o->w[o->n + j] * g[j]);
  return p;
}

static void gls_upd(fl_mdl * m, gls * g, const i32 * u, i32 x) {
  int i, j, n = g->n;
  i64 b[GN];
  Fi(n,
    Fj(i + 1, g->r[i][j] += (i64) u[i] * u[j] - (g->r[i][j] >> GFS));
    g->b[i] += (i64) u[i] * x - (g->b[i] >> GFS));
  if (++g->cnt < 1 << g->k) return;
  g->cnt = 0;
  Fi(n, Fj(i + 1, m->A[i][j] = g->r[i][j]);  b[i] = g->b[i]);
  ldl(m, b, n, g->w);
}

static INLINE i64 gls_pred(const gls * g, const i32 * u) {
  i64 p = 0;
  int i;
  Fi(g->n, p += (i64) g->w[i] * u[i]);
  return p >> 16;
}

static INLINE int vdot(const i16 * w, const i16 * h, int n) {
  int j;
#if FM_AVX2
  __m256i t = _mm256_setzero_si256();
  __m128i u;
  for (j = 0; j + 16 <= n; j += 16)
    t = _mm256_add_epi32(t, _mm256_madd_epi16(
          _mm256_loadu_si256((const void *) (w + j)),
          _mm256_loadu_si256((const void *) (h + j))));
  u = _mm_add_epi32(_mm256_castsi256_si128(t), _mm256_extracti128_si256(t, 1));
  if (j < n)
    u = _mm_add_epi32(u, _mm_madd_epi16(_mm_loadu_si128((const void *) (w + j)),
                                        _mm_loadu_si128((const void *) (h + j))));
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

static INLINE int vupd(i16 * w, const i16 * d, const i16 * h, int n, int sg) {
  int j;
#if FM_AVX2
  __m256i k = _mm256_set1_epi16((short) sg), t = _mm256_setzero_si256(), x;
  __m128i u, y;
  for (j = 0; j + 16 <= n; j += 16) {
    x = _mm256_add_epi16(_mm256_loadu_si256((const void *) (w + j)),
          _mm256_mullo_epi16(_mm256_loadu_si256((const void *) (d + j)), k));
    _mm256_storeu_si256((void *) (w + j), x);
    t = _mm256_add_epi32(t, _mm256_madd_epi16(x,
          _mm256_loadu_si256((const void *) (h + j))));
  }
  u = _mm_add_epi32(_mm256_castsi256_si128(t), _mm256_extracti128_si256(t, 1));
  if (j < n) {
    y = _mm_add_epi16(_mm_loadu_si128((const void *) (w + j)),
          _mm_mullo_epi16(_mm_loadu_si128((const void *) (d + j)),
                          _mm256_castsi256_si128(k)));
    _mm_storeu_si128((void *) (w + j), y);
    u = _mm_add_epi32(u, _mm_madd_epi16(y, _mm_loadu_si128((const void *) (h + j))));
  }
  u = _mm_add_epi32(u, _mm_shuffle_epi32(u, 0x4E));
  u = _mm_add_epi32(u, _mm_shuffle_epi32(u, 0xB1));
  return _mm_cvtsi128_si32(u);
#elif FM_SSE2
  __m128i k = _mm_set1_epi16((short) sg), t = _mm_setzero_si128(), x;
  for (j = 0; j < n; j += 8) {
    x = _mm_add_epi16(_mm_loadu_si128((const void *) (w + j)),
          _mm_mullo_epi16(_mm_loadu_si128((const void *) (d + j)), k));
    _mm_storeu_si128((void *) (w + j), x);
    t = _mm_add_epi32(t, _mm_madd_epi16(x, _mm_loadu_si128((const void *) (h + j))));
  }
  t = _mm_add_epi32(t, _mm_shuffle_epi32(t, 0x4E));
  t = _mm_add_epi32(t, _mm_shuffle_epi32(t, 0xB1));
  return _mm_cvtsi128_si32(t);
#else
  u32 t = 0;
  Fj(n, w[j] = (i16) (w[j] + d[j] * sg);  t += (u32) (w[j] * h[j]));
  return (int) t;
#endif
}

#if !FM_AVX2
static void nl_init(nlf * f, int n, int sh) {
  f->n = n;  f->sh = sh;  f->q = NNWIN;  f->avg = 0;  f->dt = 0;
  f->w = xcalloc((sz) n, sizeof (i16));
  f->h = xcalloc((sz) (NNWIN + n), sizeof (i16));
  f->ad = xcalloc((sz) (NNWIN + n), sizeof (i16));
}

static void nl_free(nlf * f) { xfree(f->w);  xfree(f->h);  xfree(f->ad); }

#endif

static INLINE int nl_pred(const nlf * f) {
  return (int) (((i64) f->dt + (1 << (f->sh - 1))) >> f->sh);
}

static INLINE void nl_upd(nlf * f, int u, int r) {
  int q = f->q, p = q, au = ABS(u), c, sg = (r > 0) - (r < 0);
  c = au > 3 * f->avg ? 32 : 3 * au > 4 * f->avg ? 16 : au ? 8 : 0;
  f->avg += (au - f->avg) / 16;
  if (!q) {
    memcpy(f->h + NNWIN, f->h, (sz) f->n * sizeof (i16));
    memcpy(f->ad + NNWIN, f->ad, (sz) f->n * sizeof (i16));
    q = NNWIN;
  }
  f->q = --q;
  f->h[q] = (i16) CLAMP(u, -32768, 32767);
  f->dt = sg ? vupd(f->w, f->ad + p, f->h + q, f->n, sg)
             : vdot(f->w, f->h + q, f->n);
  f->ad[q] = (i16) (u > 0 ? c : -c);
  f->ad[q + 1] = (i16) (f->ad[q + 1] >> 1);
  f->ad[q + 2] = (i16) (f->ad[q + 2] >> 1);
  f->ad[q + 8] = (i16) (f->ad[q + 8] >> 1);
}

#if !FM_AVX2
static void rcm_init(rcm * r) {
  int i, j, k;
  memset(r, 0, sizeof *r);
  Fi(NQ, Fj(NB, Fk(NI, r->mw[i][j][k] = k < 5 ? 65536 / 4 : 0)));
  Fi(NQ, Fj(NB, Fk(33, r->apm[i][j][k] =
    (u16) (acm_squash(CLAMP(k * 128 - 2048, -2047, 2047)) * 16))));
}

fl_mdl * fl_mdl_new(const fl_cfg * c, int nch, int nsh) {
  fl_mdl * m = xcalloc(1, sizeof *m);
  int i, k;
  m->c = *c;  m->nch = nch;  m->nsh = nsh;  m->sc = nsh;
  Fk(nch,
    chs * s = m->ch + k;
    s->o.n = c->on;  s->o.m = nch > 1 ? c->om : 0;
    s->o.kk = c->kk;  s->o.fs = c->fs;
    s->o2.n = !c->o2 ? 0 : c->o2 >> 4 ? 4 * (c->o2 >> 4) : c->on;
    s->o2.m = MIN(s->o.m, s->o2.n);
    s->o2.kk = c->kk;  s->o2.fs = c->o2 & 15;
    s->g.n = c->gn + (c->gn && c->o2);  s->g.k = c->gk;
    if (c->gn) s->g.w[0] = 65536;
    Fi(3, if (c->nn[i]) nl_init(s->f + i, c->nn[i], c->ns[i])));
  rcm_init(&m->r);
#if defined(HAVE_AVX2)
  m->avx = blr_cpu_avx2();
#endif
  return m;
}

void fl_mdl_free(fl_mdl * m) {
  int i, k;
  if (!m) return;
  Fk(m->nch, Fi(3, if (m->ch[k].f[i].n) nl_free(m->ch[k].f + i)));
  xfree(m);
}

#endif

static INLINE int qlog(i32 e) {
  u32 v = (u32) e + 1, b = blr_ilog(v);
  int q = b < 2 ? 0 : (int) (2 * b - 3 + (v >> (b - 2) & 1));
  return MIN(q, NQ - 1);
}

static INLINE int mixbit(fl_rc * c, u32 ** cs, int nc, i32 * w, u16 * apm,
                         int bit) {
  int st[NI], p, err, i, d;
  i64 dot = 0;
  Fi(nc, st[i] = acm_str[(65536 - rc_packed_prob(*cs[i])) >> 4]);
  st[nc] = 256;
  Fi(nc + 1, dot += (i64) w[i] * st[i]);
  d = (int) cl64(dot >> 16, 2047);
  p = acm_squash(d);
  if (apm) {
    u32 u = (u32) (d + 2048), k = u >> 7, a = u & 127;
    int pa = (int) ((apm[k] * (128 - a) + apm[k + 1] * a) >> 11);
    int pf = (p * 3 + pa + 2) >> 2;
    bit = fl_bitp(c, (u32) CLAMP(65536 - pf * 16, 32, 65504), bit);
    { int t = bit ? 65535 : 0;
      apm[k] = (u16) (apm[k] + ((t - apm[k]) * (128 - (int) a) >> 13));
      apm[k + 1] = (u16) (apm[k + 1] + ((t - apm[k + 1]) * (int) a >> 13)); }
  } else bit = fl_bitp(c, (u32) CLAMP(65536 - p * 16, 32, 65504), bit);
  err = ((bit << 12) - p) * 2;
  Fi(nc + 1, w[i] = CLAMP(w[i] + ((st[i] * err) >> 14), -WMX, WMX));
  Fi(nc, *cs[i] = rc_adapt_packed(*cs[i], i ? 255 : FL_LIM, bit));
  return bit;
}

static INLINE int cbit(fl_rc * c, u32 * s, int bit) {
  return fl_bit(c, s, bit);
}

#if FM_AVX2
i32 FM_SAMPLE(fl_mdl * m, fl_rc * rc, int ch, int t, fl_hint hint, i32 x,
              int bps);
#elif defined(HAVE_AVX2)
i32 fl_mdl_sample_avx2(fl_mdl * m, fl_rc * rc, int ch, int t, fl_hint hint,
                       i32 x, int bps);
#endif

/*  One sample of channel ch: coded as (x >> t) unless the hint is exact;
    every filter then learns it.  */
#if !FM_AVX2
static INLINE
#endif
i32 FM_SAMPLE(fl_mdl * m, fl_rc * rc, int ch, int t, fl_hint hint, i32 x,
              int bps) {
  chs * s = m->ch + ch;
  ols * o = &s->o;
  rcm * r = &m->r;
  const i32 * h = s->hx + s->pos;
  const i32 * g = NULL;
  i32 gu[GN];
  i64 po, po2;
  int j, base, P16, P, f, fl, e = 0, a = 0, b = 0, pn[3], u, sg = 0,
      sc = m->sc, q1 = qlog(s->ef), q2 = qlog(s->es), q3 = qlog(s->eu),
      lo = -(1 << (bps - 1 - t)), hi = (1 << (bps - 1 - t)) - 1, v, pb;
  if (o->m) {
    int rf = ch ? ch - 1 : 1;
    g = m->ch[rf].hx + m->ch[rf].pos;
  }
  po = o->n ? ols_pred(o, h, g) : (i64) h[0] * 65536;
  po = cl64(po, (i64) 1 << 40);
  po2 = s->o2.n ? cl64(ols_pred(&s->o2, h, g), (i64) 1 << 40) : po;
  base = (int) CLAMP((po + 32768) >> 16, -(1 << 25), 1 << 25);
  P16 = (int) (po >> 12);
  Fj(3, pn[j] = s->f[j].n ? nl_pred(s->f + j) * (1 << m->nsh) : 0;
        P16 += pn[j] * 16);
  if (s->g.n) {
    gu[0] = P16 >> sc;  gu[1] = (int) (po >> 12) >> sc;
    gu[2] = h[0] * 16 >> sc;  gu[3] = h[1] * 16 >> sc;
    gu[4] = (hint.on ? (int) CLAMP(hint.v * 16, -(1 << 29), 1 << 29) : P16)
            >> sc;
    gu[5] = (int) (po2 >> 12) >> sc;
    P16 = (int) cl64(gls_pred(&s->g, gu) * ((i64) 1 << sc), (i64) 1 << 29);
  }
  pb = P16;
  if (hint.on == 2) v = (int) hint.v >> t;
  else {
    int pv16 = P16 >> t, dq, cx;
    P = (pv16 + 8) >> 4;
    P = CLAMP(P, lo, hi);
    f = CLAMP(pv16 - 16 * P, -127, 127);
    fl = f < 0;
    if (hint.on) {
      i64 dd = hint.v * 16 - P16;
      dd = (dd < 0 ? -dd : dd) >> t >> 4;
      dq = MIN((int) blr_ilog64((uint64_t) dd), 15);
    } else dq = 0;
    cx = MIN((int) blr_ilog((u32) s->fe >> t >> 5), 15);
    if (!rc->d) {
      v = x >> t;
      e = v - P;
      if (fl) e = -e;
      a = ABS(e);
      b = (int) blr_ilog((u32) a);
    }
    FL_SITE(P_LLEN);
    { u32 node = 1, * cs[5];
      int nc = 5, l = 0, hb = NB;
      while (hb - l > 1) {
        int mid = l + (hb - l) / 2, bit;
        cs[0] = &r->bt[q1][node];
        cs[1] = &r->b1[q2][MIN(s->b1, NB - 1)][node];
        cs[2] = &r->b2[q3][MIN((int) blr_ilog((u32) ABS(f)), 15)][node];
        cs[3] = &r->b3[dq][q1 >> 2][node];
        cs[4] = &r->b4[hint.on != 0][cx][q1 >> 2][node];
        bit = mixbit(rc, cs, nc, r->mw[q1][node],
                     m->c.sse ? r->apm[q1][node] : NULL, b >= mid);
        if (bit) l = mid; else hb = mid;
        node = node * 2 + (u32) bit;
      }
      b = l; }
    if (rc->d) FATAL_UNLESS(b <= bps + 2 - t, "corrupt FLAC sample");
    FL_SITE(P_LMANT);
    if (b > 1) {
      int nb = b - 1, vv = 2, bit;
      bit = cbit(rc, &r->mt[b][q1][0], a >> (nb - 1) & 1);
      vv += bit;
      if (nb > 1) {
        bit = cbit(rc, &r->mt[b][q1][2 + bit], a >> (nb - 2) & 1);
        vv = vv * 2 + bit;
        if (nb > 2)
          vv = (int) ((u32) vv << (nb - 2) |
                      (u32) fl_raw(rc, (u32) a & ((1u << (nb - 2)) - 1),
                                   nb - 2));
      }
      a = vv;
    } else a = b;
    FL_SITE(P_LSIGN);
    if (a) sg = cbit(rc, &r->sg[MIN(b, 7)][MIN(ABS(f) >> 3, 15)][s->s1],
                     e < 0);
    e = sg ? -a : a;
    if (fl) e = -e;
    v = P + e;
    if (rc->d) v = CLAMP(v, lo, hi);
    b = (int) blr_ilog((u32) a);
    { int a32 = MIN(a, 1 << 25) * 32;
      s->ef += (a32 - s->ef) >> 2;
      s->es += (a32 - s->es) >> 4;
      s->eu += (a32 - s->eu) >> 7; }
    s->b1 = b;
  }
  x = (i32) ((u32) v << t);
  { i32 d = x * 16 - pb;
    s->s1 = d > 8 ? 1 : d < -8 ? 2 : 0; }
  if (hint.on) {
    i64 d = x - hint.v;
    d = ABS(d);
    s->fe += (int) ((MIN(d, 1 << 24) * 32 - s->fe) >> 4);
  }
  m->cur[ch] = x;
  s->pos = (s->pos + HN - 1) & (HN - 1);
  s->hx[s->pos] = s->hx[s->pos + HN] = x;
  h = s->hx + s->pos;
  if (o->n) ols_upd(m, o, h, g);
  if (s->o2.n) ols_upd(m, &s->o2, h, g);
  u = (x - base) >> m->nsh;
  Fj(3, if (s->f[j].n) {
    int pj = pn[j] >> m->nsh;
    nl_upd(s->f + j, u, u - pj);
    u -= pj;
  });
  if (s->g.n) gls_upd(m, &s->g, gu, x * 16 >> sc);
  return x;
}

#if !FM_AVX2
i32 fl_mdl_sample(fl_mdl * m, fl_rc * rc, int ch, int t, fl_hint hint, i32 x,
                  int bps) {
#if defined(HAVE_AVX2)
  if (m->avx) return fl_mdl_sample_avx2(m, rc, ch, t, hint, x, bps);
#endif
  return sample(m, rc, ch, t, hint, x, bps);
}

void fl_mdl_known(fl_mdl * m, int ch, i32 x) {
  fl_hint h;
  h.on = 2;  h.v = x;
  fl_mdl_sample(m, NULL, ch, 0, h, x, 24);
}
#endif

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

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize ("peel-loops")
#endif

#include "vorbis/xc.h"

#if defined(BLR_CM_AVX2)
#include <immintrin.h>
#define XK(n) n##_avx2
#define LD4(p) _mm256_loadu_si256((const __m256i *) (const void *) (p))
#define SD4(p, v) _mm256_storeu_si256((__m256i *) (void *) (p), v)
#elif defined(BLR_CM_SSE2)
#include <emmintrin.h>
#define XK(n) n##_sse2
#endif
#if defined(BLR_CM_AVX2) || defined(BLR_CM_SSE2)
#define XK_VEC
#define LD(p) _mm_loadu_si128((const __m128i *) (const void *) (p))
#define SD(p, v) _mm_storeu_si128((__m128i *) (void *) (p), v)
#else
#define XK(n) n##_scalar
#endif

#define XR_SKIP  3999
#define XF_RATE  2
#define XS_RAMP  8
#define XC_HRD   8
#define XX_HIT   96
#define XK_FAR   (1 << 30)
#define XK_SAME  3
#define XC_SG(v) ((u32) ((v) < 0) + 2 * (u32) ((v) > 0))
#define XC_AG(a, b) ((a) && (b) ? 1u + (u32) (((a) < 0) != ((b) < 0)) : 0u)

static const u32 CFN[4] = { 0, 21845, 43690, 65536 };

static INLINE i32 dot(const i16 * a, const i16 * b, int n) {
  int i;
#if defined(BLR_CM_AVX2)
  __m256i y = _mm256_setzero_si256();
  __m128i x;
  for (i = 0; i + 16 <= n; i += 16)
    y = _mm256_add_epi32(y, _mm256_madd_epi16(LD4(a + i), LD4(b + i)));
  x = _mm_add_epi32(_mm256_castsi256_si128(y), _mm256_extracti128_si256(y, 1));
  if (i < n) x = _mm_add_epi32(x, _mm_madd_epi16(LD(a + i), LD(b + i)));
  x = _mm_add_epi32(x, _mm_shuffle_epi32(x, 0x4E));
  x = _mm_add_epi32(x, _mm_shuffle_epi32(x, 0xB1));
  return _mm_cvtsi128_si32(x);
#elif defined(BLR_CM_SSE2)
  __m128i x = _mm_setzero_si128();
  for (i = 0; i < n; i += 8)
    x = _mm_add_epi32(x, _mm_madd_epi16(LD(a + i), LD(b + i)));
  x = _mm_add_epi32(x, _mm_shuffle_epi32(x, 0x4E));
  x = _mm_add_epi32(x, _mm_shuffle_epi32(x, 0xB1));
  return _mm_cvtsi128_si32(x);
#else
  u32 s = 0;
  Fi(n, s += (u32) (a[i] * b[i]));
  return (i32) s;
#endif
}

static INLINE void train(i16 * w, const i16 * x, int e, int n) {
  int i;
#if defined(BLR_CM_AVX2)
  const __m256i ee = _mm256_set1_epi16((short) e), one = _mm256_set1_epi16(1);
  for (i = 0; i + 16 <= n; i += 16) {
    __m256i s = _mm256_slli_epi16(LD4(x + i), 4),
            d = _mm256_adds_epi16(_mm256_mulhi_epi16(s, ee), one);
    SD4(w + i, _mm256_adds_epi16(LD4(w + i), _mm256_srai_epi16(d, 1)));
  }
  if (i < n) {
    __m128i s = _mm_slli_epi16(LD(x + i), 4),
            d = _mm_adds_epi16(_mm_mulhi_epi16(s, _mm256_castsi256_si128(ee)),
                               _mm256_castsi256_si128(one));
    SD(w + i, _mm_adds_epi16(LD(w + i), _mm_srai_epi16(d, 1)));
  }
#elif defined(BLR_CM_SSE2)
  __m128i ee = _mm_set1_epi16((short) e), one = _mm_set1_epi16(1);
  for (i = 0; i < n; i += 8) {
    __m128i s = _mm_slli_epi16(LD(x + i), 4),
            d = _mm_srai_epi16(_mm_adds_epi16(_mm_mulhi_epi16(s, ee), one), 1);
    SD(w + i, _mm_adds_epi16(LD(w + i), d));
  }
#else
  Fi(n,
    int v = w[i] + ((((i16) (x[i] * 16) * e >> 16) + 1) >> 1);
    w[i] = (i16) CLAMP(v, -32768, 32767));
#endif
}

static INLINE int rate(const u16 * t, u16 * n) {
  const int r = t[*n / XL_STEP];
  *n = (u16) (*n + (*n < XL_N * XL_STEP - 1));
  return r;
}

static INLINE int rbit(vbx * m, int bit, u32 * const * l, i16 * st, int node,
                       int prior, const u32 * cs, int cf) {
  i16 * w[XC_NM];
  i32 * wf = m->wf[cf];
  u32 * c[XC_NC], v[XC_NC], i1 = 0, i2 = 0, i3 = 0, p0 = (u32) XC_SQ(prior);
  int s[XC_NM], er[XC_NM], fs, pr, q, tgt, e, i, any = 0;
  Fi(XC_NM, w[i] = m->w + ((sz) i * XC_NSEL + cs[i]) * XC_NI);
  Fi(XC_NC,
    u32 n;
    c[i] = l[i] + node;  v[i] = *c[i];  n = v[i] & 65535;
    st[i] = (i16) (prior + ((cm_str16[v[i] >> 16] - prior) *
                            (int) CFN[MIN(n, 3)] >> 16)));
  st[5] = (i16) prior;
  Fi(XC_NM,
    s[i] = dot(st, w[i], XC_NI) >> 14;  s[i] = CLAMP(s[i], -2047, 2047));
  fs = (int) (((int64_t) s[0] * wf[0] + (int64_t) s[1] * wf[1] +
               (int64_t) 256 * wf[2]) >> 16);
  fs = CLAMP(fs, -2047, 2047);
  pr = XC_SQ(fs);
  q = (pr + vbx_apm(m->ap[0], fs, cs[0] & (XC_AP0 - 1), &i1) +
       vbx_apm(m->ap[1], fs, (cs[1] & 1023) * 16 + (u32) node, &i2) +
       vbx_apm(m->ap[2], fs, (cs[2] & 1023) * 16 + (u32) node, &i3)) >> 2;
  bit = vbx_code(m, bit, (u32) CLAMP(q, 32, 65504));
  q = bit << 16;  tgt = q - bit;
  Fi(XC_NM,
    const int r = rate(m->rr, m->wn + i * XC_NSEL + cs[i]);
    e = q - XC_SQ(s[i]);
    er[i] = (u32) (e + XR_SKIP) > 2 * (u32) XR_SKIP ? (e >> 1) * r >> 8 : 0;
    any |= er[i]);
  if (any) Fi(XC_NM, train(w[i], st, er[i], XC_NI));
  e = ((q - pr) >> 4) * XF_RATE;
  Fi(XC_NM, wf[i] += s[i] * e >> 14);
  wf[XC_NM] += 256 * e >> 14;
  vbx_apu(m->ap[0], i1, tgt);  vbx_apu(m->ap[1], i2, tgt);
  vbx_apu(m->ap[2], i3, tgt);
  Fi(XC_NC, *c[i] = vbx_upc(v[i], (u32) tgt, p0, (u32) XC_CLIM));
  return bit;
}

static INLINE int sbit(vbx * m, int bit, int prior, const u32 * cx, int nc,
                       u32 sel, u32 sel2, u32 acx, i16 * st) {
  i16 * w = m->ws + (sz) sel * XC_SNI, * w2 = m->ws + (sz) sel2 * XC_SNI;
  u32 * sp[XC_SNC], p0 = (u32) XC_SQ(prior), ai = 0;
  int s, s2, fs, p, r, r2, i;
  Fi(nc,
    int n, x;
    sp[i] = m->sg + ((sz) i << XC_SGB) + (cx[i] >> (32 - XC_SGB));
    n = (int) (*sp[i] & 65535);  x = cm_str16[*sp[i] >> 16];
    st[i] = (i16) (n >= XS_RAMP ? x : prior + (x - prior) * n / XS_RAMP));
  st[XC_SNC] = (i16) prior;
  s = dot(st, w, XC_SNI) >> 14;  s = CLAMP(s, -2047, 2047);
  if (sel2 == sel) {
    p = XC_SQ(s);
    bit = vbx_code(m, bit, (u32) p);
    r = rate(m->rs, m->wsn + sel);
    train(w, st, (((bit << 16) - p) * r) >> 12, XC_SNI);
  } else {
    s2 = dot(st, w2, XC_SNI) >> 14;  s2 = CLAMP(s2, -2047, 2047);
    fs = (s + s2) >> 1;  p = XC_SQ(fs);
    if (acx != XC_SAP) p = (p + vbx_apm(m->sa, fs, acx, &ai)) >> 1;
    bit = vbx_code(m, bit, (u32) CLAMP(p, 32, 65504));
    r = rate(m->rs, m->wsn + sel);  r2 = rate(m->rs, m->wsn + sel2);
    train(w, st, (((bit << 16) - XC_SQ(s)) * r) >> 12, XC_SNI);
    train(w2, st, (((bit << 16) - XC_SQ(s2)) * r2) >> 12, XC_SNI);
    if (acx != XC_SAP) vbx_apu(m->sa, ai, (bit << 16) - bit);
  }
  Fi(nc, *sp[i] = vbx_upc(*sp[i], bit ? 65535u : 0u, p0, XC_SLIM));
  return bit;
}

static INLINE int sad(const u8 * a, const u8 * b) {
  int i;
#if defined(XK_VEC)
  __m128i s = _mm_setzero_si128();
  for (i = 0; i < XK_SG; i += 16)
    s = _mm_add_epi64(s, _mm_sad_epu8(LD(a + i), LD(b + i)));
  return _mm_cvtsi128_si32(s) + _mm_cvtsi128_si32(_mm_srli_si128(s, 8));
#else
  int s = 0;
  Fi(XK_SG, s += ABS((int) a[i] - (int) b[i]));
  return s;
#endif
}

static INLINE int far(const u16 * a, const u16 * b) {
#if defined(XK_VEC)
  __m128i x = LD(a), y = LD(b),
          d = _mm_or_si128(_mm_subs_epu16(x, y), _mm_subs_epu16(y, x));
  d = _mm_madd_epi16(d, _mm_set1_epi16(1));
  d = _mm_add_epi32(d, _mm_shuffle_epi32(d, 0x4E));
  d = _mm_add_epi32(d, _mm_shuffle_epi32(d, 0xB1));
  return _mm_cvtsi128_si32(d);
#else
  int i, s = 0;
  Fi(XK_CG, s += ABS((int) a[i] - (int) b[i]));
  return s;
#endif
}

static HOT int XK(find)(vbx * m, const u8 * sg, const u8 * sc, int prefer,
                        int K, int * ref, int * sco) {
  int i, j, k = 0, worst = XK_FAR;
  for (i = m->nh - 1; i >= m->hlo; i--) {
    const int h = i & (XK_HMAX - 1);
    int d;
    if (worst <= XK_SAME && (prefer < 0 || i < prefer)) break;
    if (m->hp[h].kind != m->kind || m->hp[h].nch != m->nch) continue;
    if (m->credit <= 0) break;
    m->credit--;
    d = sc && i > m->fstop ? m->hd[h]
      : XK_BOUND | far(m->kcg, m->cg + (sz) h * XK_CG);
    if (d & XK_BOUND) {
      d &= XK_BOUND - 1;
      if (d * 4 >= worst) {
        if (!sc) m->hd[h] = (u16) (d | XK_BOUND);
        continue;
      }
      d = sad(sg, m->sig + (sz) h * XK_SG);
      if (!sc) m->hd[h] = (u16) d;
    }
    if (sc) {
      if ((d + far(m->kcg + XK_CG, m->cgc + (sz) h * XK_CG)) * 4 >= worst)
        continue;
      d += sad(sc, m->sic + (sz) h * XK_SG);
    }
    d = d * 4 + (i != prefer ? XK_SAME : 0);
    if (k < K || d < worst) {
      if (k < K) k++;
      for (j = k - 1; j > 0 && sco[j - 1] > d; j--) {
        sco[j] = sco[j - 1];  ref[j] = ref[j - 1];
      }
      sco[j] = d;  ref[j] = i;
      if (k == K) worst = sco[k - 1];
    }
  }
  if (!sc) m->fstop = i;
  return k;
}

static INLINE int rdiv(int64_t want, const xbook * B) {
  uint64_t a = (uint64_t) ABS(want);
  int q;
  if (a > ((uint64_t) 1 << 30)) a = (uint64_t) 1 << 30;
  q = (int) ((2 * a * B->rdel >> 32) + 1) >> 1;
  return want < 0 ? -q : q;
}

#define LINE(q, a) \
  (m->t + ((sz) (q) << (XC_TB + 4)) + \
   ((sz) (vbx_h2(base, (u32) (a) + ((u32) (q) << 28)) >> (32 - XC_TB)) << 4))

static INLINE int digit(vbx * m, const xbook * B, const i16 * rc, xpart * g,
                        u32 ci, int c, int j, u32 k, u32 pre, int target) {
  const int bf = g->bf, nch = g->nch, cb = c > 0, bin = j - XC_PAD;
  const int oo = ci ? g->chs[ci - 1] : nch > 1 ? g->chs[1] : m->oc[c];
  const int two = oo >= 0, oc = two ? oo : c, oj = nch > 1 && !ci ? -1 : 0;
  const i16 * cu = m->cu[c] + j, * co = m->cu[oc] + j;
  const i32 e0 = m->acc[c][j];
  const int fl = XC_FLV(m->f[m->ci].flo[c][bin]), pz = rc[1];
  const u32 base = (B->id * 2 + (u32) cb) * 8 + (u32) g->pass,
            l0 = XC_LV(cu[0]) | (u32) (e0 < 0) << 5,
            lp = two ? XC_LV(co[oj]) : 0, la1 = XC_LV(cu[-1]),
            nq = (u32) MIN(g->nzp, 7), cbo = (u32) cb * 4096;
  const int lpq = m->pq[bf][c][j], qpv = (int) XC_LV(MAX(cu[0], lpq)),
            rem = g->psz - g->posp - (int) k,
            rq = (rem > 1) + (rem > 2) + (rem > 4) + (rem > 8) + (rem > 16);
  const i32 * xa = g->xr[c] >= 0 ? m->acc[g->xr[c]] + j : NULL;
  int64_t want = 0, wt = 0, kvv = 0;
  int dr = 0, dt = 0, rk, hq = XC_NOHQ, nz, dv = 0, i, kv = 0, sq = 15,
      rf = 0, dq = 0;
  int64_t giv = 0;
  i16 st[XC_NI];
  u32 cs[XC_NS], * l[XC_NC];
  if (m->pcok) {
    const int gl = m->gl[c][bin];
    wt = (int64_t) m->pc[c][bin] - e0;  dt = rdiv(wt, B);
    if (gl >= 0) {
      const int gf = MAX(gl, B->ld - XC_GFL);
      sq = (gl - B->ld + 224) >> 6;  sq = CLAMP(sq, 0, 7);
      if (m->giv) giv = vbx_iv[MIN(gf, XC_GLN - 1)];
    }
  }
  if (xa) {
    dq = rdiv((int64_t) xa[0] - e0, B);
    if (m->hx[c] >= XX_HIT && (!m->kn || m->hx[c] >= m->hr)) rf = 2;
  }
  if (rf) {
    kvv = xa[0];  want = kvv - e0;  dr = dq;  hq = m->hx[c] * 3 >> 6;
  } else if (m->kn) {
    const int kk = m->kcur, kn = m->kbn[kk];
    kv = bin < kn ? m->kb[kk][c * kn + bin] : 0;
    kvv = (int64_t) kv * XK_ONE;
    want = kvv - e0;
    dr = rdiv(want, B);  hq = m->hr * 3 >> 6;  rf = 1;
  } else if (m->pcok) {
    want = wt;  dr = dt;  hq = 16 + sq;
  }
  rk = CLAMP(dr, -15, 15);
  l[0] = LINE(0, lp | la1 << 6);
  l[1] = LINE(1, (u32) bin | l0 << 16);
  l[2] = LINE(2, l0 | lp << 6 | XK_LV(m->rm[c][j]) << 12);
  l[3] = LINE(3, (u32) rq | nq << 3 | XC_LV(g->mxp + XC_Z0) << 6);
  l[4] = LINE(4, (u32) (rk + 16) | (u32) hq << 5);
  if (giv && !(rf && hq >= XC_HQSEL)) {
    const int ex = two && !oj
                 ? rdiv((int64_t) m->acc[oc][j] - m->pc[oc][bin], B) : 0;
    l[4] = LINE(4, (u32) (CLAMP(dt, -15, 15) + 16) | (u32) (16 + sq) << 5 |
                   (u32) (CLAMP(ex, -2, 2) + 2) << 10);
  }
  Fi(XC_NC, PREFETCH(l[i]));
  st[6] = 256;  st[7] = (i16) (fl - 700);
  memcpy(st + 8, cu - 6, 8 * sizeof *st);
  if (two) memcpy(st + 16, co - 2, 4 * sizeof *st);
  else memset(st + 16, 0, 4 * sizeof *st);
  Fi(4,
    int t = m->fx[bf][c][j - 2 + i] - (fl + 192);
    st[20 + i] = (i16) CLAMP(t, -2047, 2047));
  memcpy(st + 24, m->rm[c] + j - 2, 4 * sizeof *st);
  memcpy(st + 28, m->pq[bf][c] + j - 2, 4 * sizeof *st);
  memcpy(st + 32, m->pl[c] + j - 1, 3 * sizeof *st);
  st[35] = (i16) (m->pcok ? vbx_lvl(wt) + XC_Z0 : XC_Z0);
  st[36] = (i16) (two ? m->pl[oc][j] : XC_Z0);
  st[37] = (i16) (rf ? vbx_lvl(want) + XC_Z0 : XC_Z0);
  st[38] = (i16) (rf ? vbx_lvl(kvv) + XC_Z0 : XC_Z0);
  st[39] = 0;
  if (rc[0] & XF_Z) {
    cs[0] = (B->id & 15) * 64 + ((u32) bin >> 3 & 63) + cbo;
    cs[1] = ((u32) (((pz + 2048) >> 7) * 32 + qpv) & 1023) + cbo;
    cs[2] = (u32) (hq * 32 + CLAMP(rk, -7, 7) + 8) + cbo;
    if (rf && hq >= XC_HQSEL) cs[1] = cs[2];
    if (giv) {
      const int pq = XC_SQ(vbx_z(B->del - 2 * wt, giv)) -
                     XC_SQ(vbx_z(-B->del - 2 * wt, giv));
      st[XC_NI - 1] = cm_str16[CLAMP(65536 - pq, 1, 65535)];
    }
    nz = rbit(m, target != 0, l, st, 0, pz, cs, 0);
  } else nz = (rc[0] & XF_NZ) != 0;
  if (nz) {
    const i16 * pm;
    int neg, mag, t;
    if (rc[0] & XF_S) {
      i16 ss[XC_SNI];
      const i16 * s1 = m->s1[bf][c] + j, * s2 = m->s2[bf][c] + j;
      const i32 * ac = m->acc[c] + j;
      const int lm = XC_SDL, sl = vbx_lvl(wt), sk = vbx_lvl(want);
      u32 c5[XC_SNC], sa = two ? XC_SG(m->acc[oc][j + oj]) : 0,
          so = two ? XC_SG(m->acc[oc][j + oj - 1]) : 0, d[5], dx = 0, sp[9],
          nzs = 0, nzn = 0, nz4 = 0, ak = 0,
          tq = hq != XC_NOHQ ? (u32) (CLAMP(dr, -7, 7) + 8) : 0;
      Fi(3, d[i + 1] = (u32) (CLAMP(rdiv(ac[-1 - i], B), -lm, lm) + lm));
      sp[0] = 0;
      Fi(8, sp[i + 1] = sp[i] * 3 + XC_SG(ac[-1 - i]));
      for (i = 1; i <= XC_SBK && nzn < 8; i++)
        if (ac[-i]) {
          nzs = nzs * 2 + (u32) (ac[-i] < 0);
          if (++nzn == 4) nz4 = nzs;
        }
      if (nzn < 4) nz4 = nzs;
      if (rf == 2) {
        Fi(4, ak |= XC_AG(ac[-1 - i], xa[-1 - i]) << 2 * i);
        ak |= XC_SG(kvv) << 8 | 1u << 10;
      } else if (rf) {
        const int kk = m->kcur, kn = m->kbn[kk];
        const i8 * kb = m->kb[kk] + c * kn + bin;
        Fi(4, if (bin - 1 - i >= 0 && bin - 1 - i < kn)
                ak |= XC_AG(ac[-1 - i], kb[-1 - i]) << 2 * i);
        ak |= XC_SG(kv) << 8 | 1u << 10;
      }
      c5[0] = vbx_h2(base, l0);
      c5[1] = vbx_h2((u32) cb, sp[6] | sa << 12 | so << 14 | 1u << 20);
      c5[2] = vbx_h2((u32) cb, sp[8] | XC_SG(ac[1]) << 14 |
                               (u32) MIN(g->pass, 3) << 16 | 3u << 20);
      c5[3] = vbx_h2((u32) cb, nz4 | (u32) MIN(nzn, 4) << 4 | sa << 8 | so << 10 |
                               4u << 20);
      c5[4] = rf ? vbx_h2((u32) cb, ak | (u32) hq << 12 | 5u << 20)
                    : vbx_h2(base, d[1] | d[2] << 4 | 5u << 28);
      c5[5] = hq != XC_NOHQ
            ? vbx_h2(base, tq | (u32) hq << 4 | XC_SG(want) << 8 | 7u << 20)
            : vbx_h2(base, d[1] | d[2] << 4 | d[3] << 8 | 7u << 28);
      c5[6] = vbx_h2((u32) cb, nzs | nzn << 8 | 10u << 20);
      c5[7] = vbx_h2((u32) cb, sp[8] | 11u << 20);
      if (m->snc > XC_SNL) {
        d[4] = (u32) (CLAMP(rdiv(ac[-4], B), -lm, lm) + lm);
        d[0] = (u32) (CLAMP(rdiv(ac[1], B), -lm, lm) + lm);
        if (two)
          dx = (u32) (CLAMP(rdiv(m->acc[oc][j + oj], B), -lm, lm) + lm) + 1;
        c5[8] = vbx_h2((u32) cb, sp[5] | 2u << 20);
        c5[9] = vbx_h2(base, d[1] | d[2] << 4 | d[3] << 8 | d[4] << 12 |
                             6u << 28);
        c5[10] = vbx_h2(base, dx | d[1] << 4 | 8u << 28);
        c5[11] = vbx_h2(base, l0 | d[1] << 8 | d[0] << 12 | 9u << 28);
        { const u32 q1 = (u32) (CLAMP(s1[0] >> 6, -15, 15) + 16),
                    cf = (u32) cb + 2 * (u32) bf;
          c5[12] = vbx_h2(cf, (u32) bin | XC_SG(s1[0]) << 13 |
                              XC_SG(s2[0]) << 15 | 15u << 20);
          c5[13] = vbx_h2(base, (u32) bin | XC_SG(wt) << 13 | 16u << 20);
          c5[14] = vbx_h2(cf, (u32) bin | q1 << 13 | 17u << 20); }
      }
      if (giv) {
        const u32 x = XC_SG(wt) | (u32) MIN(ABS(dt), 7) << 2 | (u32) sq << 5;
        c5[8] = vbx_h2((u32) cb, x | 13u << 20);
        if (!(rf && hq >= XC_HQSEL)) c5[5] = vbx_h2(base, x | 14u << 20);
      }
      memset(ss, 0, sizeof ss);
      ss[XC_SN0] = (i16) (two ? m->sc[oc][j] : 0);
      ss[XC_SN0 + 1] = (i16) (two ? m->sc[oc][j - 1] : 0);
      memcpy(ss + XC_SN0 + 2, m->sc[c] + j - 6, 8 * sizeof *ss);
      ss[XC_SN0 + 10] = (i16) (wt < 0 ? -sl : sl);
      ss[XC_SN0 + 11] = m->ps[c][j - 1];  ss[XC_SN0 + 12] = m->ps[c][j + 1];
      ss[XC_SN0 + 13] = (i16) (two ? m->ps[oc][j] : 0);
      ss[XC_SN0 + 14] = 256;
      ss[XC_SN0 + 15] = (i16) (!rf ? 0 : want < 0 ? -sk : sk);
      ss[XC_SN0 + 16] = s1[0];  ss[XC_SN0 + 17] = s2[0];
      ss[XC_SN0 + 18] = s1[-1];  ss[XC_SN0 + 19] = s1[1];
      if (giv) {
        const u32 pn = (u32) XC_SQ(vbx_z(-B->del - 2 * wt, giv)),
                  pp = 65536 - (u32) XC_SQ(vbx_z(B->del - 2 * wt, giv)),
                  p = pn + pp ? (u32) (((uint64_t) pn << 16) / (pn + pp)) : 32768;
        ss[XC_SN0 + 20] = cm_str16[CLAMP(p, 1, 65535)];
      }
      { const u32 sel = (u32) ((hq > 3) + 2 * (hq > 8)) * 16 + 64 * XC_SG(e0) +
                        192 * sa + 576 * (u32) cb + tq;
        u32 sel2 = sel, acx = XC_SAP;
        if (giv) {
          const u32 qf = (u32) (CLAMP(rdiv(4 * wt, B), -15, 15) + 16),
                    gq = (u32) m->gg[c][bin];
          sel2 = XC_SG2 + qf + 32 * gq;  acx = qf + 32 * gq + 320 * (u32) cb;
        }
        neg = sbit(m, target < 0, rc[2], c5, m->snc, sel, sel2, acx, ss); }
    } else neg = (rc[0] & XF_NEG) != 0;
    pm = rc + 3 + (neg ? B->mm : 0) - 1;  t = neg ? -1 : 1;
    for (mag = 1; mag < (int) B->mm && pm[mag] != XP_END; mag++) {
      int q = pm[mag];
      i = mag - 1;
      if (q == XP_YES) continue;
      cs[0] = 1024 + (B->id & 31) * 32 + (u32) MIN(i, 15) * 2 + (u32) neg +
              cbo;
      cs[1] = 1024 + ((u32) (((q + 2048) >> 7) * 32 + qpv) & 1023) + cbo;
      cs[2] = 1024 + (u32) (hq * 32 + CLAMP(rk * t - i, -3, 3) + 4 +
                            8 * MIN(i, 2)) + cbo;
      if (rf && hq >= XC_HQSEL) cs[1] = cs[2];
      if (giv) {
        const int64_t d2 = 2 * wt;
        const int ta = neg ? XC_SQ(vbx_z(-(2 * mag + 1) * B->del - d2, giv))
                           : 65536 - XC_SQ(vbx_z((2 * mag + 1) * B->del - d2, giv)),
                  te = neg ? XC_SQ(vbx_z(-(2 * mag - 1) * B->del - d2, giv))
                           : 65536 - XC_SQ(vbx_z((2 * mag - 1) * B->del - d2, giv));
        const u32 p = te > 0 ? (u32) (((uint64_t) ta << 16) / (u32) te) : 32768;
        st[XC_NI - 1] = cm_str16[CLAMP(p, 1, 65535)];
      }
      if (!rbit(m, ABS(target) > mag, l, st, 1 + MIN(i, 14), q, cs,
                1 + (i > 0))) break;
    }
    dv = neg ? -mag : mag;
  }
  if (rf == 1 && (dv || dr))
    m->hr += ((dv == dr ? 255 : 0) - m->hr) / XC_HRD;
  if (xa && (dv || dq)) m->hx[c] += ((dv == dq ? 255 : 0) - m->hx[c]) / XC_HRD;
  return dv;
}

static INLINE void setval(vbx * m, int c, int j, int dv, const xbook * B,
                          xpart * g) {
  int x = m->cu[c][j] - XC_Z0;
  if (dv) {
    int64_t r = m->acc[c][j] + (int64_t) dv * B->del;
    r = CLAMP(r, -0x3FFFFFFF, 0x3FFFFFFF);
    m->acc[c][j] = (i32) r;
    x = vbx_lvl(r);
    m->cu[c][j] = (i16) (x + XC_Z0);  m->sc[c][j] = (i16) (r < 0 ? -x : x);
    r /= XK_ONE;
    m->q8[c][j] = (i8) CLAMP(r, -127, 127);
    g->nzp++;
  }
  if (x > g->mxp) g->mxp = x;
}

static INLINE u32 vec(vbx * m, const vb_book * b, const xbook * B, u32 e,
                      xpart * g, u32 pos, u32 step) {
  const int enc = m->e != NULL;
  const u32 nch = (u32) g->nch, e0 = e;
  u32 k, ci = 0, bin = pos, pre = 0, pw = 1, x;
  if (nch > 1) { ci = pos % nch;  bin = pos / nch; }
  Fk(B->dim,
    const i16 * rc = B->rec + (B->pw[0] ? (sz) (B->roff[k] + pre) * B->rs : 0);
    int c, j, target = 0, dv;
    if (bin >= XC_BIN) bin = XC_BIN - 1;
    c = g->chs[ci];  j = (int) bin + XC_PAD;
    if (enc) {
      if (b->dig) target = b->dig[(sz) e0 * b->dim + k];
      else {
        u32 nx = (u32) ((uint64_t) e * b->divmul >> b->divshift);
        target = (int) b->mult[e - nx * b->nv] - (int) b->off;  e = nx;
      }
    }
    if (rc[0] & XF_FIX) dv = rc[1];
    else dv = digit(m, B, rc, g, ci, c, j, k, pre, target);
    x = dv + (int) b->off >= 0 && dv + (int) b->off < (int) b->base
      ? b->inv[dv + (int) b->off] : (u32) -1;
    FATAL_IF_HOT(x >= b->nv)
      ("vorbis: decoded digit %d is not a multiplicand", dv);
    pre += x * pw;  pw *= b->nv;
    setval(m, c, j, dv, B, g);
    if (nch > 1) { if (++ci == nch) { ci = 0;  bin++; } }
    else bin += step);
  g->posp += (int) B->dim;
  return pre;
}

static HOT void XK(part)(vbx * m, const vb_book * b, xpart * g, u32 * sym,
                         u32 cnt, u32 p0, u32 step, u32 adv) {
  const xbook * B = b->xc;
  u32 i;
  Fi(cnt, sym[i] = vec(m, b, B, sym[i], g, p0 + i * adv, step));
}

static HOT int XK(obit)(vbx * m, int bit, u32 node, int prior, int s1, int s2,
                        int s3) {
  i16 st[XC_ON], * w[3];
  u32 * sp[XC_OC], p0 = (u32) XC_SQ(prior), i1;
  const int nc = m->onc;
  int s[3], fs, pr, q, tgt, i;
  w[0] = m->ow + (sz) (s1 & (XC_OSEL - 1)) * XC_ON;
  w[1] = m->ow + (sz) (XC_OSEL + (s2 & (XC_OSEL - 1))) * XC_ON;
  w[2] = m->ow + (sz) (2 * XC_OSEL + (s3 & (XC_OSEL - 1))) * XC_ON;
  memset(st, 0, sizeof st);
  Fi(nc,
    u32 v, n;
    sp[i] = m->ot + ((sz) i << XC_OB) +
            ((((m->ocx[i] >> (36 - XC_OB)) + (node >> 4) * 0x9E5u) &
              ((1u << (XC_OB - 4)) - 1)) << 4) + (node & 15);
    v = *sp[i];  n = v & 65535;
    st[i] = (i16) (cm_str16[v >> 16] * (int) MIN(n, 4) / 4));
  st[XC_OC] = (i16) prior;  st[XC_OC + 1] = 256;
  memcpy(st + XC_OC + 2, m->onum, sizeof m->onum);
  Fi(3, s[i] = dot(st, w[i], XC_ON) >> 14;  s[i] = CLAMP(s[i], -2047, 2047));
  fs = (s[0] + s[1] + s[2]) / 3;
  pr = XC_SQ(fs);
  q = (pr + vbx_apm(m->oa, fs, (u32) s1 & (XC_OSEL - 1), &i1)) >> 1;
  bit = vbx_code(m, bit, (u32) CLAMP(q, 32, 65504));
  q = bit << 16;  tgt = q - bit;
  Fi(3, train(w[i], st, ((q - XC_SQ(s[i])) >> 1) * XO_RATE >> 8, XC_ON));
  vbx_apu(m->oa, i1, tgt);
  Fi(nc, *sp[i] = vbx_upc(*sp[i], (u32) tgt, p0, XC_OLIM));
  return bit;
}

const vbx_kern XK(vbx_kern) = { XK(part), XK(obit), XK(find) };

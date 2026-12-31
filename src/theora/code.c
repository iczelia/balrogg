/*  Copyright (C) 2026-2027 Kamila Szewczyk

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, version 3.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <http://www.gnu.org/licenses/>.

    The inverse zig-zag order in this file is from libtheora,
    https://www.theora.org, and uses the 3-clause BSD license in
    src/theora/COPYING:

    Copyright (C) 2002-2009 Xiph.org Foundation  */

#include "theora/mi.h"

#if defined(BLR_CM_AVX2)
#include <immintrin.h>
#endif

#if defined(BLR_CM_AVX2)
#define TM_OPS tm_ops_avx2
#else
#define TM_OPS tm_ops_c
#endif
#define NBIN TM_NBIN
#define NF   TM_NF

static INLINE int code_raw(th_model * m, u32 p1, int bit) {
  if (m->d) { rc_dec_norm(m->d);  return rc_dec_bit_ready(m->d, 65536u - p1); }
  rc_enc_bit_raw(m->e, 65536u - p1, bit);
  return bit;
}

static INLINE int rc_spent(const th_model * m) {
  return m->d && rc_dec_spent(m->d);
}

typedef struct { int fin, p;  u16 * a0, * a1;  u32 out; } tfin;

static INLINE void fin_mix(const th_model * m, const i32 * w2, const int * dt,
                           int ns, tfin * f) {
  int s = 0, j, out;
  u32 ai, aw;
  Fj(ns, s += w2[j] * dt[j] >> 8);
  s >>= 8;
  s = CLAMP(s, -2047, 2047);
  f->fin = s;  f->p = cm_squash16[s + 2048];
  ai = (u32) (s + 2048) >> 7;  aw = (u32) (s + 2048) & 127;
  f->a0 = m->apm + m->ap[0] * NBIN + ai;
  f->a1 = m->apm + (4096 + m->ap[1]) * NBIN + ai;
  out = (int) (((u32) (f->a0[0] + f->a1[0]) * (128 - aw) +
                (u32) (f->a0[1] + f->a1[1]) * aw) >> 7);
  out = (2 * f->p + out + 2) >> 2;
  f->out = (u32) CLAMP(out, 24, 65536 - 24);
  f->a0 += aw >> 6;  f->a1 += aw >> 6;
}

static INLINE void fin_up(i32 * w2, const int * dt, int ns, const tfin * f,
                          int bit) {
  int t = bit ? 65535 : 0, e = ((bit << 16) - f->p) >> 4, j;
  *f->a0 = (u16) (*f->a0 + ((t - *f->a0) >> 6));
  *f->a1 = (u16) (*f->a1 + ((t - *f->a1) >> 6));
  Fj(ns,
    i32 w = w2[j] + ((dt[j] * e * 2 + (1 << 13)) >> 14);
    w2[j] = CLAMP(w, -262144, 262144));
}

static INLINE int code_fin(th_model * m, const tfin * f, int bit) {
  bit = code_raw(m, f->out, bit);
  m->used += m->bits[(bit ? f->out : 65535 - f->out) >> 8];
  return bit;
}

#define ERR(bit, d, lr) \
  ((((bit) << 16) - cm_squash16[(d) + 2048]) * (lr) >> 6)

#if defined(BLR_CM_AVX2)
#define IN4(e) _mm_insert_epi32(_mm_insert_epi32(_mm_insert_epi32( \
  _mm_cvtsi32_si128((int) (e(0))), (int) (e(1)), 1), (int) (e(2)), 2), \
  (int) (e(3)), 3)
#define IN8(e, f) _mm256_inserti128_si256(_mm256_castsi128_si256(IN4(e)), IN4(f), 1)

typedef struct { __m256i s, g, x; } sl8;

static INLINE sl8 load8(const u32 * t, const u32 * k, const u32 * rt,
                        const i16 * sr) {
  const __m256i mid = _mm256_set1_epi32(2048), lo = _mm256_set1_epi32(65535);
  u32 a0 = t[k[0]], a1 = t[k[1]], a2 = t[k[2]], a3 = t[k[3]],
      a4 = t[k[4]], a5 = t[k[5]], a6 = t[k[6]], a7 = t[k[7]];
  __m256i st, c, q;
  sl8 r;
#define V0(j) a##j
#define S0(j) sr[a##j >> 20]
#define C0(j) rt[a##j & 1023]
#define IN8A(e) _mm256_inserti128_si256(_mm256_castsi128_si256(IN4(e)), \
  _mm_insert_epi32(_mm_insert_epi32(_mm_insert_epi32( \
  _mm_cvtsi32_si128((int) (e(4))), (int) (e(5)), 1), (int) (e(6)), 2), \
  (int) (e(7)), 3), 1)
  r.s = IN8A(V0);  st = IN8A(S0);  c = IN8A(C0);
  r.g = _mm256_srli_epi32(c, 16);
  c = _mm256_and_si256(lo, c);
  q = _mm256_srli_epi32(r.s, 20);
  st = _mm256_srai_epi32(_mm256_madd_epi16(st, c), 8);
  q = _mm256_srai_epi32(_mm256_madd_epi16(_mm256_sub_epi32(q, mid), c), 9);
  r.x = _mm256_packs_epi32(st, q);
  return r;
}

static INLINE void save8(u32 * t, const u32 * k, const sl8 * r, int bit,
                         u32 lim) {
  const __m256i fl = _mm256_set1_epi32(bit ? 0x3FFFFF : 0);
  __m256i c = _mm256_and_si256(r->s, _mm256_set1_epi32(1023)), p;
  __m128i o;
  p = _mm256_xor_si256(_mm256_srli_epi32(r->s, 10), fl);
  p = _mm256_sub_epi32(p, _mm256_srli_epi32(
        _mm256_madd_epi16(_mm256_srli_epi32(p, 7), r->g), 8));
  p = _mm256_slli_epi32(_mm256_xor_si256(p, fl), 10);
  c = _mm256_sub_epi32(c, _mm256_cmpgt_epi32(_mm256_set1_epi32((int) lim), c));
  p = _mm256_or_si256(p, c);
  o = _mm256_castsi256_si128(p);
  t[k[0]] = (u32) _mm_cvtsi128_si32(o);
  t[k[1]] = (u32) _mm_extract_epi32(o, 1);
  t[k[2]] = (u32) _mm_extract_epi32(o, 2);
  t[k[3]] = (u32) _mm_extract_epi32(o, 3);
  o = _mm256_extracti128_si256(p, 1);
  t[k[4]] = (u32) _mm_cvtsi128_si32(o);
  t[k[5]] = (u32) _mm_extract_epi32(o, 1);
  t[k[6]] = (u32) _mm_extract_epi32(o, 2);
  t[k[7]] = (u32) _mm_extract_epi32(o, 3);
}

static INLINE __m256i dot1(const i16 * w, __m256i a, __m256i b, int n) {
  const __m256i * p = (const __m256i *) (const void *) w;
  __m256i s = _mm256_madd_epi16(_mm256_loadu_si256(p), a);
  if (n > 8) s = _mm256_add_epi32(s, _mm256_madd_epi16(_mm256_loadu_si256(p + 1), b));
  return s;
}

static INLINE void train1(i16 * w, __m256i a, __m256i b, int n, int e) {
  __m256i * p = (__m256i *) (void *) w, ev = _mm256_set1_epi16((short) e);
  _mm256_storeu_si256(p, _mm256_adds_epi16(_mm256_loadu_si256(p),
                                           _mm256_mulhrs_epi16(a, ev)));
  if (n > 8)
    _mm256_storeu_si256(p + 1, _mm256_adds_epi16(_mm256_loadu_si256(p + 1),
                                                 _mm256_mulhrs_epi16(b, ev)));
}

static INLINE int tbit_k(th_model * m, int bit, u32 off, const int n,
                         const int ns, const u32 lim, const int lr) {
  i32 * w2 = m->w2 + 4 * m->kind;
  u32 * t = m->tab + off;
  i16 * w[TM_NSET];
  i32 dt[4];
  int j;
  tfin f;
  sl8 a = load8(t, m->cx, m->rate, m->str), b = a;
  __m256i h, d1, d2;
  __m128i r;
  if (n > 8) b = load8(t, m->cx + 8, m->rate, m->str);
  for (j = 0; j < ns; j++)
    w[j] = m->w + ((sz) j * TM_NSEL + (sz) m->sel[j]) * 2 * TM_NC;
  h = dot1(w[0], a.x, b.x, n);
  d1 = ns > 1 ? dot1(w[1], a.x, b.x, n) : h;
  d2 = ns > 2 ? dot1(w[2], a.x, b.x, n) : h;
  h = _mm256_hadd_epi32(_mm256_hadd_epi32(h, d1), _mm256_hadd_epi32(d2, d2));
  r = _mm_add_epi32(_mm256_castsi256_si128(h), _mm256_extracti128_si256(h, 1));
  r = _mm_srai_epi32(r, 14);
  r = _mm_max_epi32(_mm_min_epi32(r, _mm_set1_epi32(2047)), _mm_set1_epi32(-2047));
  _mm_storeu_si128((__m128i *) (void *) dt, r);
  fin_mix(m, w2, dt, ns, &f);
  bit = code_fin(m, &f, bit);
  fin_up(w2, dt, ns, &f, bit);
  for (j = 0; j < ns; j++) train1(w[j], a.x, b.x, n, ERR(bit, dt[j], lr));
  save8(t, m->cx, &a, bit, lim);
  if (n > 8) save8(t, m->cx + 8, &b, bit, lim);
  return bit;
}
#else
#define XP(i) (((i) & ~7) * 2 + (((i) & 4) * 2) + ((i) & 3))

static INLINE int tbit_k(th_model * m, int bit, u32 off, const int n,
                         const int ns, const u32 lim, const int lr) {
  i32 * w2 = m->w2 + 4 * m->kind;
  u32 * t = m->tab + off, v[TM_NC], g[TM_NC], fl;
  i16 * w[TM_NSET], x[2 * TM_NC];
  int i, j, dt[TM_NSET];
  tfin f;
  Fi(n,
    u32 s = v[i] = t[m->cx[i]], c = m->rate[s & 1023] & 65535;
    int q = (int) (s >> 20);
    g[i] = m->rate[s & 1023] >> 16;
    x[XP(i)] = (i16) (m->str[q] * (int) c >> 8);
    x[XP(i) + 4] = (i16) ((q - 2048) * (int) c >> 9));
  Fj(ns,
    i32 s = 0;
    w[j] = m->w + ((sz) j * TM_NSEL + (sz) m->sel[j]) * 2 * TM_NC;
    Fi(2 * n, s += w[j][i] * x[i]);
    s >>= 14;
    dt[j] = CLAMP(s, -2047, 2047));
  fin_mix(m, w2, dt, ns, &f);
  bit = code_fin(m, &f, bit);
  fin_up(w2, dt, ns, &f, bit);
  Fj(ns,
    int e = ERR(bit, dt[j], lr);
    Fi(2 * n,
      int y = w[j][i] + ((x[i] * e + 16384) >> 15);
      w[j][i] = (i16) CLAMP(y, -32768, 32767)));
  fl = bit ? 0x3FFFFF : 0;
  Fi(n,
    u32 c = v[i] & 1023, p = v[i] >> 10 ^ fl;
    p -= (p >> 7) * g[i] >> 8;
    t[m->cx[i]] = (p ^ fl) << 10 | (c + (c < lim)));
  return bit;
}
#endif

static NOINLINE int tbit16(th_model * m, int bit, u32 off) {
  return tbit_k(m, bit, off, 16, 3, 255, 6);
}

static NOINLINE int tbit16s(th_model * m, int bit, u32 off) {
  return tbit_k(m, bit, off, 16, 3, 1000, 6);
}

static NOINLINE int tbit8(th_model * m, int bit, u32 off) {
  return tbit_k(m, bit, off, 8, 3, 255, 6);
}

static NOINLINE int tbit8s(th_model * m, int bit, u32 off) {
  return tbit_k(m, bit, off, 8, 3, 1000, 6);
}

static NOINLINE int tbit81(th_model * m, int bit, u32 off) {
  return tbit_k(m, bit, off, 8, 1, 255, 6);
}

#define H32(v) ((u32) (v) * 0x9E3779B1u)
#define LINEH(i, v) (((u32) (i) << TM_LBITS | \
                      (H32(v) ^ H32((v) >> 15)) >> (32 - TM_LBITS)) << 3)

static INLINE u32 side(int kind, int i, u32 v) {
  u32 h = H32(v + (u32) kind * 0x3C6EF35Fu);
  h = H32(h ^ h >> 15);
  return (u32) TM_LINES + ((u32) i << TM_SBITS | h >> (32 - TM_SBITS));
}

static INLINE u32 qm(const th_model * m, int v) { return m->qt[MIN(v, 255)]; }

static INLINE int qs(const th_model * m, int v) {
  int a = ABS(v), r = m->qt[256 + MIN(a, 127)];
  return v < 0 ? -r : r;
}

static const i32 BC[8] = { 362, 502, 473, 426, 362, 284, 196, 100 };
static const i32 COSB[8][8] = {
  { 362, 362, 362, 362, 362, 362, 362, 362 },
  { 502, 426, 284, 100, -100, -284, -426, -502 },
  { 473, 196, -196, -473, -473, -196, 196, 473 },
  { 426, -100, -502, -284, 284, 502, 100, -426 },
  { 362, -362, -362, 362, 362, -362, -362, 362 },
  { 284, -502, 100, 426, -426, -100, 502, -284 },
  { 196, -473, 473, -196, -196, 473, -473, 196 },
  { 100, -284, 426, -502, 502, -426, 284, -100 }
};

#if defined(BLR_CM_AVX2)
static INLINE void cos_cols(__m256i * c) {
  int k;
  Fk(8, c[k] = _mm256_setr_epi32(COSB[0][k], COSB[1][k], COSB[2][k], COSB[3][k],
                                 COSB[4][k], COSB[5][k], COSB[6][k], COSB[7][k]));
}
#endif

static void fdct(const u8 * p, i32 * out) {
  int u, v, k;
#if defined(BLR_CM_AVX2)
  __m256i t[8], c[8];
  cos_cols(c);
  for (v = 0; v < 8; v++) {
    __m256i a = _mm256_setzero_si256();
    Fk(8, a = _mm256_add_epi32(a, _mm256_madd_epi16(c[k],
                _mm256_set1_epi32(p[v * TP_ST + k]))));
    t[v] = _mm256_srai_epi32(a, 4);
  }
  for (v = 0; v < 8; v++) {
    __m256i a = _mm256_setzero_si256();
    Fk(8, a = _mm256_add_epi32(a, _mm256_mullo_epi32(t[k],
                _mm256_set1_epi32(COSB[v][k]))));
    _mm256_storeu_si256((__m256i *) (void *) (out + 8 * v),
                        _mm256_srai_epi32(a, 14));
  }
  (void) u;
#else
  i32 t[64];
  for (v = 0; v < 8; v++)
    for (u = 0; u < 8; u++) {
      i32 s = 0;
      Fk(8, s += COSB[u][k] * p[v * TP_ST + k]);
      t[v * 8 + u] = s >> 4;
    }
  for (v = 0; v < 8; v++)
    for (u = 0; u < 8; u++) {
      i32 s = 0;
      Fk(8, s += COSB[v][k] * t[k * 8 + u]);
      out[v * 8 + u] = s >> 14;
    }
#endif
}

#define PW 10
#define PN 100
#define U_TOP  0x1254B9DEu
#define U_HIGH 0x12403B00u
#define U_MID  0x12003A42u
#define S_TOP  0x0000FFFFu
#define S_HIGH 0x00000DEAu
#define S_LOW  0x000000C0u

#define PCUR ((PN + 2 * PW + 15) & ~15)

typedef struct {
  u16 t[PN], g[PN], v[PN], h[PN];
  u8 l[64], u[64], s[64], b[64], c[64], p[64];
  uint64_t ml, mu, ms, mr, md, mc, mp;
  i32 el[8], eu[8];
  const i8 * lc, * uc, * sc, * cc, * yc;
  int hl, hu;
} blk;

static INLINE int refof(int md) {
  return md == TM_INTRA ? 0 : md == TM_GOLD || md == TM_GOLDMV ? 2 : 1;
}

static INLINE int mbof(const th_setup * s, int pl, int x, int y) {
  return (pl && !(s->pf & 2) ? y : y >> 1) * s->mbw +
         (pl && !(s->pf & 1) ? x : x >> 1);
}

static INLINE void slot_up(const th_model * m, u32 * s, int bit) {
  u32 c = *s & 1023, p = *s >> 10, fl = bit ? 0x3FFFFF : 0;
  p ^= fl;
  p -= (p >> 7) * (m->rate[c] >> 16) >> 8;
  *s = (p ^ fl) << 10 | (c + (c < 255));
}

static int direct(th_model * m, u32 k, int bit) {
  u32 p = m->tab[k] >> 16;
  bit = code_raw(m, CLAMP(p, 24, 65536 - 24), bit);
  slot_up(m, m->tab + k, bit);
  return bit;
}

static INLINE int duo(th_model * m, u32 a, u32 b, int bit) {
  u32 p = (m->tab[a] >> 16) + (m->tab[b] >> 16);
  bit = code_raw(m, CLAMP(p >> 1, 24, 65536 - 24), bit);
  slot_up(m, m->tab + a, bit);
  if (a != b) slot_up(m, m->tab + b, bit);
  return bit;
}

static INLINE int sure(u32 s) {
  u32 p = s >> 10;
  return (s & 1023) >= 24 && (p < 0x3FFFFF / 100 || p > 0x3FFFFF / 100 * 99);
}

static int sym(th_model * m, int kind, int nb, u32 v, const u32 * cx, int n,
               int q) {
  int i, j;
  u32 node = 1;
  m->kind = kind;
  for (i = nb - 1; i >= 0; i--) {
    u32 k = side(kind, 15, H32(cx[q]) + node);
    int bit = (int) (v >> i & 1);
    if (m->lv < L_MID && n > 2) {
      node = node * 2 + (u32) duo(m, k, side(kind, 14, H32(cx[1]) + node), bit);
      continue;
    }
    if (n < 3 || sure(m->tab[k])) {
      node = node * 2 + (u32) direct(m, k, bit);  continue;
    }
    Fj(8, m->cx[j] = side(kind, j, H32(cx[j < n ? j : 0]) + node));
    m->sel[0] = 512 + kind * 16 + MIN((int) node, 15);
    m->sel[1] = 512 + kind * 16 + (int) (cx[0] & 15);
    m->sel[2] = 512 + kind * 16 + (int) (cx[1] & 15);
    m->ap[0] = 3072 + (u32) kind * 32 + (node & 31);
    m->ap[1] = 3072 + (u32) kind * 32 + (cx[0] & 31);
    bit = m->lv < L_HIGH ? tbit81(m, bit, 0) : tbit8(m, bit, 0);
    slot_up(m, m->tab + k, bit);
    node = node * 2 + (u32) bit;
  }
  return (int) (node - (1u << nb));
}

static int bigbit(th_model * m, const u32 * cx, int id, int bit, int lv) {
  int j;
  m->kind = K_BIG;
  if (lv < L_MID)
    return duo(m, side(K_BIG, 0, cx[0] * 64 + (u32) id),
               side(K_BIG, 1, cx[1] * 64 + (u32) id), bit);
  Fj(8, m->cx[j] = side(K_BIG, j, cx[j] * 64 + (u32) id));
  m->sel[0] = 640 + id;  m->sel[1] = 768 + (int) MIN(cx[0] >> 4, 63);
  m->sel[2] = 832 + (int) MIN(cx[1] >> 4, 63);
  m->ap[0] = 3584 + (u32) id;  m->ap[1] = 3584 + MIN(cx[0] >> 4, 63);
  return lv < L_HIGH ? tbit81(m, bit, 0) : tbit8(m, bit, 0);
}

static int misc(th_model * m, int id, int nb, u32 v, u32 c) {
  u32 cx[2];
  cx[0] = (u32) id << 16;  cx[1] = (u32) id << 16 | (1u + c);
  return sym(m, K_MISC, nb, v, cx, 2, 1);
}

static u32 plain(th_model * m, int id, int nb, u32 v) {
  int i;
  u32 r = 0;
  for (i = nb - 1; i >= 0; i--) r = r << 1 | (u32) misc(m, id, 1, v >> i & 1, (u32) i);
  return r;
}

static void header(th_model * m, th_state * t, const th_setup * s, th_frame * f) {
  int i;
  u32 z = m->last[0];
  f->inter = misc(m, 1, 1, (u32) f->inter, z & 1);
  f->nq = 1 + misc(m, 2, 2, (u32) f->nq - 1, z >> 1 & 3);
  FATAL_UNLESS(f->nq < 4 && (f->nq == 1 || s->ver >= TH_ALPHA),
               "corrupt Theora frame");
  Fi(f->nq,
    u32 p = m->last[1 + i];
    if (misc(m, 3 + i, 1, (u32) f->q[i] == p, (u32) f->inter)) f->q[i] = (int) p;
    else f->q[i] = (int) plain(m, 6 + i, 6, (u32) f->q[i]);
    m->last[1 + i] = (u32) f->q[i]);
  Fi(4, f->h[i] = misc(m, 10 + i, 4, (u32) f->h[i],
                       (m->last[4 + i] << 1 | (u32) f->inter));
        m->last[4 + i] = (u32) f->h[i]);
  if (f->inter) {
    f->sch = misc(m, 15, 3, (u32) f->sch, z >> 3 & 7);
    f->mvm = misc(m, 16, 1, (u32) f->mvm, z >> 6 & 1);
    if (!f->sch) {
      u32 seen = 0;
      Fi(8, f->alpha[i] = (u8) misc(m, 17, 3, f->alpha[i], (u32) i);
            seen |= 1u << f->alpha[i]);
      FATAL_UNLESS(seen == 255, "corrupt Theora mode alphabet");
    } else if (f->sch < 7) memcpy(f->alpha, TH_MODES[f->sch - 1], 8);
    else for (i = 0; i < 8; i++) f->alpha[i] = (u8) i;
    f->rsv = 0;
    m->last[0] = (u32) f->inter | (u32) (f->nq - 1) << 1 | (u32) f->sch << 3 |
                 (u32) f->mvm << 6;
  } else {
    f->sch = f->mvm = 0;
    f->rsv = misc(m, 18, 3, (u32) f->rsv, 0);
  }
  (void) t;
}

static void flags(th_model * m, th_state * t, const th_setup * s, th_frame * f) {
  int pl, x, y, i, j;
  m->kind = K_COD;
  if (!f->inter) {
    memset(f->cod, 1, (sz) s->nf);  memset(f->sbk, 2, (sz) s->nsb);
    return;
  }
  for (pl = 0; pl < 3; pl++) {
    int nh = s->nh[pl], nv = s->nv[pl], a = s->at0[pl], run = 0;
    for (y = 0; y < nv; y++)
      for (x = 0; x < nh; x++, a++) {
        const u8 * c = f->cod + a, * p = t->pcod + a;
        u32 l = x ? c[-1] : 2, u = y ? c[-nh] : 2, ul = x && y ? c[-nh - 1] : 2,
            ur = y && x + 1 < nh ? c[1 - nh] : 2, r = x + 1 < nh ? p[1] : 2,
            d = y + 1 < nv ? p[nh] : 2, q = p[0], ag = qm(m, t->age[a]),
            nz = qm(m, t->nz[a]), lu = 0, ll = x > 1 ? c[-2] : 2,
            uu = y > 1 ? c[-2 * nh] : 2, cx[10];
        if (pl) {
          int w = s->nh[0], b = (s->pf & 2 ? y : 2 * y) * w + (s->pf & 1 ? x : 2 * x);
          lu = 1u + f->cod[b];
          if (!(s->pf & 1)) lu += f->cod[b + 1];
          if (!(s->pf & 2)) lu += f->cod[b + w] + f->cod[b + w + !(s->pf & 1)];
          if (pl == 2) lu = lu * 2 + f->cod[a - nh * nv];
        }
        if (m->lv < L_MID) {
          u32 g = lu << 2 | (u32) pl;
          cx[0] = ((r + 3 * d + 9 * q + 27 * l + 81 * u) << 8 | g) << 4 | nz;
          cx[1] = ((l + 3 * u + 9 * ul + 27 * ur) << 8 | g) << 4 | ag;
          f->cod[a] = (u8) duo(m, side(K_COD, 0, cx[0]), side(K_COD, 1, cx[1]),
                               f->cod[a]);
          continue;
        }
        { u32 e = l + 3 * u + 9 * ul + 27 * ur, g = lu << 2 | (u32) pl;
          u32 pos = (u32) (x & 3) << 2 | (u32) (y & 3);
          cx[0] = l << 2 | u;
          cx[1] = e << 8 | g;
          cx[2] = (e << 8 | g) << 4 | (ag);
          cx[3] = ((r + 3 * d + 9 * q + 27 * l + 81 * u) << 8 | g) << 4 | nz;
          cx[4] = ag << 12 | nz << 8 | g;
          cx[5] = (e << 8 | g) << 4 | pos;
          cx[6] = (u32) MIN(run, 63) << 8 | g;
          cx[7] = ((ll + 3 * uu + 9 * l + 27 * u + 81 * q) << 8 | g) << 4 | ag;
          cx[8] = (u32) (y * nh + x) << 2 | (u32) pl;
          cx[9] = ((u32) t->co[64 * (sz) a] & 255) << 12 | nz << 8 | g; }
        Fi(10, cx[i] = cx[i] * 16 + (u32) i);
        cx[0] += lu;
        f->cod[a] = (u8) sym(m, K_COD, 1, f->cod[a], cx, 10, 3);
        run = f->cod[a] ? 0 : run + 1;
      }
  }
  Fi(s->nsb,
    const i32 * o = s->hil + 16 * i;
    int c = 0, u = 0, k;
    Fj(16, if (o[j] >= 0) { if (f->cod[o[j]]) c = 1; else u = 1; });
    if (c && u) { f->sbk[i] = 1;  continue; }
    k = misc(m, 20, 1, f->sbk[i] == 1, (u32) c * 2 + (o[15] < 0));
    f->sbk[i] = (u8) (k ? 1 : c ? 2 : 0));
}

static int mvc(th_model * m, int v, const i8 * const * nb, int k, const u32 * ex) {
  int a = nb[0][k], b = nb[1][k], c = nb[2][k], med, i, r;
  u32 cx[7], g;
  med = MAX(MIN(a, b), MIN(MAX(a, b), c));
  g = (u32) k;
  Fi(7, cx[i] = 0);
  cx[0] = g;
  cx[1] = (u32) (med + 32) << 1 | g;
  cx[2] = ((u32) (a + 32) << 7 | (u32) (b + 32)) << 1 | g;
  cx[3] = (u32) (nb[3][k] + 32) << 1 | g;
  cx[4] = ex[0] << 1 | g;
  cx[5] = ((u32) (nb[4][k] + 32) << 7 | (u32) (med + 32)) << 1 | g;
  cx[6] = ex[0] << 7 << 1 | (u32) (med + 32) << 1 | g;
  Fi(7, cx[i] = cx[i] * 16 + (u32) i);
  r = sym(m, K_MV, 6, (u32) (v + 32), cx, 7, 1) - 32;
  FATAL_UNLESS(r >= -31, "corrupt Theora vector");
  return r;
}

static void modes(th_model * m, th_state * t, const th_setup * s, th_frame * f) {
  static const i8 Z0[2] = { 0, 0 };
  int i, k, w = s->mbw, nh = s->nh[0];
  i8 l1[2] = { 0, 0 }, l2[2] = { 0, 0 };
  u8 * ok = t->mvok;
  if (!f->inter) {
    memset(f->mode, TM_INTRA, (sz) s->nmb);
    memset(f->mv, 0, 2 * (sz) s->at0[1]);
    return;
  }
  memset(ok, 0, (sz) s->nmb);
  Fi(s->nmb,
    int b = s->mbseq[i], x = b % w, y = b / w, a = th_mbblk(s, b, 0), md;
    int cd = f->cod[a] | f->cod[a + 1] << 1 | f->cod[a + nh] << 2 |
             f->cod[a + nh + 1] << 3;
    const i8 * nb[5];
    u32 ml = x && ok[b - 1] ? f->mode[b - 1] : 8,
        mu = y && ok[b - w] ? f->mode[b - w] : 8,
        mr = x + 1 < w && ok[b + 1] ? f->mode[b + 1] : 8,
        md2 = y + 1 < s->mbh && ok[b + w] ? f->mode[b + w] : 8,
        ur = y && x + 1 < w && ok[b - w + 1] ? f->mode[b - w + 1] : 8,
        cx[8], pm = t->pmode[b];
    i8 v[2] = { 0, 0 };
    if (!cd) {
      f->mode[b] = TM_NOMV;
      Fk(4, i8 * p = f->mv + 2 * (a + (k & 1) + (k >> 1) * nh);  p[0] = p[1] = 0);
      continue;
    }
    cx[0] = 0;
    cx[1] = ml * 9 + mu;
    cx[2] = ((ml * 9 + mu) * 9 + ur) * 9 + pm;
    cx[3] = (u32) cd * 9 + pm;
    cx[4] = m->last[0] >> 3 & 7;
    cx[5] = (u32) ((l1[0] || l1[1]) + 2 * (l1[0] == l2[0] && l1[1] == l2[1])) * 16 +
            (u32) cd;
    cx[6] = (mr * 9 + md2) * 9 + ml;
    cx[7] = (u32) (qm(m, t->nz[a]) + qm(m, t->nz[a + 1])) * 16 + qm(m, t->age[a]);
    Fk(8, cx[k] = cx[k] * 16 + (u32) k);
    f->mode[b] = (u8) (md = sym(m, K_MODE, 3, f->mode[b], cx, 8, 1));
    nb[0] = l1;  nb[1] = x ? f->mv + 2 * (a - 1) : Z0;
    nb[2] = y ? f->mv + 2 * (a - nh) : Z0;
    nb[3] = l2;  nb[4] = t->pmv + 2 * b;
    if (x && !ok[b - 1]) nb[1] = t->pmv + 2 * (b - 1);
    if (y && !ok[b - w]) nb[2] = t->pmv + 2 * (b - w);
    switch (md) {
    case TM_FOUR:
      Fk(4,
        i8 * p = f->mv + 2 * (a + (k & 1) + (k >> 1) * nh);
        const i8 * n4[5];
        u32 ex;
        if (!(cd >> k & 1)) { p[0] = p[1] = 0;  continue; }
        n4[0] = k & 1 ? p - 2 : nb[1];  n4[1] = k > 1 ? p - 2 * nh : nb[2];
        n4[2] = v;  n4[3] = l1;  n4[4] = nb[4];
        ex = 1u + (u32) k;
        p[0] = (i8) mvc(m, p[0], n4, 0, &ex);
        ex = (u32) (p[0] + 64);
        p[1] = (i8) mvc(m, p[1], n4, 1, &ex);
        v[0] = p[0];  v[1] = p[1]);
      memcpy(l2, l1, 2);  memcpy(l1, v, 2);
      ok[b] = 1;
      t->pmv[2 * b] = v[0];  t->pmv[2 * b + 1] = v[1];
      continue;
    case TM_MV: case TM_GOLDMV: {
      u32 ex = md == TM_MV ? 0 : 8;
      v[0] = (i8) mvc(m, f->mv[2 * a], nb, 0, &ex);
      ex = (u32) (v[0] + 64) + (md == TM_MV ? 0 : 128);
      v[1] = (i8) mvc(m, f->mv[2 * a + 1], nb, 1, &ex);
      if (md == TM_MV) { memcpy(l2, l1, 2);  memcpy(l1, v, 2); }
      break; }
    case TM_LAST: memcpy(v, l1, 2);  break;
    case TM_LAST2: memcpy(v, l2, 2);  memcpy(l2, l1, 2);  memcpy(l1, v, 2);  break;
    default: break;
    }
    ok[b] = 1;
    t->pmv[2 * b] = v[0];  t->pmv[2 * b + 1] = v[1];
    Fk(4,
      i8 * p = f->mv + 2 * (a + (k & 1) + (k >> 1) * nh);
      p[0] = v[0];  p[1] = v[1]));
  Fi(s->nmb, t->pmode[i] = ok[i] ? f->mode[i] : 8);
}

static void quants(th_model * m, th_state * t, const th_setup * s, th_frame * f) {
  int pl, x, y, i;
  if (f->nq == 1) { memset(f->qi, 0, (sz) s->nf);  return; }
  for (pl = 0; pl < 3; pl++) {
    int nh = s->nh[pl], nv = s->nv[pl], a = s->at0[pl], prev = 0;
    for (y = 0; y < nv; y++)
      for (x = 0; x < nh; x++, a++) {
        u32 l = 3, u = 3, ur = 3, lu = 3, md = f->mode[mbof(s, pl, x, y)], cx[8], g;
        if (!f->cod[a]) continue;
        if (x && f->cod[a - 1]) l = f->qi[a - 1];
        if (y && f->cod[a - nh]) u = f->qi[a - nh];
        if (y && x + 1 < nh && f->cod[a - nh + 1]) ur = f->qi[a - nh + 1];
        if (pl) {
          int b = (s->pf & 2 ? y : 2 * y) * s->nh[0] + (s->pf & 1 ? x : 2 * x);
          lu = pl == 2 && f->cod[a - nh * nv] ? 4u + f->qi[a - nh * nv]
             : f->cod[b] ? f->qi[b] : 3;
        }
        g = (u32) (pl > 0) << 3 | lu;
        cx[0] = 0;
        cx[1] = (l << 4 | u << 2 | ur) << 4 | g;
        cx[2] = ((u32) t->pqi[a] << 4 | l << 2 | u) << 4 | g;
        cx[3] = md << 4 | g;
        cx[4] = ((u32) prev << 4 | md) << 4 | g;
        cx[5] = ((u32) t->pqi[a] << 4 | qm(m, t->nz[a])) << 4 | g;
        cx[6] = qm(m, t->age[a]) << 6 | l << 4 | g;
        cx[7] = (u32) (y * nh + x) << 2 | (u32) pl;
        Fi(8, cx[i] = (cx[i] * 16 + (u32) i) * 4 + (u32) f->nq);
        f->qi[a] = (u8) sym(m, K_QI, 2, f->qi[a], cx, 8, 1);
        FATAL_UNLESS(f->qi[a] < f->nq, "corrupt Theora quantiser");
        prev = (prev * 4 + f->qi[a]) & 63;
      }
  }
}

static INLINE u32 qb(int v) {
  int k;
  if (v < 8) return (u32) v;
  k = (int) blr_ilog((u32) v) - 3;
  return (u32) (4 * k + (v >> k));
}

static int big(th_model * m, const u32 * cx, int v, int lv) {
  int k = 0, i, w = m->d ? 0 : (int) blr_ilog((u32) v + 1) - 1, r = 1;
#define BIG(id, b) bigbit(m, cx, id, b, lv)
  while (BIG(k, k < w)) if (++k > 9) FATAL("corrupt Theora coefficient");
  for (i = k - 1; i >= 0; i--)
    r = r << 1 | BIG(i == k - 1 ? 16 + k : i == k - 2 ? 32 + 2 * k + (r & 1) : 60,
                     (v + 1) >> i & 1);
  return r - 1;
}

static const u8 IZZ[64] = {
  0, 1, 5, 6, 14, 15, 27, 28, 2, 4, 7, 13, 16, 26, 29, 42,
  3, 8, 12, 17, 25, 30, 41, 43, 9, 11, 18, 24, 31, 40, 44, 53,
  10, 19, 23, 32, 39, 45, 52, 54, 20, 22, 33, 38, 46, 51, 55, 60,
  21, 34, 37, 47, 50, 56, 59, 61, 35, 36, 48, 49, 57, 58, 62, 63
};

static INLINE int pops(uint64_t v) {
#if defined(BLR_CM_AVX2) && defined(__POPCNT__)
  return (int) __builtin_popcountll(v);
#else
  v -= v >> 1 & 0x5555555555555555ULL;
  v = (v & 0x3333333333333333ULL) + (v >> 2 & 0x3333333333333333ULL);
  v = (v + (v >> 4)) & 0x0F0F0F0F0F0F0F0FULL;
  return (int) (v * 0x0101010101010101ULL >> 56);
#endif
}

static INLINE int top6(uint64_t v) {
#if defined(__GNUC__)
  return v ? 63 - __builtin_clzll(v) : 0;
#else
  int n = 0;
  while (v >>= 1) n++;
  return n;
#endif
}

static INLINE u32 ahead(const th_model * m, const u16 * t, const u8 * s, int z) {
  int a, b;
  if (z > 61) return 0;
  a = TH_ZZ[z + 1];  b = TH_ZZ[z + 2];
  if (s) return qm(m, s[a] + s[b]);
  return qm(m, t[a + 2 * (a >> 3) + PW + 1] + t[b + 2 * (b >> 3) + PW + 1]);
}

static INLINE void zero(void * p, sz n) {
#if defined(BLR_CM_AVX2)
  sz i;
  for (i = 0; i < n; i += 32)
    _mm256_storeu_si256((__m256i *) (void *) ((u8 *) p + i), _mm256_setzero_si256());
#else
  memset(p, 0, n);
#endif
}

static INLINE void copy64(i8 * d, const i8 * s) {
#if defined(BLR_CM_AVX2)
  int i;
  for (i = 0; i < 64; i += 32)
    _mm256_storeu_si256((__m256i *) (void *) (d + i),
                        _mm256_loadu_si256((const __m256i *) (const void *) (s + i)));
#else
  memcpy(d, s, 64);
#endif
}

static INLINE void smooth(const u16 * t, u16 * g) {
  int y;
  for (y = 1; y < 9; y++) {
    const u16 * p = t + y * PW + 1;
#if defined(BLR_CM_AVX2)
#define L16(q) _mm_loadu_si128((const __m128i *) (const void *) (q))
    __m128i a = _mm_add_epi16(_mm_add_epi16(L16(p + 1), L16(p + PW)),
                              _mm_slli_epi16(L16(p), 1));
    a = _mm_add_epi16(_mm_slli_epi16(a, 1),
                      _mm_add_epi16(L16(p - 1), L16(p - PW)));
    _mm_storeu_si128((__m128i *) (void *) (g + y * PW + 1), a);
#else
    int x;
    for (x = 0; x < 8; x++, p++)
      g[y * PW + 1 + x] = (u16) (4 * p[0] + 2 * (p[1] + p[PW]) + p[-1] + p[-PW]);
#endif
  }
}

static const i8 NONE[64];

static INLINE void abs64(u8 * d, const i8 * a) {
  int i;
#if defined(BLR_CM_AVX2)
#define L32(q) _mm256_loadu_si256((const __m256i *) (const void *) (q))
#define S32(q, v) _mm256_storeu_si256((__m256i *) (void *) (q), v)
  for (i = 0; i < 64; i += 32) S32(d + i, _mm256_abs_epi8(L32(a + i)));
#else
  Fi(64, d[i] = (u8) ABS(a[i]));
#endif
}

static INLINE void sum64(u8 * d, const i8 * a) {
  int i;
#if defined(BLR_CM_AVX2)
  for (i = 0; i < 64; i += 32)
    S32(d + i, _mm256_adds_epu8(L32(d + i), _mm256_abs_epi8(L32(a + i))));
#else
  Fi(64, int e = d[i] + ABS(a[i]);  d[i] = (u8) MIN(e, 255));
#endif
}

static INLINE void gather(blk * b, const th_state * t, const th_setup * s,
                          const th_frame * f, int pl, int x, int y, int a,
                          i8 * old) {
  int nh = s->nh[pl], nv = s->nv[pl], i, j;
  const i8 * o = t->co + 64 * (sz) a;
  int il = x ? a - 1 : y ? a - nh : -1, iu = y ? a - nh : il;
  int iul = x && y ? a - nh - 1 : iu, iur = y && x + 1 < nh ? a - nh + 1 : iu;
  int ir = x + 1 < nh ? a + 1 : -1, id = y + 1 < nv ? a + nh : -1;
#define CO(k) ((k) < 0 ? NONE : t->co + 64 * (sz) (k))
#define MA(k) ((k) < 0 ? 0 : t->mask[k])
  const i8 * l = CO(il), * u = CO(iu), * ul = CO(iul), * ur = CO(iur);
  copy64(old, o);
  b->lc = l;  b->uc = u;  b->sc = old;  b->cc = b->yc = NONE;
  b->ml = MA(il);  b->mu = MA(iu);  b->ms = MA(a);  b->mr = MA(ir);  b->md = MA(id);
  b->mc = 0;
  abs64(b->l, l);  abs64(b->u, u);  abs64(b->s, o);  abs64(b->b, CO(ir));
  sum64(b->b, CO(id));
  for (i = 0; i < 8; i++) {
#if defined(BLR_CM_AVX2)
#define LB(p) _mm_loadl_epi64((const __m128i *) (const void *) ((p) + 8 * i))
#define WB(v) _mm_cvtepu8_epi16(v)
    __m128i v = _mm_add_epi16(WB(LB(b->l)), WB(LB(b->u)));
    v = _mm_add_epi16(_mm_slli_epi16(v, 1), _mm_add_epi16(
          WB(_mm_abs_epi8(LB(ul))), WB(_mm_abs_epi8(LB(ur)))));
    _mm_storeu_si128((__m128i *) (void *) (b->t + (i + 1) * PW + 1), v);
    v = _mm_add_epi16(_mm_slli_epi16(WB(LB(b->s)), 2), WB(LB(b->b)));
    _mm_storeu_si128((__m128i *) (void *) (b->v + (i + 1) * PW + 1), v);
#else
    for (j = 0; j < 8; j++) {
      int k = i * 8 + j, q = (i + 1) * PW + j + 1;
      b->t[q] = (u16) (2 * b->l[k] + 2 * b->u[k] + ABS(ul[k]) + ABS(ur[k]));
      b->v[q] = (u16) (4 * b->s[k] + b->b[k]);
    }
#endif
  }
  smooth(b->t, b->g);  smooth(b->v, b->h);
  zero(b->c, 64);
  if (pl) {
    int k = (s->pf & 2 ? y : 2 * y) * s->nh[0] + (s->pf & 1 ? x : 2 * x);
    int k2 = k + (s->pf & 1 ? 0 : 1), dn = s->pf & 2 ? 0 : s->nh[0], q[4];
    if (s->pf == 3 && f->cod[k]) b->yc = t->co + 64 * (sz) k;
    if (pl == 2 && f->cod[a - nh * nv]) {
      b->cc = o - 64 * (sz) (nh * nv);  b->mc = t->mask[a - nh * nv];
      abs64(b->c, b->cc);
    } else {
      q[0] = k;  q[1] = k2;  q[2] = k + dn;  q[3] = k2 + dn;
      for (j = 0; j < 4; j++)
        if (f->cod[q[j]]) {
          sum64(b->c, t->co + 64 * (sz) q[j]);
          b->mc |= t->mask[q[j]];
        }
    }
  }
}

static void edges(blk * b, const th_pic * p, int pl, int x, int y, const u8 * pr) {
  const u8 * c = tp_at(p, p->cur, pl, x, y);
  int st = p->st[pl], v, k;
  i32 l[8], u[8];
  b->hl = x > 0;  b->hu = y > 0;
  Fk(8, l[k] = x ? c[k * st - 1] - pr[(k + 1) * TP_ST] : 0;
        u[k] = y ? c[k - st] - pr[k + 1] : 0);
#if defined(BLR_CM_AVX2)
  { __m256i t[8], a = _mm256_setzero_si256(), e = a;
    cos_cols(t);
    Fk(8, a = _mm256_add_epi32(a, _mm256_mullo_epi32(t[k], _mm256_set1_epi32(l[k])));
          e = _mm256_add_epi32(e, _mm256_mullo_epi32(t[k], _mm256_set1_epi32(u[k]))));
    S32(b->el, a);  S32(b->eu, e);  (void) v; }
#else
  for (v = 0; v < 8; v++) {
    i32 a = 0, e = 0;
    Fk(8, a += COSB[v][k] * l[k];  e += COSB[v][k] * u[k]);
    b->el[v] = a;  b->eu[v] = e;
  }
#endif
}

static const tm_qt * qtab(th_state * t, const th_setup * s, int in, int pl, int qi) {
  tm_qt * q = t->qt[in][pl][qi];
  int i;
  if (q) return q;
  q = t->qt[in][pl][qi] = xmalloc(sizeof *q);
  Fi(64,
    int r = TH_ZZ[i];
    u32 v = s->qm[in][pl][qi][i];
    v = MAX(v, 1);
    q->q[r] = (i32) v;  q->rq[r] = (i32) (65536 / v);
    q->rl[r] = 0x7FFFFFFF / (BC[r & 7] * (i32) v);
    q->ru[r] = 0x7FFFFFFF / (BC[r >> 3] * (i32) v));
  return q;
}

static INLINE void ratio(const i32 * a, const tm_qt * q, i32 * out) {
  int i;
#if defined(BLR_CM_AVX2)
  for (i = 0; i < 64; i += 8) {
    __m256i v = L32(a + i), r = _mm256_slli_epi32(_mm256_abs_epi32(v), 2);
    r = _mm256_srli_epi32(_mm256_mullo_epi32(r, L32(q->rq + i)), 16);
    S32(out + i, _mm256_sign_epi32(r, v));
  }
#else
  Fi(64,
    u32 v = (u32) ABS(a[i]) * 4 * (u32) q->rq[i] >> 16;
    out[i] = a[i] < 0 ? -(i32) v : (i32) v);
#endif
}

static uint64_t clip_mask(const i32 * f, u8 * p) {
  uint64_t k = 0, b;
  int i;
#if defined(BLR_CM_AVX2)
  const __m256i px = _mm256_setr_epi32(0, 4, 1, 5, 2, 6, 3, 7);
  for (i = 0; i < 64; i += 32) {
    __m256i u = _mm256_packs_epi32(_mm256_abs_epi32(L32(f + i)),
                                   _mm256_abs_epi32(L32(f + i + 8))),
            v = _mm256_packs_epi32(_mm256_abs_epi32(L32(f + i + 16)),
                                   _mm256_abs_epi32(L32(f + i + 24)));
    u = _mm256_permutevar8x32_epi32(_mm256_packus_epi16(u, v), px);
    S32(p + i, u);
    u = _mm256_cmpeq_epi8(_mm256_max_epu8(u, _mm256_set1_epi8(4)), u);
    k |= (uint64_t) (u32) _mm256_movemask_epi8(u) << i;
  }
#else
  Fi(64, int v = ABS(f[i]);  p[i] = (u8) MIN(v, 255);
         if (v > 3) k |= (uint64_t) 1 << i);
#endif
  k &= ~(uint64_t) 1;  p[0] = 0;
  for (b = 0; k; k &= k - 1) b |= (uint64_t) 1 << IZZ[pops((k & (0 - k)) - 1)];
  return b;
}

static const u8 ZB[64] = {
  0, 1, 1, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 6, 6, 6, 6, 6,
  6, 6, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7,
  7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7
};

static INLINE int lpred(const i32 * w, const int * f) {
  int64_t s = 0;
#if defined(BLR_CM_AVX2)
  __m256i a = L32(w), b = L32(f);
  __m128i r;
  a = _mm256_add_epi64(_mm256_mul_epi32(a, b),
                       _mm256_mul_epi32(_mm256_srli_epi64(a, 32),
                                        _mm256_srli_epi64(b, 32)));
  r = _mm_add_epi64(_mm256_castsi256_si128(a), _mm256_extracti128_si256(a, 1));
  r = _mm_add_epi64(r, _mm_unpackhi_epi64(r, r));
  _mm_storel_epi64((__m128i *) (void *) &s, r);
#else
  int i;
  Fi(NF, s += (int64_t) w[i] * f[i]);
#endif
  return (int) CLAMP(s, 0, 65535 << 12) >> 12;
}

static INLINE void llearn(i32 * w, const int * f, int p, int v) {
  int i, e = MIN(v, 60) * 256 - p, q, s;
  u32 n = 64;
#if defined(BLR_CM_AVX2)
  __m256i a = L32(f), b = _mm256_mullo_epi32(a, a);
  __m128i r = _mm_add_epi32(_mm256_castsi256_si128(b),
                            _mm256_extracti128_si256(b, 1));
  r = _mm_add_epi32(r, _mm_shuffle_epi32(r, 0x4E));
  n += (u32) _mm_cvtsi128_si32(_mm_add_epi32(r, _mm_shuffle_epi32(r, 0xB1)));
#else
  Fi(NF, n += (u32) (f[i] * f[i]));
#endif
  s = (int) blr_ilog(n) - 14;
  e = CLAMP(e, -4096, 4096);
  q = e * 65536 / (int) (s < 0 ? n << -s : n >> s);
#if defined(BLR_CM_AVX2)
  a = _mm256_mullo_epi32(a, _mm256_set1_epi32(q));
  a = _mm256_sra_epi32(_mm256_add_epi32(a, _mm256_set1_epi32(1 << (s + 7))),
                       _mm_cvtsi32_si128(s + 8));
  a = _mm256_add_epi32(a, L32(w));
  a = _mm256_max_epi32(_mm256_min_epi32(a, _mm256_set1_epi32(1 << 24)),
                       _mm256_set1_epi32(-(1 << 24)));
  S32(w, a);  (void) i;
#else
  Fi(NF,
    i32 d = w[i] + ((q * f[i] + (1 << (s + 7))) >> (s + 8));
    w[i] = CLAMP(d, -(1 << 24), 1 << 24));
#endif
}

#define USE(lv)  ((lv) == L_TOP ? U_TOP : (lv) >= L_REC ? U_HIGH : U_MID)
#define SUSE(lv) ((lv) == L_TOP ? S_TOP : (lv) >= L_REC ? S_HIGH : S_LOW)

static INLINE void lines(th_model * m, const u32 * h, int n) {
  int i;
#if defined(BLR_CM_AVX2)
  const __m256i k = _mm256_set1_epi32((int) 0x9E3779B1u);
  __m256i o = _mm256_setr_epi32(0, 1, 2, 3, 4, 5, 6, 7);
  for (i = 0; i < n; i += 8) {
    __m256i v = L32(h + i), a = _mm256_mullo_epi32(v, k);
    a = _mm256_xor_si256(a, _mm256_mullo_epi32(_mm256_srli_epi32(v, 15), k));
    a = _mm256_or_si256(_mm256_srli_epi32(a, 32 - TM_LBITS),
                        _mm256_slli_epi32(o, TM_LBITS));
    S32(m->cx + i, _mm256_slli_epi32(a, 3));
    o = _mm256_add_epi32(o, _mm256_set1_epi32(8));
  }
#else
  Fi(n, m->cx[i] = LINEH(i, h[i]));
#endif
}

static INLINE int coef_bit(th_model * m, int k, int bit, const int lv) {
  m->kind = k;
  m->sel[0] = k * 64 + (m->sel[0] & 63);
  m->ap[0] = (m->ap[0] & ~7u) + (u32) k;  m->ap[1] = (m->ap[1] & ~7u) + (u32) k;
  if (lv < L_HIGH) return tbit81(m, bit, (u32) k);
  m->sel[1] = (m->sel[1] & ~7) + k;
  return lv == L_TOP ? tbit16(m, bit, (u32) k) : tbit8(m, bit, (u32) k);
}

static INLINE int lim18(int v) { return CLAMP(v, -(1 << 18), 1 << 18); }

typedef struct { int sl, su, se, est, sf, sa, z, zb, v, pl, md;  u32 cls; } sgn;

static int sign(th_model * m, const blk * b, const i8 * old, int r,
                const sgn * g, int bit, const int lv) {
  u32 use = SUSE(lv), h[24], am = (u32) MIN(g->v, 3) << 2 | g->cls, z = (u32) g->z;
  u32 sl = (u32) (g->sl + 16), su = (u32) (g->su + 16), se = (u32) (g->se + 16),
      sf = (u32) (g->sf + 16), sa = (u32) (g->sa + 16), xy, lus, pl = (u32) g->pl,
      fe = (u32) (CLAMP(g->est, -63, 63) + 64);
  int n = 0, i;
  xy = (u32) (CLAMP(b->cc[r], -2, 2) + 2) * 5 + (u32) (CLAMP(b->yc[r], -2, 2) + 2);
  lus = (u32) ((CLAMP(b->lc[r], -1, 1) + 1) * 9 + (CLAMP(b->uc[r], -1, 1) + 1) * 3 +
               CLAMP(old[r], -1, 1) + 1);
#define CX(i, e) if (use >> (i) & 1) h[n++] = (e)
  CX(0, se << 4 | am);
  CX(1, (sl << 5 | su) << 4 | am);
  CX(2, (se << 6 | z) << 4 | am);
  CX(3, (sl << 6 | z) << 4 | am);
  CX(4, (su << 6 | z) << 4 | am);
  CX(5, (lus << 6 | z) << 4 | am);
  CX(6, (xy << 6 | z) << 4 | pl);
  CX(7, ((xy << 5 | se) << 3 | (u32) g->zb) << 4 | pl);
  CX(8, (sf << 6 | z) << 4 | am);
  CX(9, (sf << 5 | se) << 4 | am);
  CX(10, (sa << 6 | z) << 4 | am);
  CX(11, ((sa << 5 | se) << 2 | (u32) g->md) << 4 | am);
  CX(12, (sl << 10 | su << 5 | sf) << 4 | am);
  CX(13, (fe << 6 | z) << 4 | am);
  CX(14, (sa << 10 | sf << 5 | se) << 4 | am);
  CX(15, ((fe << 3 | (u32) g->zb) << 3 | (u32) MIN(g->v, 7)) << 4 | g->cls);
  m->kind = K_SIGN;
  Fi(n, m->cx[i] = side(K_SIGN, i, h[i] * 8 + (u32) i));
  if (lv < L_REC) return duo(m, m->cx[0], m->cx[1], bit);
  m->sel[0] = 512 + K_SIGN * 16 + (int) am;
  m->sel[1] = 960 + g->z;
  m->sel[2] = 960 + (int) se;
  m->ap[0] = 3072 + K_SIGN * 32 + am;
  m->ap[1] = 3072 + K_SIGN * 32 + (u32) MIN(g->z, 31);
  return lv == L_TOP ? tbit16s(m, bit, 0) : lv == L_HIGH ? tbit8s(m, bit, 0)
                     : tbit81(m, bit, 0);
}

static INLINE int block_k(th_model * m, th_state * t, const th_setup * s,
                          th_frame * f, int pl, int x, int y, int a, int md,
                          int dcp, const u8 * pr, blk * bp, const int lv) {
  const int rec = lv >= L_REC, inter = md != TM_INTRA, dec = m->d != NULL;
  const int lim = f->cutz > 63 ? 64 : f->cutz - (f->rank[a] >= f->rank[f->cuta]);
  const u32 cls = (u32) (pl > 0) << 1 | (u32) inter;
  const u32 mdc = md == TM_INTRA ? 0 : md == TM_NOMV ? 1
                : md == TM_GOLD || md == TM_GOLDMV ? 3 : 2, mcl = mdc * 3 + (u32) pl;
  const int qz = f->q[f->qi[a]];
  const tm_qt * qt = rec ? qtab(t, s, inter, pl, qz) : NULL,
              * q0 = rec ? qtab(t, s, inter, pl, f->q[0]) : NULL;
  int z = 0, i, nz = 0, sum = 0, m1 = 0, m2 = 0, run = 0, e = f->head[a],
      vdc = 0, ha = 0, last = 0;
  u16 cur[PCUR], * cc = cur + PW;
  i8 * o = t->co + 64 * (sz) a, old[64];
  i32 F[64], A[64], FQ[64], AQ[64];
  uint64_t mk = 0;
  gather(bp, t, s, f, pl, x, y, a, old);
  bp->mp = 0;
  if (rec) {
    edges(bp, &t->pic, pl, x, y, pr);
    if (inter) {
      fdct(pr + TP_ST + 1, F);
      ratio(F, qt, FQ);
      bp->mp = clip_mask(FQ, bp->p);
    } else {
      zero(bp->p, 64);  zero(F, sizeof F);  zero(FQ, sizeof FQ);
    }
  }
  if (lv == L_TOP && t->seen) {
    int am = mdc == 0 || mdc == 3 ? TM_NOMV : mdc == 1 ? TM_GOLD : TM_GOLDMV;
    if (am == TM_NOMV || t->pic.gold != t->pic.prev) {
      u8 ap[TP_BLK];
      i32 v;
      tp_pred(&t->pic, s, f, pl, x, y, am, ap);
      fdct(ap + TP_ST + 1, A);
      if (!inter) A[0] -= 128 * 32;
      else Fi(64, A[i] -= F[i]);
      ratio(A, qt, AQ);
      v = (i32) ((u32) ABS(A[0]) * 4 / (u32) q0->q[0]);
      AQ[0] = (A[0] < 0 ? -v : v) - dcp * 4;
      ha = 1;
    }
  }
  zero(cur, sizeof cur);
  zero(o, 64);
  if (dec) f->head[a] = -1;
  for (;;) {
    const int r = TH_ZZ[z], cu = r & 7, cv = r >> 3, R = (cv + 1) * PW + cu + 1;
    const int c1 = cc[R - 1], c2 = cc[R - PW],
              c3 = cc[R - PW - 1] + cc[R - 2] + cc[R - 2 * PW],
              c4 = cc[R - PW + 1] + cc[R + PW - 1], N = 2 * (c1 + c2) + c3 + c4;
    const int T = bp->t[R], G = bp->g[R], zb = ZB[z];
    int V = 0, H = 0, S = 0, C = 0, P = 0, est = 0, el = 0, eu = 0, lp = 0, v;
    const tm_qt * qq = z ? qt : q0;
    i32 * lw = m->lw[cls][z];
    int ft[NF], form = TH_PLAIN;
    const th_ent * w = NULL;
    u32 use = USE(lv), h[40], zz = ((u32) z << 2 | cls) << 1 | (u32) !run;
    int n = 0;
    {
      V = bp->v[R];  H = bp->h[R];  S = bp->s[r];  C = bp->c[r];
      if (rec) P = bp->p[r];
      ft[0] = T * 4;  ft[1] = G;  ft[2] = S * 16;  ft[3] = H * 2;
      ft[4] = N * 4;  ft[5] = P * 2;  ft[6] = C * 8;
      ft[7] = ha ? MIN(ABS(AQ[r]), 255) * 2 : 0;
      lp = lpred(lw, ft);
    }
    if (rec) {
      if (bp->hl) el = (int) ((int64_t) bp->el[cv] * qq->rl[r] >> 26);
      if (bp->hu) eu = (int) ((int64_t) bp->eu[cu] * qq->ru[r] >> 26);
      if (!z) { el -= bp->hl ? dcp * 8 : 0;  eu -= bp->hu ? dcp * 8 : 0; }
      est = bp->hl && bp->hu ? (el + eu) / 2 : bp->hl ? el : eu;
    }
    { const u32 near = qm(m, c1 + c2), mg = (u32) (MIN(m1, 3) * 4 + MIN(m2, 3)),
                lq = qb(lp / 16), g8 = qm(m, G / 8), ae = (u32) qs(m, ABS(est) / 2);
      const int all = G * 2 + H + 6 * P + 16 * N;
      const u32 RA = qm(m, pops(bp->ml >> z) + pops(bp->mu >> z)),
                RS = qm(m, pops(bp->ms >> z)), RP = qm(m, pops(bp->mp >> z)),
                RB = qm(m, pops(bp->mr >> z) + pops(bp->md >> z));
      CX(0, zz << 8 | qm(m, T) << 4 | near);
      CX(1, zz << 12 | qm(m, S) << 8 | RS << 4 | qm(m, V));
      CX(2, zz << 8 | RA << 4 | mg);
      CX(3, zz << 10 | (u32) MIN(nz, 31) << 5 | (u32) MIN(sum, 31));
      CX(4, zz << 12 | qm(m, c1) << 8 | qm(m, c2) << 4 | qm(m, c3 + c4));
      CX(5, zz << 12 | qm(m, P) << 8 | qm(m, G / 4) << 4 | qm(m, H / 4));
      CX(6, zz << 8 | ae << 4 | qm(m, N));
      CX(7, zz << 12 | qm(m, bp->l[r]) << 8 | qm(m, bp->u[r]) << 4 | qm(m, S));
      CX(8, zz << 12 | qm(m, P) << 8 |
            (z < 63 ? qm(m, bp->p[TH_ZZ[z + 1]]) : 0) << 4 | RP);
      CX(9, zz << 12 | RS << 8 | RA << 4 | (u32) MIN(nz, 15));
      CX(10, zz << 12 | qm(m, bp->b[r]) << 8 | RB << 4 | RA);
      CX(11, zz << 8 | (u32) MIN(run, 15) << 4 | mg);
      CX(12, zz << 12 | qm(m, C) << 8 | qm(m, pops(bp->mc >> z)) << 4 | g8);
      CX(13, (zz << 6 | (u32) qz) << 4 | mcl);
      CX(14, (zz << 8 | ae << 4 | qm(m, P)) << 4 | g8);
      CX(15, zz << 6 | qb(all / 4));
      CX(16, zz << 10 | qb(G) << 4 | qm(m, N));
      CX(17, zz << 10 | qb(all / 4) << 4 | RA);
      CX(18, zz << 6 | lq);
      CX(19, zz << 10 | lq << 4 | near);
      CX(20, (zz << 5 | (u32) (ha ? qs(m, AQ[r]) + 16 : 29)) << 4 | near);
      CX(21, (zz << 4 | (u32) (ha ? qs(m, ABS(AQ[r])) : 13)) << 6 | lq);
      CX(22, zz << 12 | (u32) qs(m, ABS(el) / 2) << 8 |
             (u32) qs(m, ABS(eu) / 2) << 4 | near);
      CX(23, (zz << 6 | lq) << 8 | ae << 4 | qm(m, P));
      CX(24, (zz << 6 | lq) << 4 | (u32) MIN(run, 3) << 2 | (u32) MIN(m1, 3));
      CX(25, (zz << 6 | lq) << 4 | qm(m, C));
      CX(26, zz << 12 | (u32) top6(bp->ml) >> 2 << 8 | (u32) top6(bp->mu) >> 2 << 4 |
             (u32) top6(bp->ms) >> 2);
      CX(27, (zz << 6 | lq) << 4 | mcl);
      CX(28, ((u32) zb << 7 | qb(lp / 4)) << 3 | cls << 1 | !run);
      CX(29, zz << 12 | ahead(m, bp->t, NULL, z) << 8 |
             ahead(m, NULL, bp->s, z) << 4 | near);
      lines(m, h, lv == L_TOP ? 16 : 8);
      m->sel[0] = z;
      m->sel[1] = (int) (cls * 16 + g8) * 8;
      m->sel[2] = (int) (RA * 16 + RS);
      m->ap[0] = (u32) z * 32 + cls * 8;
      m->ap[1] = lq * 32 + cls * 8; }
    if (!run) {
      if (z > lim) break;
      if (coef_bit(m, K_E, e < 0, lv)) {
        llearn(lw, ft, lp, 0);
        break;
      }
    }
    if (!dec) w = f->e + e;
    if (z < 63 || !run)
      if (coef_bit(m, K_Z, !dec && w->pos != z, lv)) {
        FATAL_UNLESS(z < 63, "corrupt Theora block");
        llearn(lw, ft, lp, 0);
        run++;  z++;  m2 = m1;  m1 = 0;
        continue;
      }
    v = 1;
    { int av = dec ? 0 : ABS(w->val), k;
      for (k = 0; k < 5; k++) {
        if (!coef_bit(m, K_M1 + k, av > v, lv)) break;
        v++;
      }
      if (k == 5) {
        u32 cx[8];
        cx[0] = qb(T) << 4;  cx[1] = (u32) z << 4;
        cx[2] = (qb(ABS(est) / 8) << 6 | (u32) zb) << 4;
        cx[3] = (qb(S) << 6 | qb(G / 8)) << 4;
        cx[4] = (qb(c1 + c2) << 6 | qb(m1 + m2)) << 4;
        cx[5] = (qb(P) << 3 | (u32) zb) << 4;
        cx[6] = (qb(C) << 6 | (u32) zb) << 4;
        cx[7] = (qb(N) << 6 | qb(G / 8)) << 4;
        Fi(8, cx[i] |= cls << 2);
        v += big(m, cx, av - v, lv);
      }
      FATAL_UNLESS(v <= 580, "corrupt Theora coefficient");
      { sgn g;
        int sg, c;
        g.sl = qs(m, el / 2);  g.su = qs(m, eu / 2);  g.se = qs(m, est / 2);
        g.est = est;  g.sf = rec && z ? qs(m, FQ[r]) : 0;
        g.sa = ha ? qs(m, AQ[r]) : 13;
        g.z = z;  g.zb = zb;  g.v = v;  g.pl = pl;  g.md = (int) mdc;  g.cls = cls;
        sg = sign(m, bp, old, r, &g, !dec && w->val < 0, lv);
        if (run && (v == 1 ? run < 18 : v < 4 && run < 4))
          form = misc(m, 21, 1, dec ? 0 : w->form,
                      (u32) (MIN(run, 20) * 4 + MIN(v, 3))) ? TH_COMBO : TH_PLAIN;
        llearn(lw, ft, lp, v);
        cc[R] = (u16) v;  sum += v;  nz++;  m2 = m1;  m1 = v;
        mk |= (uint64_t) 1 << z;
        if (sg) v = -v;
        o[r] = (i8) CLAMP(v, -127, 127);
        if (rec) {
          c = lim18(v * qq->q[r]);
          if (!z) { vdc = v;  c = lim18((dcp + v) * qq->q[r]); }
          bp->el[cv] -= c * BC[cu] / 32;  bp->eu[cu] -= c * BC[cv] / 32;
          if (nz == 1 && z && !vdc && dcp) {
            c = lim18(dcp * q0->q[0]);
            bp->el[0] -= c * BC[0] / 32;  bp->eu[0] -= c * BC[0] / 32;
          }
        } } }
    if (dec) {
      th_ent * n2;
      f->e = xgrow(f->e, &f->cape, f->ne + 1, sizeof *f->e, 1024);
      n2 = f->e + f->ne;
      n2->val = (i16) v;  n2->pos = (u8) z;  n2->form = (u8) form;  n2->next = -1;
      if (nz == 1) f->head[a] = (i32) f->ne;
      else f->e[last].next = (i32) f->ne;
      last = (int) f->ne++;
      if (rc_dec_spent(m->d)) FATAL("corrupt Theora archive");
    } else e = w->next;
    run = 0;
    if (z == 63) break;
    z++;
  }
  t->nz[a] = (u8) nz;  t->mask[a] = mk;
  return nz;
}

static INLINE void cdf_up(u16 * f, int v) {
  int i, r = f[0] < 48 ? 3 + (f[0] >> 4) + (f[0] > 7) : 7;
  if (f[0] < 48) f[0]++;
  for (i = 1; i < 16; i++) {
    int to = i > v ? 32768 - 16 + i : i;
    f[i] = (u16) (f[i] + ((to - f[i]) >> r));
  }
}

static INLINE int cdf16(th_model * m, u16 * const * f, const int n, int v) {
  u16 s[17];
  u32 lo, w, r;
  int i, j;
  s[0] = 0;  s[16] = 0;
  for (i = 1; i < 16; i++) {
    u32 a = 0;
    Fj(n, a += f[j][i]);
    s[i] = (u16) (n == 2 ? a : a >> 1);
  }
  if (m->d) {
    u32 t;
    rc_dec_norm(m->d);
    r = m->d->range >> 16;
    t = m->d->code / r;
    for (v = 0, i = 1; i < 16; i++) v += s[i] <= t;
    lo = s[v];  w = (u16) (s[v + 1] - lo);
    m->d->code -= lo * r;
    m->d->range = v == 15 ? m->d->range - lo * r : w * r;
  } else {
    lo = s[v];  w = (u16) (s[v + 1] - lo);
    r = m->e->range >> 16;
    rc_addlow(m->e, lo * r);
    m->e->range = v == 15 ? m->e->range - lo * r : w * r;
    rc_norm(m->e);
  }
  Fj(n, cdf_up(f[j], v));
  return v;
}

static INLINE int raw_bits(th_model * m, int v, int n) {
  if (m->d) return (int) rc_dec_bits(m->d, n);
  rc_enc_bits(m->e, (u32) v, n);
  return v;
}

static INLINE int fast_k(th_model * m, th_state * t, const th_setup * s,
                               th_frame * f, int pl, int x, int y, int a, int md,
                               int dcp, const u8 * pr,
                         blk * bp, const int lv) {
  static const u8 BASE[16] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 4, 5, 7, 11, 3, 5, 0 };
  static const u8 BITS[16] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 2, 6, 1, 6, 0 };
  static const u8 LEAST[16] = { 0, 1, 2, 3, 1, 2, 1, 2, 1, 1, 1, 1, 1, 2, 2, 0 };
  static const u8 ONE[12] = { 1, 4, 6, 8, 9, 10, 10, 11, 11, 11, 11, 12 };
  static const u8 MORE[6] = { 3, 5, 7, 13, 13, 14 };
  const int dec = m->d != NULL;
  const int lim = f->cutz > 63 ? 64 : f->cutz - (f->rank[a] >= f->rank[f->cuta]);
  const int nh = s->nh[pl];
  const u32 cls = (u32) (pl > 0) << 1 | (u32) (md != TM_INTRA);
  const uint64_t ml = x ? t->mask[a - 1] : y ? t->mask[a - nh] : 0,
                 mu = y ? t->mask[a - nh] : ml, ms = t->mask[a];
  const int nc = lv == L_LOW ? 4 : 2;
  i8 * o = t->co + 64 * (sz) a;
  const i8 * cu = y ? o - 64 * (sz) nh : x ? o - 64 : NONE, * cl = x ? o - 64 : cu;
  uint64_t mk = 0;
  int z = 0, e = f->head[a], nz = 0, m1 = 0, m2 = 0, last = 0, sum = 0;
  i8 old[64];
  if (lv == L_LOW) { memcpy(old, o, 64);  memset(o, 0, 64); }
  (void) dcp;  (void) pr;  (void) bp;
  if (dec) f->head[a] = -1;
  while (z <= MIN(lim, 63)) {
    u32 zc = (u32) z << 2 | cls, n2 = (u32) (pops(ml >> z) + pops(mu >> z)),
        n1 = (u32) pops(ms >> z);
    u16 * c[4];
    int k = 0, v = 0, run = 0, form = TH_PLAIN;
    const th_ent * w = NULL;
    if (!dec && e >= 0) {
      w = f->e + e;  run = w->pos - z;  v = ABS(w->val);
      k = v == 1 ? ONE[MIN(run, 11)] : !run && v == 2 ? 2 : MORE[MIN(run, 5)];
    }
    c[0] = m->cdf + 16 * (zc * 16 + MIN(n2, 15));
    c[1] = m->cdf + 16 * (4096 + zc * 32 + (u32) (MIN(m1, 3) * 4 + MIN(m2, 3)) * 2 +
                          (n1 > 2));
    if (nc > 2) {
      int r0 = TH_ZZ[z], r1 = TH_ZZ[MIN(z + 1, 63)], r2 = TH_ZZ[MIN(z + 2, 63)];
      int T0 = ABS(cl[r0]) + ABS(cu[r0]), S0 = ABS(old[r0]);
      int T1 = ABS(cl[r1]) + ABS(cu[r1]) + ABS(cl[r2]) + ABS(cu[r2]);
      int S1 = ABS(old[r1]) + ABS(old[r2]);
      c[2] = m->cdf + 16 * (TM_CDF2 + zc * 64 + qm(m, T0) / 2 * 8 + qm(m, T1) / 2);
      c[3] = m->cdf + 16 * (TM_CDF2 + 16384 + zc * 64 + (u32) MIN(S0, 3) * 16 +
                            (u32) MIN(S1, 3) * 4 + qm(m, sum) / 4);
    }
    m->kind = K_E;
    k = cdf16(m, c, nc, k);
    if (!k) break;
    FATAL_UNLESS(k < 15, "corrupt Theora block");
    m->kind = K_Z;
    run = BASE[k] + (BITS[k] ? raw_bits(m, run - BASE[k], BITS[k]) : 0);
    FATAL_UNLESS(z + run < 64, "corrupt Theora block");
    if (k == 3 || (LEAST[k] == 2 && k != 2)) {
      int l = LEAST[k], q;
      u16 * g[2];
      g[0] = m->cdf + 16 * (4096 * 3 + (l - 2) * 512 + (int) cls * 128 + z);
      g[1] = g[0] + 16 * (64 - z + MIN(m1 + m2, 63));
      m->kind = K_M1;
      q = cdf16(m, g, 2, MIN(v - l, 15));
      if (q == 15) {
        u32 cx[2];
        cx[0] = (u32) MIN(z, 7) << 4 | cls;  cx[1] = (u32) (MIN(m1, 63) << 4) | cls;
        q += big(m, cx, v - l - 15, L_LOW);
      }
      v = l + q;
    } else v = LEAST[k];
    FATAL_UNLESS(v <= 580, "corrupt Theora coefficient");
    m->kind = K_SIGN;
    { int sg = raw_bits(m, !dec && w->val < 0, 1);
      if (run && (v == 1 ? run < 18 : v < 4 && run < 4))
        form = misc(m, 21, 1, dec ? 0 : w->form,
                    (u32) (MIN(run, 20) * 4 + MIN(v, 3))) ? TH_COMBO : TH_PLAIN;
      m2 = run ? 0 : m1;  m1 = v;  nz++;  z += run;
      mk |= (uint64_t) 1 << z;  sum += v;
      if (nc > 2) o[TH_ZZ[z]] = (i8) (sg ? -MIN(v, 127) : MIN(v, 127));
      if (dec) {
        th_ent * n;
        f->e = xgrow(f->e, &f->cape, f->ne + 1, sizeof *f->e, 1024);
        n = f->e + f->ne;
        n->val = (i16) (sg ? -v : v);  n->pos = (u8) z;
        n->form = (u8) form;  n->next = -1;
        if (nz == 1) f->head[a] = (i32) f->ne;
        else f->e[last].next = (i32) f->ne;
        last = (int) f->ne++;
        if (rc_dec_spent(m->d)) FATAL("corrupt Theora archive");
      } else e = w->next; }
    z++;
  }
  t->nz[a] = (u8) nz;  t->mask[a] = mk;
  return nz;
}

#define BLOCK(name, fn, lv) \
  static NOINLINE int name(th_model * m, th_state * t, const th_setup * s, \
                           th_frame * f, int pl, int x, int y, int a, int md, \
                           int dcp, const u8 * pr, blk * bp) { \
    return fn(m, t, s, f, pl, x, y, a, md, dcp, pr, bp, lv); \
  }
BLOCK(block_fast, fast_k, L_FAST)
BLOCK(block_low, fast_k, L_LOW)
BLOCK(block_mid0, block_k, L_MID0)
BLOCK(block_mid, block_k, L_MID)
BLOCK(block_rec, block_k, L_REC)
BLOCK(block_high, block_k, L_HIGH)
BLOCK(block_top, block_k, L_TOP)

typedef int block_fn(th_model *, th_state *, const th_setup *, th_frame *, int,
                     int, int, int, int, int, const u8 *, blk *);
static block_fn * const BLOCKS[L_TOP + 1] = {
  block_fast, block_low, block_mid0, block_mid, block_rec, block_high, block_top
};

static int dc_pred(const th_state * t, const th_setup * s, const th_frame * f,
                   int pl, int x, int y, int a, int ref, int last) {
  int nh = s->nh[pl], mask = 0, p, l = 0, dl = 0, d = 0, dr = 0;
#define SAME(b, xx, yy) (f->cod[b] && refof(f->mode[mbof(s, pl, xx, yy)]) == ref)
  if (x && SAME(a - 1, x - 1, y)) { mask |= 1;  l = t->dc[a - 1]; }
  if (y) {
    if (x && SAME(a - nh - 1, x - 1, y - 1)) { mask |= 2;  dl = t->dc[a - nh - 1]; }
    if (SAME(a - nh, x, y - 1)) { mask |= 4;  d = t->dc[a - nh]; }
    if (x + 1 < nh && SAME(a - nh + 1, x + 1, y - 1)) {
      mask |= 8;  dr = t->dc[a - nh + 1];
    }
  }
  switch (mask) {
  case 0: return last;
  case 1: case 3: return l;
  case 2: return dl;
  case 4: case 6: case 12: return d;
  case 5: return (l + d) / 2;
  case 8: return dr;
  case 9: case 11: case 13: return (75 * l + 53 * dr) / 128;
  case 10: return (dl + dr) / 2;
  case 14: return (3 * dl + 10 * d + 3 * dr) / 16;
  }
  p = (29 * (l + d) - 26 * dl) / 32;
  return ABS(p - d) > 128 ? d : ABS(p - l) > 128 ? l : ABS(p - dl) > 128 ? dl : p;
}

static void splits(th_model * m, const th_setup * s, th_frame * f) {
  int i, empty = 0, k;
  Fi(f->ncod, empty += f->head[f->list[i]] < 0);
  k = !f->nsplit ? 0 : f->nsplit == 1 && f->split[0] == (u32) empty ? 1 : 2;
  k = misc(m, 22, 2, (u32) k, m->last[0] & 1);
  if (k == 1) {
    f->split = xgrow(f->split, &f->caps, 1, sizeof *f->split, 64);
    f->split[0] = (u32) empty;  f->nsplit = 1;
  } else if (k == 2) {
    u32 at = 0;
    f->nsplit = (int) plain(m, 23, 21, (u32) f->nsplit);
    FATAL_UNLESS(f->nsplit <= s->nf, "corrupt Theora frame");
    f->split = xgrow(f->split, &f->caps, (sz) f->nsplit + 1, sizeof *f->split, 64);
    Fi(f->nsplit, f->split[i] = at + plain(m, 24, 22, f->split[i] - at);  at = f->split[i]);
  } else f->nsplit = 0;
}

static void frame(th_model * m, th_state * t, const th_setup * s, th_frame * f) {
  const int rec = m->lv >= L_REC;
  int pl, x, y, i;
  blk b;
  memset(&b, 0, sizeof b);
  header(m, t, s, f);
  flags(m, t, s, f);
  modes(m, t, s, f);
  quants(m, t, s, f);
  if (m->d) {
    int n = 0;
    f->ne = 0;
    Fi(16 * s->nsb, int a = s->hil[i];  if (a >= 0 && f->cod[a]) f->list[n++] = a);
    f->ncod = n;
  }
  f->cut = misc(m, 25, 1, (u32) f->cut, 0);
  if (f->cut) {
    f->cutz = (int) plain(m, 26, 7, (u32) f->cutz);
    f->cuta = (int) plain(m, 27, 21, (u32) f->cuta);
    FATAL_UNLESS(f->cutz <= 64 && f->cuta < s->nf, "corrupt Theora frame");
    memset(f->rank, 0, (sz) s->nf * sizeof *f->rank);
    Fi(f->ncod, f->rank[f->list[i]] = i);
  } else f->cutz = 64;
  if (rec) tp_begin(&t->pic);
  for (pl = 0; pl < 3; pl++) {
    int last[3] = { 0, 0, 0 }, nh = s->nh[pl], a = s->at0[pl];
    for (y = 0; y < s->nv[pl]; y++)
      for (x = 0; x < nh; x++, a++) {
        u8 pr[TP_BLK];
        i16 c[64];
        int md, r, p, e, z = -1, v = 0;
        const u16 * Q;
        if (!f->cod[a]) {
          if (rec) tp_copy(&t->pic, pl, x, y);
          t->age[a] = (u8) MIN(t->age[a] + 1, 255);
          continue;
        }
        md = f->mode[mbof(s, pl, x, y)];  r = refof(md);
        if (!rec) {
          BLOCKS[m->lv](m, t, s, f, pl, x, y, a, md, 0, NULL, &b);
          t->age[a] = 0;
          continue;
        }
        p = dc_pred(t, s, f, pl, x, y, a, r, last[r]);
        tp_pred(&t->pic, s, f, pl, x, y, md, pr);
        BLOCKS[m->lv](m, t, s, f, pl, x, y, a, md, p, pr, &b);
        t->age[a] = 0;
        Q = s->qm[r != 0][pl][f->q[f->qi[a]]];
        memset(c, 0, sizeof c);
        for (e = f->head[a]; e >= 0; e = f->e[e].next) {
          z = f->e[e].pos;
          if (z) c[TH_ZZ[z]] = (i16) (f->e[e].val * Q[z]);
          else v = f->e[e].val;
        }
        v = (i16) (v + p);
        t->dc[a] = (i16) v;  last[r] = v;
        c[0] = (i16) (v * s->qm[r != 0][pl][f->q[0]][0]);
        tp_put(&t->pic, pl, x, y, pr, c, z);
      }
  }
  if (rec) tp_end(&t->pic, s, f);
  t->seen = 1;
  memcpy(t->pcod, f->cod, (sz) s->nf);
  Fi(s->nf, if (f->cod[i]) t->pqi[i] = f->qi[i]);
  splits(m, s, f);
}

#define HTB(o, v) ((u32) (o) << TM_BBITS | (H32((v) + (u32) (o) * 77777u) ^ \
                   H32((v) >> 13)) >> (32 - TM_BBITS))

static void byte_setup(th_model * m) {
  sz i;
  m->btab = xmalloc(((sz) TM_NBC << TM_BBITS) * sizeof *m->btab);
  Fi((sz) TM_NBC << TM_BBITS, m->btab[i] = 1u << 31);
  m->hist = xcalloc(TM_HIST, 1);
  m->hhead = xcalloc(4096, sizeof *m->hhead);
}

#define TM_NBCDF (4096 + 256 + 32768)

static void bytes_fast(th_model * m, u8 * b, sz n) {
  sz i, at;
  if (!m->bcdf) {
    m->bcdf = xmalloc((sz) TM_NBCDF * 16 * sizeof *m->bcdf);
    Fi((sz) TM_NBCDF * 16, m->bcdf[i] = (u16) (i % 16 * 2048));
    m->hist = xcalloc(4, 1);
  }
  m->kind = K_BYTE;
  for (at = 0; at < n; at++) {
    u32 c1 = m->hist[0], h = H32(c1 | (u32) m->hist[1] << 8 | (u32) m->hist[2] << 16);
    u16 * f[2];
    int c, d;
    f[0] = m->bcdf + 16 * (4096 + c1);
    f[1] = m->bcdf + 16 * (4352 + (h >> 17));
    c = cdf16(m, f, 2, b[at] >> 4);
    f[0] = m->bcdf + 16 * (c1 << 4 | (u32) c);
    f[1] = m->bcdf + 16 * (4352 + (H32(h + (u32) c + 1) >> 17));
    d = cdf16(m, f, 2, b[at] & 15);
    b[at] = (u8) (c << 4 | d);
    m->hist[2] = m->hist[1];  m->hist[1] = (u8) c1;  m->hist[0] = b[at];
    if (rc_spent(m)) FATAL("corrupt Theora archive");
  }
}

static void bytes(th_model * m, u8 * b, sz n) {
  u32 * tab = m->tab, h, len = 0;
  sz i, at;
  int j, k;
  if (m->lv < L_MID0) { bytes_fast(m, b, n);  return; }
  if (!m->btab) byte_setup(m);
#define BACK(k) (m->hist[(m->hn - (k)) & (TM_HIST - 1)])
  for (at = 0; at < n; at++) {
    u32 c1 = BACK(1), c4 = c1 | (u32) BACK(2) << 8 | (u32) BACK(3) << 16 |
                           (u32) BACK(4) << 24;
    u32 node = 1, cx[TM_NBC], mb = 0;
    int c;
    if (!(m->hn & 65535) && m->wait) m->wait--;
    if (m->wait) {
      c = (int) tm_raw(m, b[at], 8);
    } else {
      if (len) mb = 256u + m->hist[m->hmatch & (TM_HIST - 1)];
      cx[0] = 0;  cx[1] = c1;  cx[2] = c4 & 0xFFFF;  cx[3] = c4 & 0xFFFFFF;
      cx[4] = c4;  cx[5] = c4 ^ H32((u32) BACK(5) | (u32) BACK(6) << 8);
      cx[6] = mb << 4 | MIN(len, 15);  cx[7] = (u32) BACK(4) << 8 | 1u << 20;
      Fi(8, cx[i] = H32(cx[i] + 1) ^ cx[i] >> 9);
      m->tab = m->btab;  m->kind = K_BYTE;  m->used = 0;
      for (k = 7; k >= 0; k--) {
        int e = len && (mb | 256) >> (k + 1) == node ? 1 + (int) (mb >> k & 1) : 0;
        Fj(8, m->cx[j] = HTB(j, cx[j] + node * 0x2F0B4C47u));
        m->sel[0] = 512 + K_BYTE * 16 +
                    (e ? MIN((int) blr_ilog(len), 7) * 2 + e - 1 : 0);
        m->sel[1] = 640 + (int) node / 2;
        m->sel[2] = 800 + (int) (c1 >> 5) * 8 + k;
        m->ap[0] = 3072 + (u32) K_BYTE * 32 + (u32) e;
        m->ap[1] = 3840 + node;
        node = node * 2 + (u32) tbit8s(m, b[at] >> k & 1, 0);
      }
      m->tab = tab;  m->bused += m->used;
      c = (int) (node & 255);
    }
    b[at] = (u8) c;
    if (len && m->hist[m->hmatch & (TM_HIST - 1)] == c) { len++;  m->hmatch++; }
    else len = 0;
    m->hist[m->hn++ & (TM_HIST - 1)] = (u8) c;
    h = H32(c | (u32) BACK(2) << 8 | (u32) BACK(3) << 16 | (u32) BACK(4) << 24) >> 20;
    if (!len && m->hhead[h]) { m->hmatch = (u32) m->hhead[h];  len = 1; }
    m->hhead[h] = (i32) m->hn;
    if (!(m->hn & 65535) && !m->wait) {
      if (m->hn > 3 * 65536u && m->bused >> 8 > 8 * 65408u) {
        m->wait = m->skip = MIN(2 * m->skip + 1, 31);
      } else m->skip = 0;
      m->bused = 0;
    }
    if (rc_spent(m)) FATAL("corrupt Theora archive");
  }
}

const tm_ops TM_OPS = { frame, misc, bytes };

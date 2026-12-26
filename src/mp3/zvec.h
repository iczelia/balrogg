#ifndef MP3_ZVEC_H
#define MP3_ZVEC_H

#include "mp3/zbase.h"

#if defined(HAVE_SSE2) && defined(__SSE2__)
#include <emmintrin.h>
typedef __m128i vec;
#define v_ld(p)         _mm_loadu_si128((const __m128i *) (const void *) (p))
#define v_st(p, v)      _mm_storeu_si128((__m128i *) (void *) (p), v)
#define v_set16(x)      _mm_set1_epi16((i16) (x))
#define v_set32(x)      _mm_set1_epi32(x)
#define v_add16(a, b)   _mm_add_epi16(a, b)
#define v_sub16(a, b)   _mm_sub_epi16(a, b)
#define v_adds16(a, b)  _mm_adds_epi16(a, b)
#define v_subs16(a, b)  _mm_subs_epi16(a, b)
#define v_mul16(a, b)   _mm_mullo_epi16(a, b)
#define v_mulh16(a, b)  _mm_mulhi_epi16(a, b)
#define v_mulhu16(a, b) _mm_mulhi_epu16(a, b)
#define v_min16(a, b)   _mm_min_epi16(a, b)
#define v_max16(a, b)   _mm_max_epi16(a, b)
#define v_gt16(a, b)    _mm_cmpgt_epi16(a, b)
#define v_sra16(a, n)   _mm_srai_epi16(a, n)
#define v_sll16(a, n)   _mm_slli_epi16(a, n)
#define v_srl16(a, n)   _mm_srli_epi16(a, n)
#define v_madd(a, b)    _mm_madd_epi16(a, b)
#define v_add32(a, b)   _mm_add_epi32(a, b)
#define v_sub32(a, b)   _mm_sub_epi32(a, b)
#define v_sra32(a, n)   _mm_sra_epi32(a, _mm_cvtsi32_si128(n))
#define v_sll32(a, n)   _mm_sll_epi32(a, _mm_cvtsi32_si128(n))
#define v_or(a, b)      _mm_or_si128(a, b)
#define v_and(a, b)     _mm_and_si128(a, b)
#define v_xor(a, b)     _mm_xor_si128(a, b)
#define v_pack(a, b)    _mm_packs_epi32(a, b)
#define v_lo16(a, b)    _mm_unpacklo_epi16(a, b)
#define v_hi16(a, b)    _mm_unpackhi_epi16(a, b)
#define v_wlo(a)        _mm_srai_epi32(_mm_unpacklo_epi16(a, a), 16)
#define v_whi(a)        _mm_srai_epi32(_mm_unpackhi_epi16(a, a), 16)
#define v_odd16(a)      _mm_shufflehi_epi16(_mm_shufflelo_epi16(a, 0xF5), 0xF5)
#define v_setr16(a, b, c, d, e, f, g, h) _mm_setr_epi16(a, b, c, d, e, f, g, h)
#define V_BITS(v)       _mm_castps_si128(_mm_cvtepi32_ps(v))
#define V_INT(v)        _mm_cvttps_epi32(_mm_castsi128_ps(v))

static INLINE vec v_word(const void * p) {
  i32 x;
  memcpy(&x, p, 4);
  return _mm_cvtsi32_si128(x);
}

static INLINE vec v_ld32x4(const void * a, const void * b, const void * c,
                           const void * d) {
  return _mm_unpacklo_epi64(_mm_unpacklo_epi32(v_word(a), v_word(b)),
                            _mm_unpacklo_epi32(v_word(c), v_word(d)));
}

static INLINE void v_st32x4(void * a, void * b, void * c, void * d, vec v) {
  i32 w = _mm_cvtsi128_si32(v);
  i32 x = _mm_cvtsi128_si32(_mm_shuffle_epi32(v, 0x55));
  i32 y = _mm_cvtsi128_si32(_mm_unpackhi_epi64(v, v));
  i32 z = _mm_cvtsi128_si32(_mm_shuffle_epi32(v, 0xFF));
  memcpy(a, &w, 4);  memcpy(b, &x, 4);  memcpy(c, &y, 4);  memcpy(d, &z, 4);
}

static INLINE vec v_abs32(vec a) {
  vec s = _mm_srai_epi32(a, 31);
  return _mm_sub_epi32(_mm_xor_si128(a, s), s);
}

static INLINE i32 v_sum32(vec a) {
  a = _mm_add_epi32(a, _mm_shuffle_epi32(a, 0x4E));
  a = _mm_add_epi32(a, _mm_shuffle_epi32(a, 0xB1));
  return _mm_cvtsi128_si32(a);
}

static INLINE u32 v_or32(vec a) {
  a = _mm_or_si128(a, _mm_shuffle_epi32(a, 0x4E));
  a = _mm_or_si128(a, _mm_shuffle_epi32(a, 0xB1));
  return (u32) _mm_cvtsi128_si32(a);
}

static INLINE vec v_lg32(vec a) {
  return _mm_sub_epi32(_mm_srli_epi32(V_BITS(a), 19), _mm_set1_epi32(127 << 4));
}

static INLINE void v_rsqrt(vec a, vec * pw, vec * fr, vec * lim) {
  vec r = _mm_sub_epi32(_mm_set1_epi32((127 + 12) * (1 << 23) + (127 << 22)),
                        _mm_srli_epi32(V_BITS(a), 1));
  vec x = _mm_and_si128(r, _mm_set1_epi32(0x7f800000));
  vec f = _mm_and_si128(r, _mm_set1_epi32(0x7fffff));
  *pw = V_INT(x);
  *fr = _mm_srli_epi32(_mm_or_si128(f, _mm_set1_epi32(0x800000)), 9);
  *lim = V_INT(_mm_sub_epi32(_mm_set1_epi32((i32) (268u << 23)), x));
}
#elif defined(__ARM_NEON) && defined(__GNUC__) && \
      (defined(__clang__) || __GNUC__ >= 12)
typedef i32 vec __attribute__((__vector_size__(16), __may_alias__));
typedef i32 vec_u __attribute__((__vector_size__(16), __may_alias__,
                                 __aligned__(1)));
typedef i16 v_h __attribute__((__vector_size__(16)));
typedef u16 v_uh __attribute__((__vector_size__(16)));
typedef u32 v_uw __attribute__((__vector_size__(16)));
typedef float v_f __attribute__((__vector_size__(16)));
typedef i16 v_q __attribute__((__vector_size__(8)));
typedef u16 v_uq __attribute__((__vector_size__(8)));

#define V_SHUF          __builtin_shufflevector
#define V_CONV          __builtin_convertvector
#define V_LO(a)         V_CONV(V_SHUF((v_h) (a), (v_h) (a), 0, 1, 2, 3), vec)
#define V_HI(a)         V_CONV(V_SHUF((v_h) (a), (v_h) (a), 4, 5, 6, 7), vec)
#define V_ULO(a)        V_CONV(V_SHUF((v_uh) (a), (v_uh) (a), 0, 1, 2, 3), v_uw)
#define V_UHI(a)        V_CONV(V_SHUF((v_uh) (a), (v_uh) (a), 4, 5, 6, 7), v_uw)
#define V_JOIN(a, b)    \
  ((vec) V_SHUF(V_CONV(a, v_q), V_CONV(b, v_q), 0, 1, 2, 3, 4, 5, 6, 7))
#define V_PICK(m, a, b) (((vec) (m) & (vec) (a)) | (~(vec) (m) & (vec) (b)))

#define v_st(p, v)      (*(vec_u *) (void *) (p) = (v))
#define v_ld(p)         ((vec) *(const vec_u *) (const void *) (p))
#define v_add16(a, b)   ((vec) ((v_uh) (a) + (v_uh) (b)))
#define v_sub16(a, b)   ((vec) ((v_uh) (a) - (v_uh) (b)))
#define v_mul16(a, b)   ((vec) ((v_uh) (a) * (v_uh) (b)))
#define v_gt16(a, b)    ((vec) ((v_h) (a) > (v_h) (b)))
#define v_sra16(a, n)   ((vec) ((v_h) (a) >> (n)))
#define v_sll16(a, n)   ((vec) ((v_uh) (a) << (n)))
#define v_srl16(a, n)   ((vec) ((v_uh) (a) >> (n)))
#define v_add32(a, b)   ((vec) ((v_uw) (a) + (v_uw) (b)))
#define v_sub32(a, b)   ((vec) ((v_uw) (a) - (v_uw) (b)))
#define v_sra32(a, n)   ((a) >> (n))
#define v_sll32(a, n)   ((vec) ((v_uw) (a) << (n)))
#define v_or(a, b)      ((a) | (b))
#define v_and(a, b)     ((a) & (b))
#define v_xor(a, b)     ((a) ^ (b))
#define v_wlo(a)        V_LO(a)
#define v_whi(a)        V_HI(a)
#define v_lo16(a, b)    \
  ((vec) V_SHUF((v_h) (a), (v_h) (b), 0, 8, 1, 9, 2, 10, 3, 11))
#define v_hi16(a, b)    \
  ((vec) V_SHUF((v_h) (a), (v_h) (b), 4, 12, 5, 13, 6, 14, 7, 15))
#define v_odd16(a)      \
  ((vec) V_SHUF((v_h) (a), (v_h) (a), 1, 1, 3, 3, 5, 5, 7, 7))

static INLINE vec v_set32(i32 x) { vec r = {x, x, x, x};  return r; }

static INLINE vec v_setr16(i32 a, i32 b, i32 c, i32 d, i32 e, i32 f, i32 g,
                           i32 h) {
  v_h r = {(i16) a, (i16) b, (i16) c, (i16) d,
           (i16) e, (i16) f, (i16) g, (i16) h};
  return (vec) r;
}

static INLINE vec v_set16(i32 x) { return v_setr16(x, x, x, x, x, x, x, x); }

static INLINE vec v_min16(vec a, vec b) { return V_PICK(v_gt16(b, a), a, b); }
static INLINE vec v_max16(vec a, vec b) { return V_PICK(v_gt16(a, b), a, b); }

static INLINE vec v_adds16(vec a, vec b) {
  vec s = v_add16(a, b), m = v_sra16(~(a ^ b) & (a ^ s), 15);
  return V_PICK(m, v_sra16(a, 15) ^ v_set16(32767), s);
}

static INLINE vec v_subs16(vec a, vec b) {
  vec s = v_sub16(a, b), m = v_sra16((a ^ b) & (a ^ s), 15);
  return V_PICK(m, v_sra16(a, 15) ^ v_set16(32767), s);
}

static INLINE vec v_mulh16(vec a, vec b) {
  return V_JOIN((V_LO(a) * V_LO(b)) >> 16, (V_HI(a) * V_HI(b)) >> 16);
}

static INLINE vec v_mulhu16(vec a, vec b) {
  v_uw l = (V_ULO(a) * V_ULO(b)) >> 16, h = (V_UHI(a) * V_UHI(b)) >> 16;
  return (vec) V_SHUF(V_CONV(l, v_uq), V_CONV(h, v_uq), 0, 1, 2, 3, 4, 5, 6, 7);
}

static INLINE vec v_madd(vec a, vec b) {
  vec l = V_LO(a) * V_LO(b), h = V_HI(a) * V_HI(b);
  return v_add32(V_SHUF(l, h, 0, 2, 4, 6), V_SHUF(l, h, 1, 3, 5, 7));
}

static INLINE vec v_pack(vec a, vec b) {
  const vec hi = v_set32(32767), lo = v_set32(-32768);
  a = V_PICK(a > hi, hi, a);  a = V_PICK(a < lo, lo, a);
  b = V_PICK(b > hi, hi, b);  b = V_PICK(b < lo, lo, b);
  return V_JOIN(a, b);
}

static INLINE vec v_ld32x4(const void * a, const void * b, const void * c,
                           const void * d) {
  i32 x[4];
  memcpy(x, a, 4);  memcpy(x + 1, b, 4);
  memcpy(x + 2, c, 4);  memcpy(x + 3, d, 4);
  return v_ld(x);
}

static INLINE void v_st32x4(void * a, void * b, void * c, void * d, vec v) {
  i32 w = v[0], x = v[1], y = v[2], z = v[3];
  memcpy(a, &w, 4);  memcpy(b, &x, 4);  memcpy(c, &y, 4);  memcpy(d, &z, 4);
}

static INLINE vec v_abs32(vec a) {
  vec s = a >> 31;
  return v_sub32(a ^ s, s);
}

static INLINE i32 v_sum32(vec a) {
  return (i32) ((u32) a[0] + (u32) a[1] + (u32) a[2] + (u32) a[3]);
}

static INLINE u32 v_or32(vec a) { return (u32) (a[0] | a[1] | a[2] | a[3]); }

static INLINE vec v_lg32(vec a) {
  return v_sub32((vec) V_CONV(a, v_f) >> 19, v_set32(127 << 4));
}

static INLINE void v_rsqrt(vec a, vec * pw, vec * fr, vec * lim) {
  vec r = v_sub32(v_set32((127 + 12) * (1 << 23) + (127 << 22)),
                  (vec) V_CONV(a, v_f) >> 1);
  vec x = r & v_set32(0x7f800000);
  *pw = V_CONV((v_f) x, vec);
  *fr = ((r & v_set32(0x7fffff)) | v_set32(0x800000)) >> 9;
  *lim = V_CONV((v_f) v_sub32(v_set32((i32) (268u << 23)), x), vec);
}
#else
typedef union { i16 h[8];  i32 w[4]; } vec;

#define SAT16(v) CLAMP(v, -32768, 32767)
#define VOP16(name, expr)                                                      \
  static INLINE vec name(vec a, vec b) {                                       \
    vec r;                                                                     \
    int i;                                                                     \
    Fi(8, i32 x = a.h[i], y = b.h[i];  r.h[i] = (i16) (expr));                 \
    return r;                                                                  \
  }
VOP16(v_add16, x + y)
VOP16(v_sub16, x - y)
VOP16(v_adds16, SAT16(x + y))
VOP16(v_subs16, SAT16(x - y))
VOP16(v_mul16, x * y)
VOP16(v_mulh16, (x * y) >> 16)
VOP16(v_mulhu16, (u32) (u16) x * (u16) y >> 16)
VOP16(v_min16, MIN(x, y))
VOP16(v_max16, MAX(x, y))
VOP16(v_gt16, -(x > y))

#define VSH16(name, expr)                                                      \
  static INLINE vec name(vec a, int n) {                                       \
    int i;                                                                     \
    Fi(8, a.h[i] = (i16) (expr));                                              \
    return a;                                                                  \
  }
VSH16(v_sra16, a.h[i] >> n)
VSH16(v_sll16, (u32) a.h[i] << n)
VSH16(v_srl16, (u16) a.h[i] >> n)

#define VOP32(name, expr)                                                      \
  static INLINE vec name(vec a, vec b) {                                       \
    int i;                                                                     \
    Fi(4, u32 x = (u32) a.w[i], y = (u32) b.w[i];  a.w[i] = (i32) (expr));     \
    return a;                                                                  \
  }
VOP32(v_add32, x + y)
VOP32(v_sub32, x - y)
VOP32(v_or, x | y)
VOP32(v_and, x & y)
VOP32(v_xor, x ^ y)

static INLINE vec v_ld(const void * p) { vec r;  memcpy(&r, p, 16);  return r; }
static INLINE void v_st(void * p, vec v) { memcpy(p, &v, 16); }

static INLINE vec v_set16(i32 x) {
  vec r;
  int i;
  Fi(8, r.h[i] = (i16) x);
  return r;
}

static INLINE vec v_set32(i32 x) {
  vec r;
  int i;
  Fi(4, r.w[i] = x);
  return r;
}

static INLINE vec v_setr16(i32 a, i32 b, i32 c, i32 d, i32 e, i32 f, i32 g,
                           i32 h) {
  vec r;
  r.h[0] = (i16) a;  r.h[1] = (i16) b;  r.h[2] = (i16) c;  r.h[3] = (i16) d;
  r.h[4] = (i16) e;  r.h[5] = (i16) f;  r.h[6] = (i16) g;  r.h[7] = (i16) h;
  return r;
}

static INLINE vec v_madd(vec a, vec b) {
  vec r;
  int i;
  Fi(4,
    u32 x = (u32) (a.h[2 * i] * b.h[2 * i]);
    r.w[i] = (i32) (x + (u32) (a.h[2 * i + 1] * b.h[2 * i + 1])));
  return r;
}

static INLINE vec v_sra32(vec a, int n) {
  int i;
  Fi(4, a.w[i] >>= n);
  return a;
}

static INLINE vec v_sll32(vec a, int n) {
  int i;
  Fi(4, a.w[i] = (i32) ((u32) a.w[i] << n));
  return a;
}

static INLINE vec v_odd16(vec a) {
  int i;
  Fi(4, a.h[2 * i] = a.h[2 * i + 1]);
  return a;
}

static INLINE vec v_ld32x4(const void * a, const void * b, const void * c,
                           const void * d) {
  vec r;
  memcpy(r.h, a, 4);  memcpy(r.h + 2, b, 4);
  memcpy(r.h + 4, c, 4);  memcpy(r.h + 6, d, 4);
  return r;
}

static INLINE void v_st32x4(void * a, void * b, void * c, void * d, vec v) {
  memcpy(a, v.h, 4);  memcpy(b, v.h + 2, 4);
  memcpy(c, v.h + 4, 4);  memcpy(d, v.h + 6, 4);
}

static INLINE vec v_abs32(vec a) {
  int i;
  Fi(4, a.w[i] = ABS(a.w[i]));
  return a;
}

static INLINE vec v_pack(vec a, vec b) {
  vec r;
  int i;
  Fi(4, r.h[i] = (i16) SAT16(a.w[i]);  r.h[i + 4] = (i16) SAT16(b.w[i]));
  return r;
}

static INLINE vec v_lo16(vec a, vec b) {
  vec r;
  int i;
  Fi(4, r.h[2 * i] = a.h[i];  r.h[2 * i + 1] = b.h[i]);
  return r;
}

static INLINE vec v_hi16(vec a, vec b) {
  vec r;
  int i;
  Fi(4, r.h[2 * i] = a.h[i + 4];  r.h[2 * i + 1] = b.h[i + 4]);
  return r;
}

static INLINE vec v_wlo(vec a) {
  vec r;
  int i;
  Fi(4, r.w[i] = a.h[i]);
  return r;
}

static INLINE vec v_whi(vec a) {
  vec r;
  int i;
  Fi(4, r.w[i] = a.h[i + 4]);
  return r;
}

static INLINE i32 v_sum32(vec a) {
  u32 s = 0;
  int i;
  Fi(4, s += (u32) a.w[i]);
  return (i32) s;
}

static INLINE u32 v_or32(vec a) {
  return (u32) (a.w[0] | a.w[1] | a.w[2] | a.w[3]);
}

static INLINE vec v_lg32(vec a) {
  int i;
  Fi(4,
    i32 b = (i32) blr_ilog((u32) a.w[i]) - 1;
    a.w[i] = b < 0 ? -(127 << 4)
                   : b * 16 + (i32) ((u32) a.w[i] << (31 - b) >> 27 & 15));
  return a;
}

static INLINE void v_rsqrt(vec a, vec * pw, vec * fr, vec * lim) {
  int i;
  Fi(4,
    i32 b = (i32) blr_ilog((u32) a.w[i]) - 1, x;
    u32 f = (u32) (127 + b) << 23 | ((u32) a.w[i] << (31 - b) << 1 >> 9);
    u32 r = (127u + 12) * (1u << 23) + (127u << 22) - (f >> 1);
    x = (i32) (r >> 23) - 127;
    pw->w[i] = x < 0 ? 0 : 1 << x;
    fr->w[i] = (i32) (((r & 0x7fffff) | 0x800000) >> 9);
    lim->w[i] = x > 14 ? 0 : 1 << (14 - x));
}
#endif

static INLINE vec v_abs16(vec a) { return v_max16(a, v_sub16(v_set16(0), a)); }

static INLINE vec v_lg16(vec a) {
  return v_pack(v_lg32(v_wlo(a)), v_lg32(v_whi(a)));
}

static INLINE vec v_pick(vec m, vec a, vec b) {
  return v_xor(b, v_and(v_xor(a, b), m));
}

static INLINE vec v_clip16(vec x, vec lim) {
  return v_max16(v_min16(x, lim), v_sub16(v_set16(0), lim));
}

#endif

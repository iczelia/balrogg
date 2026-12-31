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

#include "mp3/zhdr.h"
#include "mp3/zvec.h"

#define LN_PAD    8
#define LN_SPAN   (NLINES + 2 * LN_PAD)
#define LN_BLOCKS (NLINES / 8)
#define LN_TAPS   6
#define LN_VFEAT  6
#define LN_FEAT   (LN_VFEAT + 2)
#define LN_BANDS  21
#define LN_CLS    6
#define LN_ROW    16
#define LN_LANES  8
#define LN_MAXCTX 7

#define LN_QE     40
#define LN_QP     24
#define LN_QG     8
#define LN_QN     8
#define LN_QA     12
#define LN_QO     20
#define LN_QR     8
#define LN_QS     16
#define LN_QZ     36
#define LN_QW     48

#define LN_P0     0x8000
#define LN_RATE0  0x8000
#define LN_RFLOOR 4
#define LN_WRATE  6
#define LN_W0     3300
#define LN_WSIGN0 5000
#define LN_BIAS   256

#define LN_GAIN0  210
#define LN_YMAX   ((1 << 30) - 1)
#define LN_FMAX   4095
#define LN_PMAX   4095
#define LN_TMAX   8191
#define LN_FWMAX  16384
#define LN_TAPSTEP 7
#define LN_EVSTEP  41
#define LN_EVBITS  14
#define LN_OFF     192
#define LN_RFADE(x) (((x) * 29) >> 5)
#define LN_XFADE(x) (((x) * 11) >> 5)

#define NARROW(x, y, s) v_pack(v_sra32(x, s), v_sra32(y, s))

enum { D_ZERO, D_ZERO1, D_LEN };

struct line_eng {
  i32 y[2][3][LN_SPAN], av[2][LN_SPAN], ae[2][LN_SPAN];
  i32 none[LN_SPAN], cur[LN_SPAN];
  i16 tap[2][LN_TAPS][NLINES];
  i16 fw[LN_CLS][LN_BANDS][LN_FEAT];
  i64 past[LN_BLOCKS + 1][3], sum[LN_BLOCKS][3];
  int at[2], run[2], ms;

  i16 r[LN_TAPS][NLINES], f[LN_FEAT][NLINES], pc[NLINES], ro[NLINES];
  i16 off[NLINES], pq[NLINES], tq[NLINES], tg[NLINES], tone[NLINES];
  i16 la[NLINES], xo[NLINES], xa[NLINES], xs[NLINES];
  i32 ev[NLINES];
  u8 sh[LN_BLOCKS];

  i16 w1[LN_QE][LN_ROW][LN_LANES];
  i16 w2[LN_CLS][LN_QN][LN_ROW][LN_LANES];
  i16 w3[LN_QZ][4][LN_ROW][LN_LANES];
  i16 ws[LN_CLS][4][LN_LANES];

  ctr mant[LN_QE][4][8];
  ctr s1[NLINES][3][3], s2[2][NLINES][3][3];
  ctr st[LN_QG][LN_QA][4][LN_CLS], sx[LN_QA][LN_QA][4][2];
  ctr cn[LN_QE][LN_QN][LN_ROW];
  ctr ct[LN_QG * LN_QP * LN_QP][LN_ROW];
  ctr ck[LN_CLS][NLINES][LN_ROW];
  ctr cx[LN_QG * LN_QO + 1][LN_QN][LN_ROW];
  ctr cr[LN_QE][LN_QR][LN_QN][LN_ROW];
  ctr cb[LN_QE][LN_BANDS][LN_CLS][LN_ROW];
  ctr cs[LN_QS][LN_BANDS][LN_ROW];
};

static u16 line_sq[4096];
static u8 line_nq[LN_QW], line_aq[256], line_oq[256];

static INLINE i32 line_lg(u64 v) {
  i32 b = (i32) blr_ilog64(v);
  return b * 16 - 32 + (i32) (v << (64 - b) >> 59);
}

static void line_tables_init(void) {
  static const i16 AQ[LN_QA - 1] = {-87, -65, -43, -28, -16, -7, 3, 14, 28, 43,
                                    64};
  static const u8 NQ[LN_QN - 1] = {1, 2, 3, 5, 8, 13, 25};
  const u64 one = (u64) 1 << 32;
  u64 e = one;
  i32 i, j;
  Fi(2048,
    line_sq[2048 + i] = (u16) MIN(((u64) 1 << 48) / (one + e), 65535);
    line_sq[2048 - i] = (u16) (65536 - line_sq[2048 + i]);
    e = (e >> 8) * 4278222837u >> 24);
  line_sq[0] = line_sq[1];
  Fi(LN_QW, Fj(LN_QN - 1, line_nq[i] += i >= NQ[j]));
  Fi(256,
    Fj(LN_QA - 1, line_aq[i] += i - 128 > AQ[j]);
    line_oq[i] = i >= 128 - 42;
    Fj(LN_QO - 2, line_oq[i] += i - 128 >= line_lg(pow43[2 * j + 1]) - 69));
}

static void line_init(line_eng * e, int nc) {
  static const u8 FW[LN_CLS][LN_FEAT] = {
    {9, 8, 1, 28, 8, 11, 24, 15}, {13, 9, 4, 23, 10, 19, 52, 28},
    {6, 6, 1, 28, 32, 27, 13, 9}, {9, 7, 7, 19, 36, 35, 24, 15},
    {7, 6, 2, 31, 11, 16, 11, 9}, {13, 10, 7, 21, 8, 20, 21, 13}
  };
  static const u32 END[LN_MAXCTX + 1] = {
    offsetof(line_eng, ct), offsetof(line_eng, ct), sizeof (line_eng),
    sizeof (line_eng), offsetof(line_eng, cr), offsetof(line_eng, cb),
    sizeof (line_eng), sizeof (line_eng)
  };
  ctr * c = &e->mant[0][0][0];
  i16 * w = &e->w1[0][0][0];
  int n = (int) ((END[nc] - offsetof(line_eng, mant)) / sizeof *c), i, j, k;
  memset(e, 0, offsetof(line_eng, w1));
  Fi(n, c[i].p = LN_P0;  c[i].n = LN_RATE0);
  n = (int) ((offsetof(line_eng, ws) - offsetof(line_eng, w1)) / sizeof *w);
  if (nc > 1) Fi(n, w[i] = LN_W0);
  Fi(LN_CLS, Fj(4, Fk(LN_LANES, e->ws[i][j][k] = LN_WSIGN0)));
  Fi(LN_CLS, Fj(LN_BANDS, Fk(LN_FEAT, e->fw[i][j][k] = (i16) (FW[i][k] * 128))));
  e->ms = -1;
}

static i32 * line_hist(line_eng * e, int ch, int age) {
  return e->y[ch][(e->at[ch] + 3 - age) % 3] + LN_PAD;
}

static void line_next(line_eng * e, int ch, int shrt) {
  e->run[ch] = shrt ? 0 : MIN(e->run[ch] + 1, 2);
  e->at[ch] = (e->at[ch] + 1) % 3;
}

static INLINE i32 line_deq(u32 ax, i32 st) {
  static const u16 QS[4] = {1024, 1218, 1448, 1722};
  i32 t = st - LN_GAIN0, s = 16 + (t >> 2);
  u64 v = (u64) pow43[ax] * QS[t & 3];
  if (s < 0) return (i32) (v >> MIN(-s, 63));
  return (i32) MIN(v << s, LN_YMAX);
}

static INLINE i32 line_half(i32 x) {
  return CLAMP((x >> 8) * 362, -LN_YMAX, LN_YMAX);
}

static void line_rotate(line_eng * e, int ms) {
  int age;
  i32 k;
  if (e->ms >= 0 && e->ms != ms)
    for (age = 1; age <= 2; age++) {
      i32 * a = line_hist(e, 0, age), * b = line_hist(e, 1, age);
      Fk(NLINES,
        i32 u = a[k] >> 1, v = b[k] >> 1;
        a[k] = line_half(u + v);  b[k] = line_half(u - v));
    }
  e->ms = ms;
}

static INLINE int line_band(i32 k) { return k < 32 ? k >> 3 : 3 + (k >> 5); }

static INLINE vec line_grade(vec lx, i32 bias, i32 hi) {
  lx = v_add16(lx, v_add16(lx, lx));
  lx = v_sra16(v_add16(lx, v_set16(272 + 3 * bias)), 5);
  return v_max16(v_min16(lx, v_set16(hi)), v_set16(0));
}

static INLINE vec line_index(vec x) {
  x = v_max16(v_min16(x, v_set16(127)), v_set16(-128));
  return v_add16(x, v_set16(128));
}

static INLINE vec line_tone(vec tg, vec tq, vec pq) {
  tq = v_add16(v_mul16(tg, v_set16(LN_QP)), tq);
  return v_add16(v_mul16(tq, v_set16(LN_QP)), pq);
}

static INLINE vec line_dot(const i16 * w, const vec * r, int n, int hi) {
  vec a = v_set32(0);
  int i;
  for (i = 0; i < n; i += 2) {
    vec c = v_lo16(v_set16(w[i]), v_set16(w[i + 1]));
    vec x = hi ? v_hi16(r[i], r[i + 1]) : v_lo16(r[i], r[i + 1]);
    a = v_add32(a, v_madd(x, c));
  }
  return a;
}

static INLINE vec line_power(vec a, const vec * r, int n, int hi) {
  int i;
  for (i = 0; i < n; i += 2) {
    vec x = hi ? v_hi16(r[i], r[i + 1]) : v_lo16(r[i], r[i + 1]);
    a = v_add32(a, v_madd(x, x));
  }
  return a;
}

static INLINE vec line_predict(i16 (*tap)[NLINES], const vec * r, i32 k) {
  vec lo = v_set32(0), hi = v_set32(0);
  int i;
  for (i = 0; i < LN_TAPS; i += 2) {
    vec a = v_ld(tap[i] + k), b = v_ld(tap[i + 1] + k);
    lo = v_add32(lo, v_madd(v_lo16(r[i], r[i + 1]), v_lo16(a, b)));
    hi = v_add32(hi, v_madd(v_hi16(r[i], r[i + 1]), v_hi16(a, b)));
  }
  return v_clip16(NARROW(lo, hi, 12), v_set16(LN_PMAX));
}

static void line_prepare(line_eng * e, const i16 * st, int ch, int cls, i32 nz,
                         int tonal) {
  static const i16 TG[LN_QG - 1] = {-35, -22, -14, -8, -4, -2, 0};
  const i32 * a = line_hist(e, ch, 1), * b = line_hist(e, ch, 2);
  const i32 * o = e->ms >= 0 ? line_hist(e, !ch, 1) : e->none + LN_PAD;
  const i32 * av = e->av[ch] + LN_PAD, * ae = e->ae[ch] + LN_PAD;
  i32 k;
  int i, s;
  for (k = 0; k < nz; k += 8) {
    vec a0 = v_ld(a + k), a1 = v_ld(a + k + 4), b0 = v_ld(b + k);
    vec b1 = v_ld(b + k + 4), o0 = v_ld(o + k), o1 = v_ld(o + k + 4);
    vec v0 = v_ld(av + k), v1 = v_ld(av + k + 4), r[LN_TAPS], f[LN_VFEAT];
    vec al = v_ld(a + k - 1), ar = v_ld(a + k + 5), bl = v_ld(b + k - 1);
    vec br = v_ld(b + k + 5), m, t, ra, ro, pc = v_set16(0), pq;
    vec tq = v_set16(0), tg = v_set16(LN_QG - 1), la = v_set16(0);
    m = v_or(v_or(v_abs32(a0), v_abs32(a1)), v_or(v_abs32(b0), v_abs32(b1)));
    m = v_or(m, v_or(v_or(v_abs32(al), v_abs32(ar)),
                     v_or(v_abs32(bl), v_abs32(br))));
    m = v_or(m, v_or(v_or(v_abs32(o0), v_abs32(o1)), v_or(v0, v1)));
    s = (int) blr_ilog(v_or32(m) | (u32) line_deq(1, st[k])) - 12;
    s = MAX(s, 0);
    e->sh[k >> 3] = (u8) s;

    r[0] = NARROW(a0, a1, s);  r[1] = NARROW(al, v_ld(a + k + 3), s);
    r[2] = NARROW(v_ld(a + k + 1), ar, s);
    r[3] = NARROW(b0, b1, s);  r[4] = NARROW(bl, v_ld(b + k + 3), s);
    r[5] = NARROW(v_ld(b + k + 1), br, s);
    ro = NARROW(o0, o1, s);  ra = NARROW(v0, v1, s);
    if (tonal) {
      Fi(LN_TAPS, v_st(e->r[i] + k, r[i]));
      pc = line_predict(e->tap[ch], r, k);
    }
    v_st(e->pc + k, pc);  v_st(e->ro + k, ro);
    pc = v_abs16(pc);  ro = v_abs16(ro);

    f[0] = v_abs16(r[0]);
    f[1] = v_add16(v_abs16(r[1]), v_abs16(r[2]));
    pq = v_lg16(v_add16(f[1], v_add16(f[0], f[0])));
    f[0] = v_sra16(f[0], 2);  f[1] = v_sra16(f[1], 2);
    f[2] = v_sra16(v_abs16(r[3]), 2);  f[3] = v_sra16(ra, 2);
    f[4] = v_sra16(ro, 2);  f[5] = v_sra16(pc, 2);
    Fi(LN_VFEAT, v_st(e->f[i] + k, f[i]));
    v_st(e->ev + k, line_dot(e->fw[cls][line_band(k)], f, LN_VFEAT, 0));
    v_st(e->ev + k + 4, line_dot(e->fw[cls][line_band(k)], f, LN_VFEAT, 1));

    t = v_sub16(v_set16(376 + 16 * s), v_sll16(v_ld(st + k), 2));
    v_st(e->off + k, v_sub16(t, v_set16(LN_OFF)));
    pq = line_grade(v_add16(pq, t), -32, LN_QP - 1);
    if (ch) v_st(e->xo + k, line_index(v_add16(v_lg16(ro), t)));
    if (tonal) {
      vec g = v_lg16(NARROW(v_ld(ae + k), v_ld(ae + k + 4), s));
      g = v_sub16(g, v_lg16(ra));
      t = v_add16(v_lg16(pc), t);
      la = line_index(t);
      tq = line_grade(t, 0, LN_QP - 1);
      tg = v_set16(0);
      Fi(LN_QG - 1, tg = v_sub16(tg, v_gt16(g, v_set16(TG[i]))));
    }
    v_st(e->la + k, la);  v_st(e->pq + k, pq);
    v_st(e->tq + k, tq);  v_st(e->tg + k, tg);
    v_st(e->tone + k, line_tone(tg, tq, pq));
  }
}

static void line_tally(line_eng * e, const i32 * y, i32 b) {
  int s = e->sh[b], i;
  vec o = v_ld(e->ro + 8 * b), t = NARROW(v_ld(y + 8 * b), v_ld(y + 8 * b + 4), s);
  i64 * q = e->sum[b];
  t = v_clip16(t, v_set16(LN_TMAX));
  q[0] = v_sum32(v_madd(o, t));
  q[1] = v_sum32(v_madd(o, o));
  q[2] = v_sum32(v_madd(t, t));
  s = 2 * s - 8;
  Fi(3, q[i] = s >= 0 ? q[i] * ((i64) 1 << s) : q[i] >> -s);
}

static void line_past(line_eng * e, i32 nz) {
  i32 b, i, n = (nz + 7) >> 3;
  memset(e->sum + n, 0, sizeof *e->sum * (sz) (LN_BLOCKS - n));
  for (b = LN_BLOCKS - 1; b >= 0; b--)
    Fi(3, e->past[b][i] = LN_XFADE(e->past[b + 1][i]) + e->sum[b][i]);
}

static int line_cross(line_eng * e, i64 * q, i32 b, int w, int * gain) {
  static const u16 XG[LN_QG - 1] = {62259, 55705, 45875, 32768, 19661, 9830,
                                    3277};
  i32 k = 8 * b;
  i64 v[3];
  u64 c;
  int s, cq = 0, g = 0, i;
  vec p, l;
  if (b) Fi(3, q[i] = LN_XFADE(q[i]) + e->sum[b - 1][i]);
  Fi(3, v[i] = q[i] + (e->past[b][i] >> 1));
  *gain = LN_QG - 1;
  if (!v[0] || v[1] <= 0 || v[2] <= 0) return -1;
  s = MAX((int) blr_ilog64((u64) MAX(v[1], v[2])) - 31, 0);
  c = (u64) ABS(v[0]) >> s;
  c = c * c / ((((u64) v[1] >> s) * ((u64) v[2] >> s) >> 16) + 1);
  Fi(LN_QA - 1, cq += c >= (u64) ((i + 1) * (i + 1) * 455));
  Fi(LN_QG - 1, g += c < XG[i]);
  *gain = g;

  v[0] = v[1] >> 12 ? v[0] / (v[1] >> 12) : 0;
  p = v_set16((i32) CLAMP(v[0], -32767, 32767));
  p = v_mulh16(v_sll16(v_ld(e->ro + k), 3), p);
  v_st(e->xs + k, v_srl16(p, 15));
  p = v_abs16(p);
  l = v_add16(v_add16(v_lg16(p), v_ld(e->off + k)), v_set16(LN_OFF + 16));
  v_st(e->xa + k, line_index(l));
  if (g < LN_QG - 1) {
    vec tg = v_ld(e->tg + k), f = v_ld(e->f[5] + k), z = v_set16(0), d;
    vec m = v_gt16(tg, v_set16(g)), n = v_set16(w);
    l = v_pick(m, line_grade(l, 0, LN_QP - 1), v_ld(e->tq + k));
    tg = v_pick(m, v_set16(g), tg);
    v_st(e->tone + k, line_tone(tg, l, v_ld(e->pq + k)));
    d = v_and(v_sub16(v_sra16(p, 1), f), m);
    v_st(e->f[5] + k, v_add16(f, d));
    v_st(e->ev + k, v_add32(v_ld(e->ev + k), v_madd(v_lo16(d, z), n)));
    v_st(e->ev + k + 4, v_add32(v_ld(e->ev + k + 4), v_madd(v_hi16(d, z), n)));
  }
  return cq;
}

typedef struct { vec pw, fr, lim; } line_unit;

static INLINE line_unit line_norm(vec lo, vec hi) {
  vec p0, p1, f0, f1, l0, l1, one = v_set32(1);
  line_unit u;
  v_rsqrt(v_add32(v_srl32(lo, 4), one), &p0, &f0, &l0);
  v_rsqrt(v_add32(v_srl32(hi, 4), one), &p1, &f1, &l1);
  u.pw = v_pack(p0, p1);  u.fr = v_pack(f0, f1);  u.lim = v_pack(l0, l1);
  return u;
}

static INLINE vec line_scale(vec x, const line_unit * u) {
  return v_mulh16(v_mul16(x, u->pw), u->fr);
}

static INLINE vec line_leak(vec avg, vec y, vec p, int s) {
  y = v_abs32(v_sub32(y, v_sll32(p, s)));
  return v_add32(avg, v_sra32(v_sub32(y, avg), 4));
}

static void line_learn_taps(line_eng * e, const i32 * y, int ch, i32 k) {
  i32 * av = e->av[ch] + LN_PAD + k, * ae = e->ae[ch] + LN_PAD + k;
  int s = e->sh[k >> 3], i;
  vec y0 = v_ld(y + k), y1 = v_ld(y + k + 4), p = v_ld(e->pc + k);
  vec ra = NARROW(v_ld(av), v_ld(av + 4), s), lo, hi, d, r[LN_TAPS];
  line_unit u;
  Fi(LN_TAPS, r[i] = v_ld(e->r[i] + k));
  lo = v_lo16(ra, ra);  hi = v_hi16(ra, ra);
  u = line_norm(line_power(v_madd(lo, lo), r, LN_TAPS, 0),
                line_power(v_madd(hi, hi), r, LN_TAPS, 1));
  d = v_subs16(NARROW(y0, y1, s), p);
  d = line_scale(v_clip16(d, u.lim), &u);
  d = v_clip16(d, v_set16(32767 / LN_TAPSTEP));
  d = v_mul16(d, v_set16(LN_TAPSTEP));
  Fi(LN_TAPS,
    i16 * t = e->tap[ch][i] + k;
    v_st(t, v_adds16(v_ld(t), v_mulh16(line_scale(r[i], &u), d))));
  v_st(ae, line_leak(v_ld(ae), y0, v_wlo(p), s));
  v_st(ae + 4, line_leak(v_ld(ae + 4), y1, v_whi(p), s));
}

static void line_learn_ev(line_eng * e, const i32 * y, i32 step, i32 k, i32 nz,
                          i32 * g) {
  int s = e->sh[k >> 3] + 2, i;
  vec f[LN_FEAT], d, ev, p;
  line_unit u;
  step = MIN(step >> s, LN_FMAX);
  p = v_set32(step * step);
  Fi(LN_FEAT, f[i] = v_ld(e->f[i] + k));
  ev = NARROW(v_ld(e->ev + k), v_ld(e->ev + k + 4), LN_EVBITS);
  d = NARROW(v_abs32(v_ld(y + k)), v_abs32(v_ld(y + k + 4)), s);
  d = v_sub16(v_min16(d, v_set16(LN_YMAX >> 16)), ev);
  u = line_norm(line_power(p, f, LN_FEAT, 0), line_power(p, f, LN_FEAT, 1));
  d = line_scale(v_clip16(d, u.lim), &u);
  if (k + 8 > nz) {
    i16 t[8];
    v_st(t, d);
    for (i = nz - k; i < 8; i++) t[i] = 0;
    d = v_ld(t);
  }
  Fi(LN_FEAT, g[i] += v_sum32(v_madd(line_scale(f[i], &u), d)));
}

static void line_learn(line_eng * e, const i16 * st, int ch, int cls, i32 nz,
                       int tonal) {
  const i32 * y = line_hist(e, ch, 0);
  i32 * av = e->av[ch] + LN_PAD, g[LN_FEAT] = {0}, k;
  int i;
  for (k = 0; k < nz; k += 8) {
    if (tonal) line_learn_taps(e, y, ch, k);
    line_learn_ev(e, y, line_deq(1, st[k]), k, nz, g);
    if (k + 8 >= nz || line_band(k + 8) != line_band(k)) {
      i16 * w = e->fw[cls][line_band(k)];
      Fi(LN_FEAT,
        i32 n = w[i] + (i32) (((i64) g[i] * LN_EVSTEP) >> 22);
        w[i] = (i16) CLAMP(n, -LN_FWMAX, LN_FWMAX);
        g[i] = 0);
    }
  }
  for (k = 0; k < NLINES; k += 4) {
    vec a = v_ld(av + k);
    v_st(av + k, v_add32(a, v_sra32(v_sub32(v_abs32(v_ld(y + k)), a), 3)));
  }
}

static INLINE void line_count(ctr * c, int bit) {
  u32 m = bit ? 0xffff : 0, x = c->p ^ m, n = c->n;
  c->p = (u16) ((x - (x * n >> 16)) ^ m);
  c->n = (u16) (n - (n * n >> 16) + LN_RFLOOR);
}

static INLINE void line_count4(ctr * a, ctr * b, ctr * c, ctr * d, int bit) {
  const vec add = v_setr16(0, LN_RFLOOR, 0, LN_RFLOOR, 0, LN_RFLOOR, 0,
                           LN_RFLOOR);
  const vec one = v_setr16(-1, 0, -1, 0, -1, 0, -1, 0);
  vec v = v_ld32x4(a, b, c, d), m = bit ? one : v_set16(0), r = v_odd16(v);
  v = v_xor(v, m);
  v = v_add16(v_sub16(v, v_mulhu16(v, r)), add);
  v_st32x4(a, b, c, d, v_xor(v, m));
}

static INLINE i32 line_st(const ctr * c) { return acm_str[c->p >> 4]; }

static INLINE u32 line_squash(i32 s) {
  return line_sq[CLAMP(s, -2047, 2047) + 2048];
}

static INLINE int line_rc(rcoder * rc, u32 p1, int bit) {
  return rc_bit(rc, (0x10000 - p1) >> 1, bit);
}

static INLINE int line_ctr(rcoder * rc, ctr * c, int bit) {
  bit = line_rc(rc, c->p, bit);
  line_count(c, bit);
  return bit;
}

static INLINE i32 line_out(vec x, vec w) {
  return v_sum32(v_madd(x, w)) >> 14;
}

static INLINE void line_train(i16 * w, vec v, vec x, i32 s, int bit) {
  i32 e = ((bit ? 65535 : 0) - (i32) line_squash(s)) * LN_WRATE;
  vec d = v_set16(e >> 4);
  d = v_add16(v_mulh16(x, d), v_srl16(v_mul16(x, d), 15));
  v_st(w, v_adds16(v, d));
}

static INLINE int line_mix(rcoder * rc, i16 * a, i16 * b, i16 * c, vec x,
                           int bit) {
  vec va = v_ld(a), vb = va, vc = va;
  i32 sa = line_out(x, va), sb = 0, sc = 0, s = sa;
  if (b) { vb = v_ld(b);  sb = line_out(x, vb);  s += sb; }
  if (c) { vc = v_ld(c);  sc = line_out(x, vc);  s += sc; }
  s = c ? (s * 21845) >> 16 : b ? s >> 1 : s;
  bit = line_rc(rc, line_squash(s), bit);
  line_train(a, va, x, sa, bit);
  if (b) line_train(b, vb, x, sb, bit);
  if (c) line_train(c, vc, x, sc, bit);
  return bit;
}

#define LN_CTR(i) (nc > (i) ? c[i] : &pad)
#define LN_IN(i)  (nc > (i) ? line_st(c[i]) : 0)

static INLINE int line_bit(rcoder * rc, ctr * const * row, i16 * const * set,
                           int nc, int nw, int id, int bit) {
  ctr pad = {0, 0}, * c[LN_MAXCTX];
  int i;
  Fi(nc, c[i] = row[i] + id);
  if (nc == 1) return line_ctr(rc, c[0], bit);
  id *= LN_LANES;
  bit = line_mix(rc, set[0] + id, nw > 1 ? set[1] + id : NULL,
                 nw > 2 ? set[2] + id : NULL,
                 v_setr16(LN_IN(0), LN_IN(1), LN_IN(2), LN_IN(3), LN_IN(4),
                          LN_IN(5), LN_IN(6), LN_BIAS), bit);
  line_count4(c[0], LN_CTR(1), LN_CTR(2), LN_CTR(3), bit);
  if (nc == 5) line_count(c[4], bit);
  if (nc > 5) line_count4(c[4], LN_CTR(5), LN_CTR(6), &pad, bit);
  return bit;
}

static INLINE int line_sign(line_eng * e, rcoder * rc, int ch, int cls, i32 k,
                            i32 mag, i32 o, i32 y1, i32 y2, int cq, int neg) {
  int ta = line_aq[e->la[k]], tg = e->tg[k], ts = e->pc[k] < 0, xs = e->xs[k];
  i32 sp = sgn3(y1), ma = MIN(mag, 3), t = 0, x = 0;
  ctr * a, * b, * tc = NULL, * xc = NULL;
  if (!ch && (tg >= LN_QG - 2 || ta == 0)) return rc_bit(rc, 0x4000, neg);
  a = &e->s1[k][sp][ch ? sgn3(o) : 0];
  b = &e->s2[ch][k][sp][sgn3(y2)];
  if (e->pc[k]) {
    tc = &e->st[tg][ta][ma][cls];
    t = line_st(tc);
    if (!ts) t = -t;
  }
  if (ch && cq >= 0 && o) {
    xc = &e->sx[cq][line_aq[e->xa[k]]][ma][e->ms];
    x = line_st(xc);
    if (!xs) x = -x;
  }
  neg = line_mix(rc, e->ws[cls][ma], NULL, NULL,
                 v_setr16(line_st(a), line_st(b), t, x, 0, 0, 0, LN_BIAS), neg);
  line_count(a, neg);  line_count(b, neg);
  if (tc) line_count(tc, neg == ts);
  if (xc) line_count(xc, neg == xs);
  return neg;
}

static INLINE int line_sign_fast(line_eng * e, rcoder * rc, i32 k, i32 mag,
                                 int cq, int neg) {
  int xs = e->xs[k];
  ctr * c;
  if (cq < 0) return rc_bit(rc, 0x4000, neg);
  c = &e->sx[cq][line_aq[e->xa[k]]][MIN(mag, 3)][e->ms];
  neg = line_rc(rc, xs ? c->p : 0x10000 - c->p, neg);
  line_count(c, neg == xs);
  return neg;
}

static INLINE i32 line_mantissa(rcoder * rc, ctr (*m)[8], i32 len, i32 mag) {
  ctr * c = m[MIN(len, 5) - 2];
  i32 v = 1, i;
  for (i = len - 2; i >= 0; i--)
    v = v * 2 + (v < 8 ? line_ctr(rc, &c[v], (mag >> i) & 1)
                       : rc_bit(rc, 0x4000, (mag >> i) & 1));
  return MIN(v, MAG_MAX);
}

static INLINE i32 line_mag(rcoder * rc, ctr * const * row, i16 * const * set,
                           int nc, int nw, ctr (*m)[8], i32 left, i32 left1,
                           i32 mag) {
  i32 len = (i32) blr_ilog((u32) mag), l;
  if (left1 <= 0)
    return left == 1 || line_bit(rc, row, set, nc, nw, D_ZERO1, mag != 0);
  if (left1 > 1) {
    if (!line_bit(rc, row, set, nc, nw, D_ZERO, mag != 0)) return 0;
    if (!line_bit(rc, row, set, nc, nw, D_LEN, len > 1)) return 1;
  }
  for (l = 2; l < 14; l++)
    if (!line_bit(rc, row, set, nc, nw, D_LEN + l - 1, len > l)) break;
  return line_mantissa(rc, m, l, mag);
}

static INLINE int line_trend(u64 a, u64 b) {
  i32 d = line_lg(a) - line_lg(b);
  return (d > -21) + (d > -12) + (d > -5) + (d >= 0) + (d > 5) + (d > 11) +
         (d > 18);
}

static INLINE void line_run(model * m, line_state * ls, int gr, int ch,
                            const int nc, const int nw, const int tone) {
  line_eng * e = m->coef.line;
  mp3_frame * fr = &m->frame;
  const i16 * st = ls->st;
  int stereo = hdr_channels(fr->header) == 2, shrt = ls->cls & 1;
  int ms = stereo && hdr_mode(fr->header) == 1 && (hdr_mode_ext(fr->header) & 2);
  int cls = shrt + (ch == 0 ? 0 : ms ? 4 : 2), cq = -1, xg = LN_QG - 1;
  int tonal = tone && !shrt && e->run[ch] >= 2;
  i32 nz = ls->nz, k, n1 = 0, n2 = 0, near = 0, smin = 0;
  i32 * y = line_hist(e, ch, 0), * cur = e->cur + LN_PAD;
  const i32 * y1 = line_hist(e, ch, 1), * y2 = line_hist(e, ch, 2), * o;
  i16 * x = fr->coef[gr][ch];
  i64 sum[3] = {0, 0, 0};
  u64 la = 1, lb = 1;
  rcoder * rc = &m->rc;

  if (ch == 0) {
    if (stereo) line_rotate(e, ms != 0);
    else e->ms = -1;
  }
  o = stereo ? line_hist(e, !ch, 1) : e->none + LN_PAD;
  line_prepare(e, st, ch, cls, nz, tonal);
  if (nc > 5) { smin = st[0];  Fk(NLINES, smin = MIN(smin, st[k])); }

  for (k = 0; k < nz;) {
    int s = e->sh[k >> 3] + 2, b = line_band(k);
    const i16 * fw = e->fw[cls][b];
    i32 end = MIN(k + 8, nz);
    if (ch) {
      if (k) line_tally(e, y, (k >> 3) - 1);
      cq = line_cross(e, sum, k >> 3, fw[5], &xg);
    }
    for (; k < end; k++) {
      int qe, nq = line_nq[2 * n1 + n2];
      i32 ev, mag, c1, c2;
      ctr * row[LN_MAXCTX];
      i16 * set[3];
      c1 = MIN(cur[k - 1] >> s, LN_FMAX);
      c2 = MIN((cur[k - 2] >> s) + (cur[k - 3] >> s), LN_FMAX);
      ev = MAX(e->ev[k] + fw[6] * c1 + fw[7] * c2, 1);
      e->f[6][k] = (i16) c1;  e->f[7][k] = (i16) c2;  e->ev[k] = ev;
      qe = (9 * (line_lg((u64) ev) + e->off[k]) + 800) >> 6;
      qe = CLAMP(qe, 0, LN_QE - 1);

      row[0] = e->cn[qe][nq];
      if (nc > 1) row[1] = e->ct[e->tone[k]];
      if (nc > 2) row[2] = e->ck[cls][k];
      if (nc > 3)
        row[3] = e->cx[ch ? xg * LN_QO + line_oq[e->xo[k]] : LN_QG * LN_QO][nq];
      if (nc > 4) row[4] = e->cr[qe][line_trend(la | 1, lb | 1)][nq];
      if (nc > 5) row[5] = e->cb[qe][b][cls];
      if (nc > 6) row[6] = e->cs[MIN((st[k] - smin) >> 1, LN_QS - 1)][b];
      if (nw > 0) set[0] = e->w1[qe][0];
      if (nw > 1) set[1] = e->w2[cls][line_nq[MIN(near, LN_QW - 1)]][0];
      if (nw > 2) set[2] = e->w3[k >> 4][MIN(e->pq[k] >> 2, 3)][0];

      mag = line_mag(rc, row, set, nc, nw, e->mant[qe], nz - k, ls->nz1 - k,
                     ABS(x[k]));
      if (mag) {
        int neg = x[k] < 0;
        neg = tone ? line_sign(e, rc, ch, cls, k, mag, o[k], y1[k], y2[k], cq, neg)
                   : line_sign_fast(e, rc, k, mag, cq, neg);
        cur[k] = line_deq((u32) mag, st[k]);
        y[k] = neg ? -cur[k] : cur[k];
        x[k] = (i16) (neg ? -mag : mag);
      } else cur[k] = y[k] = x[k] = 0;
      if (nc > 4) {
        la = LN_RFADE(la) + (u64) cur[k];
        lb = LN_RFADE(lb) + ((u64) ev << s >> LN_EVBITS);
      }
      if (nw > 1) near += MIN(mag, 15) - (k > 5 ? MIN(ABS(x[k - 6]), 15) : 0);
      n2 = n1;  n1 = MIN(mag, 15);
    }
  }
  for (; k < NLINES; k++) y[k] = 0;

  if (ch) {
    if (nz) line_tally(e, y, (nz - 1) >> 3);
    line_past(e, nz);
  }
  line_learn(e, st, ch, cls, nz, tonal);
  line_next(e, ch, shrt);
}

static void line_repeat(model * m, line_state * ls, int gr) {
  mp3_frame * f = &m->frame;
  line_eng * e = m->coef.line;
  i32 * y = line_hist(e, 1, 0), k;
  memcpy(f->coef[gr][1], f->coef[gr][0], sizeof f->coef[gr][0]);
  Fk(NLINES,
    i32 v = f->coef[gr][1][k], a = line_deq((u32) ABS(v), ls->st[k]);
    y[k] = v < 0 ? -a : a);
  line_next(e, 1, ls->cls & 1);
}

#define LINE_RUN(name, nc, nw, tone)                                           \
  static NOINLINE void name(model * m, line_state * ls, int gr, int ch) {      \
    line_run(m, ls, gr, ch, nc, nw, tone);                                     \
  }
LINE_RUN(line_run0, 1, 0, 0)
LINE_RUN(line_run1, 1, 0, 1)
LINE_RUN(line_run4, 4, 1, 1)
LINE_RUN(line_run4x2, 4, 2, 1)
LINE_RUN(line_run5x2, 5, 2, 1)
LINE_RUN(line_run7x3, 7, 3, 1)

static void line_code(model * m, line_state * ls, int gr, int ch) {
  int nw = (int) MP3Z_NSETS(m->zc.opt);
  switch (MP3Z_NCTX(m->zc.opt)) {
  case 0: line_run0(m, ls, gr, ch);  break;
  case 1: line_run1(m, ls, gr, ch);  break;
  case 4:
    if (nw == 1) line_run4(m, ls, gr, ch);
    else line_run4x2(m, ls, gr, ch);
    break;
  case 5: line_run5x2(m, ls, gr, ch);  break;
  default: line_run7x3(m, ls, gr, ch);  break;
  }
}

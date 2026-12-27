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

#define TX_PB    21
#define TX_PBIN  800
#define TX_EQ    10
#define TX_NI    32
#define TX_NH    10
#define TX_ND    4
#define TX_LB    3
#define TX_NMAX  255
#define TX_RQ    2048
#define TX_RQB   11
#define TX_AK    0x9E5
#define TX_HN    128
#define TX_HP    8
#define TX_T_SP  0
#define TX_T_TH  1
#define TX_T_CO  2
#define TX_T_FI  3
#define TX_T_FZ  4
#define TX_T_GN  5
#define TX_T_N   6
#define TX_VN    260
#define TX_VK    132
#define TX_UN    CW_N
#define TX_BKT   8
#define TX_NWS   4
#define TX_CB    10
#define TX_CMAX  ((1 << TX_CB) - 1)
#define TX_WS    13
#define TX_XS    2
#define TX_ONE   (1 << TX_WS)
#define TX_NW    11264
#define TX_W_SP2 8192
#define TX_W_SP3 9216
#define TX_W_FM  512
#define TX_NA    8192
#define TX_AN    33
#define TX_LW    24
#define TX_ESC   16
#define TX_FMOD  4
#define TX_TB    23
#define TX_WAYS  2
#define TX_CONF  3
#define TX_RECN  131072
#define TX_RT0   10
#define TX_RT1   20
#define TX_RTH   16
#define TX_W_C   800
#define TX_W_H   400
#define TX_SMR   6
#define TX_THR   2
#define TX_SPX   4
#define TX_SG_RT 40
#define TX_SP_CL 6
#define TX_SP_SC 48
#define TX_SP_SR 3
#define TX_PF_R0 2
#define TX_PF_R1 4
#define TX_NVAR  5
#define TX_HALF  32768
#define TX_PFMIN 32
#define TX_AR    12
#define TX_SG_W0 6000
#define TX_SG_W1 3000
#define TX_SG_SH 14
#define TX_SG_PMIN 64
#define TX_ESR   2
#define TX_VSR   3
#define TX_CT    20
#define TX_NP    9
#define TX_QN    256
#define TX_PMIN  48
#define TX_W_SP0 0
#define TX_W_SP1 1024
#define TX_W_TH0 3712
#define TX_W_TH1 3968
#define TX_W_CO0 4480
#define TX_W_CO1 4544
#define TX_W_FI0 4880
#define TX_W_FI1 4960
#define TX_W_GN0 5632
#define TX_W_GN1 5760
#define TX_D_SP  (7 * 4 * 11 * 9 * 2)
#define TX_D_N   (4 * TX_D_SP)
#define TX_SG_A  (2 * 16 * 8 * 4)
#define TX_SG_B  (2 * 9 * 8 * 4)
#define TX_SG_C  (4 * TX_PBIN)
#define TX_SG_D  (TX_PB * 4 * 27)
#define TX_SG_E  (4 * 4 * 16 * 2)
#define TX_SG_W  160
#define TX_SG_H  (3 * 6 * 2 * 2)
#define TX_SG_V  (27 * 2)
#define TX_SG_N  8
#define TX_X_SG  6
#define TX_X_N   8
#define TX_X_CL  256
#define TX_X_PMIN 16
#define TX_X_RT  128
#define TX_X_C_SG 96
#define TX_X_C_CO 128
#define TX_X_C_FI 160
#define TX_X_C_FZ 176
#define TX_X_C_TH 180
#define TX_X_C_GN 200
#define TX_X_W0  8192
#define TX_X_W1  6000
#define TX_X_W2  3000

static const u8 TX_EB[TX_PB + 1] = {
  0, 1, 2, 3, 4, 5, 6, 7, 8, 10, 12, 14, 16, 20, 24, 28, 34, 40, 48, 60, 78, 100
};

typedef struct {
  int LM, trans, intra, spread, trim, C, flen, cb, inten, dual;
  int pf, pfo, pfp, pfg, pft, nskip;
  int qi[2][TX_PB], fv[2][TX_PB], fn[2][TX_PB], fz[2][TX_PB];
  i32 en[2][TX_PB], eo[2][TX_PB], ce[2][TX_PB];
  int tfb[TX_PB], tf[TX_PB], dyn[TX_PB];
  u8 dest[TX_PB];
  int dynfs;
  short th[TX_PB][5][64];
  signed char y[4][TX_PBIN];
  u8 hy[4][TX_PB];
  int kband[4][TX_PB];
} tx_fr;

typedef struct {
  tx_fr F[4];
  int fi, lastfs, tfcur;
  i32 prev[2], Eold[2][TX_PB], Es[2][TX_PB], vol[2][TX_PB];
  short gv[4][OREC_S_COUNT][TX_PB];
} tx_hs;

typedef struct { u16 p1;  u8 s, l, r, id; } tx_tn;

typedef struct { u8 tb, nh, nd, nws, fm, a2; } tx_var;

#define TX_V0 { TX_TB - 1, 1, 0, 2, 0, 0 }
#define TX_V1 { TX_TB, 2, 2, 2, 0, 0 }
#define TX_V2 { TX_TB, 3, 2, 2, 1, 0 }
#define TX_V3 { TX_TB, 4, 2, 2, 1, 1 }
#define TX_V4 { TX_TB, 7, 4, 3, 1, 1 }

static const tx_var TX_VAR[TX_NVAR] = { TX_V0, TX_V1, TX_V2, TX_V3, TX_V4 };

struct tx_pv;
typedef struct tx_st {
  blr_map map;
  u32 * t;
  int tb;
  i32 * LV;
  u32 X2[256];
  tx_tn ** pc;
  tx_hs * h;
  struct tx_rep * rp;
  const tx_hs * rh;
  const tx_fr * r;
  rc_enc * re;
  rc_dec * rd;
  int sink, rn, rk, rj, xb, xc, xt, xs, xh;
  u32 xp[TX_X_CL], xq[TX_X_N * 256], xr[TX_X_N * 32];
  i16 xw[TX_X_N * 4][TX_SG_N];
  int lastsite[128], sitehist[128];
  int sklast[4][OREC_S_SILK_SIGN + 1], skhist[4][OREC_S_SILK_SIGN + 1];
  short ths[TX_PB][5][64];
  i16 conf[TX_CMAX + 1], rt[256], st[4096];
  u16 rcp[TX_VK + 1];
  uint64_t rq[TX_RQ];
  u16 rec[TX_CMAX + 1];
  i16 w[TX_NW][TX_NI];
  u8 wn[TX_NW];
  u16 ap[TX_NA][TX_AN], ap2[TX_NA][TX_AN];
  u32 dc[TX_D_N];
  u32 sga[TX_SG_A], sgb[TX_SG_B], sgc[TX_SG_C], sgd[TX_SG_D], sge[TX_SG_E];
  u32 sgh[TX_SG_H];
  i16 sgw[TX_SG_W][TX_SG_N], sgv[TX_SG_V][TX_SG_N];
  i16 spc[4][TX_PBIN];
  u16 pfl[2][8][TX_PBIN];
  int lastsg, lastsgd;
  u16 sm[TX_T_N * TX_NH][TX_HN][TX_HP];
  i32 l2t[130];
  void (* node)(struct tx_st *, struct tx_pv *, int, int, int, int, int, int, int,
                int *, int);
} tx_st;

typedef struct { tx_st * om_top; } ost_141;
enum { OSTO_141 = OST_NEXT(OSTO_140, ost_140) };
#define om_top (OS_(ost_141, OSTO_141)->om_top)

typedef struct {
  uint64_t key[TX_NH];
  u32 * bk[TX_NH];
  int nh, node;
} tx_cx;

typedef struct {
  u32 * c[TX_NH], * d[TX_ND];
  u16 * m[TX_NH];
  i16 x[TX_NI];
  int nc, nd, ty, wf, xn, ni;
} tx_in;

typedef struct tx_pv {
  int b, role, W, base, N, K, B, LM, prole, pavail, hp, ok, at;
  int ag, dg, tr, hf;
  u32 pp[TX_UN + 2], px[TX_UN + 2];
  u32 pf0[TX_UN + 2], pf1[TX_UN + 2], pr[TX_UN + 2];
  const signed char * yp, * yx, * yr;
} tx_pv;

static INLINE uint64_t tx_k(uint64_t a, uint64_t b) {
  uint64_t x = a * K_MIX + b + 1;
  return x ^ x >> 31;
}
#define TK2(a, b)             tx_k((uint64_t) (a), (uint64_t) (b))
#define TK3(a, b, c)          TK2(TK2(a, b), c)
#define TK4(a, b, c, d)       TK2(TK3(a, b, c), d)
#define TK5(a, b, c, d, e)    TK2(TK4(a, b, c, d), e)
#define TK6(a, b, c, d, e, f) TK2(TK5(a, b, c, d, e), f)

#define TXK(g, id, f) ((g) | (uint64_t) (id) << 16 | (uint64_t) (f) << 20)

#define TX_CUR(z)    (&(z)->h->F[(z)->h->fi & 3])
#define TX_PRV(z, k) (&(z)->h->F[((z)->h->fi - (k)) & 3])

static void rp_free(struct tx_rep * r);

static int tx_qb(int v, int lim) { return CLAMP(v, -lim, lim); }
static int tx_lb(int v) { return v > 1 ? (int) blr_ilog((u32) v) - 1 : 0; }
static int tx_fq(int64_t x, int64_t step, int lim) {
  return tx_qb((int) blr_fdiv(2 * x + step, 2 * step), lim);
}

static i32 tx_ilog2q(uint64_t v) {
  int e, i;
  uint64_t x;
  i32 r;
  if (!v) return 0;
  e = (int) blr_ilog64(v) - 1;
  x = e >= 31 ? v >> (e - 31) : v << (31 - e);
  r = (i32) e << 16;
  for (i = 15; i >= 0; i--) {
    x = (x * x) >> 31;
    if (x >= (uint64_t) 1 << 32) { x >>= 1;  r |= (i32) 1 << i; }
  }
  return r;
}

typedef struct { uint64_t m;  int e; } tx_sf;

static tx_sf tx_sadd(tx_sf a, tx_sf b) {
  tx_sf r;
  if (!a.m) return b;
  if (!b.m) return a;
  if (a.e < b.e) { r = a;  a = b;  b = r; }
  r.e = a.e;
  r.m = a.e - b.e >= 63 ? a.m : a.m + (b.m >> (a.e - b.e));
  if (r.m >> 62) { r.m >>= 1;  r.e++; }
  return r;
}

static i32 tx_l2t(int isin, int icos) {
  int lc = (int) blr_ilog((u32) icos), ls = (int) blr_ilog((u32) isin);
  i32 a, b;
  icos <<= 15 - lc;  isin <<= 15 - ls;
  a = (16384 + isin * ((16384 + isin * -2597) >> 15) + isin * 7932) >> 15;
  b = (16384 + icos * ((16384 + icos * -2597) >> 15) + icos * 7932) >> 15;
  return (ls - lc) * 2048 + a - b;
}

static i32 tx_cos(int x) {
  i32 t = (4096 + (i32) x * x) >> 13, y;
  y = (16384 + t * (8277 + ((16384 + -626 * t) >> 15))) >> 15;
  y = (16384 + t * (-7651 + y)) >> 15;
  return 1 + (32767 - t) + y;
}

static void tx_tables(tx_st * z) {
  int i, k;
  tx_sf * V = xmalloc((sz) TX_VN * TX_VK * sizeof *V);
  z->LV = xmalloc((sz) TX_VN * TX_VK * sizeof *z->LV);
  Fi(TX_VN,
    Fk(TX_VK,
      tx_sf v;
      if (!i || !k) { v.m = i || !k ? (uint64_t) 1 << 61 : 0;  v.e = 0; }
      else v = tx_sadd(tx_sadd(V[(sz) (i - 1) * TX_VK + k],
                               V[(sz) i * TX_VK + k - 1]),
                       V[(sz) (i - 1) * TX_VK + k - 1]);
      V[(sz) i * TX_VK + k] = v;
      z->LV[(sz) i * TX_VK + k] =
        v.m ? tx_ilog2q(v.m) - ((i32) 61 << 16) + ((i32) v.e << 16)
            : INT32_MIN / 2));
  xfree(V);
  cw_x2(z->X2);
  z->pc = xcalloc((sz) TX_VN * TX_VK, sizeof *z->pc);
  Fi(129,
    int th = i * 128;
    z->l2t[i] = !i ? -(1 << 20) : i == 128 ? 1 << 20
              : tx_l2t(tx_cos(16384 - th), tx_cos(th)));
  z->l2t[129] = 1 << 21;
}

static void tx_free(tx_st * z) {
  sz i;
  if (!z) return;
  Fi((sz) TX_VN * TX_VK, xfree(z->pc[i]));
  rp_free(z->rp);  xfree(z->h);
  bm_free(&z->map);  xfree(z->pc);  xfree(z->LV);  xfree(z);
}

static INLINE u32 * tx_addr(const tx_st * z, uint64_t key, u32 * tag) {
  uint64_t h = key * K_GOLD;
  *tag = (u32) (h >> 20) | 1;
  return z->t + ((sz) (h >> (64 - (z->tb - TX_LB))) << TX_LB);
}

static INLINE u32 * tx_claim(const tx_st * z, u32 * l, u32 tag) {
  sz at = (sz) (l - z->t) >> TX_LB;
  u32 * o;
  int i;
  if (l[0] == tag) return l;
  for (i = 1; i < TX_WAYS; i++) {
    o = z->t + ((at ^ (sz) i) << TX_LB);
    if (o[0] == tag) return o;
    if ((o[1] & TX_NMAX) < (l[1] & TX_NMAX)) l = o;
  }
  l[0] = tag;  l[1] = l[2] = l[3] = l[4] = l[5] = l[6] = l[7] = 0;
  return l;
}

static INLINE void tx_open(const tx_st * z, tx_cx * c) {
  u32 tag[TX_NH];
  int i;
  Fi(c->nh, c->bk[i] = tx_addr(z, c->key[i], tag + i);
            PREFETCH(c->bk[i]));
  Fi(c->nh, c->bk[i] = tx_claim(z, c->bk[i], tag[i]));
  c->node = 1;
}

static INLINE void tx_step(const tx_st * z, tx_cx * c, int bit) {
  int i;
  c->node = c->node * 2 + bit;
  if (c->node < TX_BKT) return;
  Fi(c->nh, c->key[i] = TK2(c->key[i], c->node));
  tx_open(z, c);
}

static INLINE int tx_cl(int v) { return CLAMP(v, -2047, 2047); }

static INLINE u32 tx_upd(u32 v, u32 p0, int bit, const u16 * rec, u32 lim) {
  u32 n = v & TX_CMAX;
  i32 p = n ? (i32) (v >> TX_CB) : (i32) (p0 << 6);
  p += (i32) ((int64_t) ((bit ? (1 << 22) - 1 : 0) - p) * rec[n] >> 16);
  return (u32) p << TX_CB | (n + (n < lim));
}

static INLINE u32 tx_nupd(const tx_st * z, u32 v, u32 p0, int bit) {
  u32 n = v & TX_NMAX, h = v >> 8 & (TX_HN - 1), c = h >> 4;
  i32 p = n ? (i32) (v >> 16) : (i32) p0;
  p += (i32) (((int64_t) ((bit ? 65535 : 0) - p) * z->rec[n] + 32768) >> 16);
  h = (c + (c < 7)) << 4 | ((h << 1 | (u32) bit) & 15);
  return (u32) p << 16 | h << 8 | (n + (n < TX_NMAX));
}

static INLINE int tx_raw(int bit) {
  PROF(prof_sym(om_comp, 0, 1, 2));
  return om_fbit(TX_HALF, bit);
}

static INLINE i16 tx_cin(const tx_st * z, u32 v, int pst, const i16 * conf) {
  u32 n = v & TX_CMAX;
  return (i16) (n ? (z->st[v >> 20] - pst) * conf[n] >> (8 - TX_XS) : 0);
}

static INLINE u32 tx_apm(const u16 * a, int s, int * lo, int * wt) {
  *lo = (s + 2048) >> 7;  *wt = (s + 2048) & 127;
  return ((u32) a[*lo] * (u32) (128 - *wt) + (u32) a[*lo + 1] * (u32) *wt) >> 7;
}

static INLINE void tx_apu(u16 * a, int lo, int wt, int bit) {
  int g = bit ? 65535 : 0;
  a[lo] = (u16) (a[lo] + ((g - a[lo]) * (128 - wt) >> TX_AR));
  a[lo + 1] = (u16) (a[lo + 1] + ((g - a[lo + 1]) * wt >> TX_AR));
}

static INLINE i16 tx_sin(u32 v) {
  return (i16) (v & TX_CMAX ? cm_str16[v >> 16] * (int) MIN(v & TX_CMAX, 32) >> 5
                            : 0);
}

static INLINE void tx_ref(tx_st * z, int bit, int ty, int cls, int b) {
  z->xb = bit;  z->xt = ty;  z->xc = cls;  z->xs = b;
}

static INLINE int tx_fbit(const tx_st * z, u32 p0, int bit) {
  if (z->rd) return rc_dec_bit_raw(z->rd, p0);
  rc_enc_bit_raw(z->re, p0, bit);
  return bit;
}

static NOINLINE int tx_rcode(tx_st * z, u32 pf, int bit) {
  u32 * c[3];
  i16 x[TX_SG_N], * w = z->xw[z->xt * 4 + (z->xh & 3)];
  int i, s, e, hit;
  c[0] = z->xp + z->xc;
  c[1] = z->xq + (z->xt << 8 | (z->xh & 255));
  c[2] = z->xr + (z->xt << 5 | z->xs);
  memset(x, 0, sizeof x);
  x[0] = cm_str16[pf];
  Fi(3, x[i + 1] = (i16) (z->xb ? tx_sin(*c[i]) : -tx_sin(*c[i])));
  s = CLAMP(sk_dot(x, w, TX_SG_N) >> TX_SG_SH, -2047, 2047);
  pf = cm_squash16[s + 2048];
  pf = CLAMP(pf, TX_X_PMIN, 65536 - TX_X_PMIN);
  PROF(prof_sym(om_comp, bit ? 65536 - pf : 0, bit ? 65536 : 65536 - pf,
                65536));
  bit = tx_fbit(z, 65536 - pf, bit);
  e = (((bit << 16) - (int) pf) >> 1) * TX_X_RT >> 8;
  sk_train(x, w, CLAMP(e, -32767, 32767), TX_SG_N);
  hit = bit == z->xb;
  Fi(3, *c[i] = tx_upd(*c[i], TX_HALF, hit, z->rec, TX_NMAX));
  z->xh = (z->xh << 1 | hit) & 255;
  z->xb = -1;
  return bit;
}

static INLINE int tx_bit(tx_st * z, u32 pf, int bit) {
  if (UNLIKELY(z->xb >= 0)) return tx_rcode(z, pf, bit);
  PROF(prof_sym(om_comp, bit ? 65536 - pf : 0, bit ? 65536 : 65536 - pf,
                65536));
  return tx_fbit(z, 65536 - pf, bit);
}

static INLINE int tx_code(tx_st * z, tx_in * q, u32 p1, const int * ws, int nws,
                          u32 ar, u32 ar2, int bit) {
  u16 * ap = z->ap[ar & (TX_NA - 1)], * ap2 = z->ap2[ar2 & (TX_NA - 1)];
  int pst, i, sw[TX_NWS], wl[TX_NWS], s = 0, lo, wt, lo2, wt2, e;
  u32 pm, pa, pc, pf, fm = 0;
  int pb, nc = q->nc, nd = q->nd, ni = q->ni;
  Fi(nws, PREFETCH(z->w[ws[i]]));
  PREFETCH(ap);  PREFETCH(ap + TX_AN - 1);
  if (ar2) { PREFETCH(ap2);  PREFETCH(ap2 + TX_AN - 1); }
  p1 = CLAMP(p1, TX_PMIN, 65536 - TX_PMIN);
  pst = cm_str16[p1];
  pb = (pst + 2048) >> 9;
  Fi(nc,
    u32 v = *q->c[i], n = v & TX_NMAX;
    q->x[2 + 2 * i] = (i16) (n ? (z->st[v >> 20] - pst) * z->conf[n] >>
                                 (8 - TX_XS) : 0);
    fm |= (u32) (n != 0) << i;
    q->m[i] = z->sm[q->ty * TX_NH + i][v >> 8 & (TX_HN - 1)] + pb;
    q->x[3 + 2 * i] = (i16) ((z->st[*q->m[i] >> 4] - pst) * (1 << TX_XS)));
  Fi(nd, q->x[2 + 2 * nc + i] = tx_cin(z, *q->d[i], pst, z->conf));
  q->x[0] = (i16) (pst * (1 << TX_XS));  q->x[1] = 256 << TX_XS;
  Fi(nws, wl[i] = ws[i]);
  if (q->wf >= 0) wl[nws++] = q->wf + (int) (fm & (TX_W_FM - 1));
  Fi(nws,
    sw[i] = tx_cl(sk_dot(q->x, z->w[wl[i]], ni) >> (TX_WS + TX_XS));
    s += sw[i]);
  s = nws == 2 ? s >> 1 : nws == 4 ? s >> 2 : s / nws;
  pm = cm_squash16[s + 2048];
  pa = tx_apm(ap, s, &lo, &wt);
  pc = ar2 ? tx_apm(ap2, s, &lo2, &wt2) : pa;
  pf = (pm * 2 + pa + pc) >> 2;
  pf = CLAMP(pf, TX_PFMIN, 65536 - TX_PFMIN);
  bit = tx_bit(z, pf, bit);
  Fi(nws,
    i16 * w = z->w[wl[i]];
    u8 * wn = z->wn + wl[i];
    e = (((bit << 16) - (int) cm_squash16[sw[i] + 2048]) >> 1) * z->rt[*wn] >> 8;
    sk_train(q->x, w, CLAMP(e, -32767, 32767), ni);
    if (*wn < 255) ++*wn);
  tx_apu(ap, lo, wt, bit);
  if (ar2) tx_apu(ap2, lo2, wt2, bit);
  Fi(nc,
    *q->m[i] = (u16) (*q->m[i] + (((bit ? 65535 : 0) - *q->m[i]) >> TX_SMR));
    *q->c[i] = tx_nupd(z, *q->c[i], p1, bit));
  Fi(nd, *q->d[i] = tx_upd(*q->d[i], p1, bit, z->rec, TX_NMAX));
  return bit;
}

static INLINE int tx_code2(tx_st * z, tx_in * q, u32 p1, int w0, int w1, u32 ar,
                           int bit) {
  int ws[2];
  ws[0] = w0;  ws[1] = w1;
  return tx_code(z, q, p1, ws, 2, ar, 0, bit);
}

static INLINE void tx_bind(tx_in * q, const tx_cx * c) {
  int i;
  Fi(c->nh, q->c[i] = c->bk[i] + c->node);
  q->nc = c->nh;  q->nd = 0;
}

static void tx_frame(tx_st * z) {
  tx_fr * f;
  int i, j;
  if ((int) orec_fstart == z->h->lastfs) return;
  z->h->lastfs = (int) orec_fstart;
  f = TX_CUR(z);
  Fj(2, Fi(TX_PB,
    i32 d = ABS(z->h->Eold[j][i] - f->eo[j][i]);
    z->h->vol[j][i] += (d - z->h->vol[j][i]) >> TX_VSR));
  z->h->fi++;
  f = TX_CUR(z);
  memset(f, 0, sizeof *f);
  if (z->sink) memset(z->h->gv[z->h->fi & 3], -1, sizeof z->h->gv[0]);
  else if (z->rn) {
    z->rj = (z->rh->fi - z->rn + 1 + z->rk) & 3;
    z->r = z->rk < z->rn ? z->rh->F + z->rj : NULL;
    z->rk++;
  }
  f->C = orec_C;  f->flen = orec_flen;  f->LM = TX_PRV(z, 1)->LM;
  memcpy(f->eo, z->h->Eold, sizeof z->h->Eold);
  memcpy(f->en, z->h->Eold, sizeof z->h->Eold);
  z->h->prev[0] = z->h->prev[1] = 0;  z->h->tfcur = 0;
  Fj(2, Fi(TX_PB, z->h->Es[j][i] += (z->h->Eold[j][i] - z->h->Es[j][i]) >> TX_ESR));
}

static int tx_bandn(const tx_fr * f, int b) {
  return (TX_EB[b + 1] - TX_EB[b]) << f->LM;
}

static INLINE int tx_share(int l, int r) {
  if (l < 0 || r < 0) return 15;
  if (l + r <= 0) return 14;
  return (16 * l + (l + r)) / (2 * (l + r));
}

static INLINE u32 tx_div(const tx_st * z, u32 x, u32 t) {
  return t < TX_RQ ? (u32) ((uint64_t) x * z->rq[t] >> 32) : x / t;
}

static INLINE int tx_shq(const tx_st * z, int l, int r) {
  if (l < 0 || r < 0) return 15;
  if (l + r <= 0) return 14;
  return (int) tx_div(z, (u32) (16 * l + (l + r)), (u32) (2 * (l + r)));
}

static INLINE i32 tx_khq(const tx_st * z, int K, u32 L, u32 T) {
  return T ? (i32) tx_div(z, ((u32) K * L) << 8, T) : -1;
}

static INLINE void tx_fit(u32 * l, u32 * t) {
  if (*t >= TX_RQ / 2) {
    int sh = (int) blr_ilog(*t) - (TX_RQB - 1);
    *l >>= sh;  *t >>= sh;
  }
}

static int tx_bk9(int x) {
  return x <= 2 ? MAX(x, 0) : x <= 4 ? 3 : x <= 8 ? 4 : x <= 16 ? 5
       : x <= 32 ? 6 : x <= 64 ? 7 : 8;
}

static i32 tx_cpred(const tx_st * z, int b, int c) {
  static const i32 PC[4] = { 29440, 26112, 21248, 16384 };
  i32 coef = TX_CUR(z)->intra ? 0 : PC[orec_LM & 3];
  i32 o = MAX(-9 * (1 << TX_EQ), z->h->Eold[c][b]);
  return (i32) ((int64_t) coef * o >> 15) + z->h->prev[c];
}

static void tx_cupd(tx_st * z, int b, int c, int qi) {
  static const i32 BC[4] = { 30147, 22282, 12124, 6554 };
  tx_fr * f = TX_CUR(z);
  i32 beta = f->intra ? 4915 : BC[orec_LM & 3];
  i32 q = (i32) CLAMP(qi, -4096, 4096) * (1 << TX_EQ);
  i32 e = tx_cpred(z, b, c) + q;
  e = CLAMP(e, -(1 << 24), 1 << 24);
  f->qi[c][b] = qi;
  f->en[c][b] = f->ce[c][b] = e;
  z->h->prev[c] += q - (i32) ((int64_t) beta * q >> 15);
  z->h->prev[c] = CLAMP(z->h->prev[c], -(1 << 24), 1 << 24);
  z->h->Eold[c][b] = e;
  if (f->C == 1) { f->en[1][b] = f->ce[1][b] = e;  z->h->Eold[1][b] = e; }
}

static INLINE i16 tx_num(int64_t d, int64_t wd) {
  int64_t v = wd > 0 ? d * (1 << TX_XS) / wd : d * (1 << TX_XS);
  return (i16) CLAMP(v, -(2047 << TX_XS), 2047 << TX_XS);
}

static INLINE i16 tx_nr(i32 d, int rc) {
  i32 v = (i32) (((int64_t) d * rc) >> (14 - TX_XS));
  return (i16) CLAMP(v, -(2047 << TX_XS), 2047 << TX_XS);
}

static void tx_lap(unsigned fs0, int decay, u32 * cum) {
  u32 pm[TX_LW + 1], fs;
  int k;
  pm[0] = fs0 ? fs0 : 1;
  fs = ((32768 - 2 * 16 - fs0) * (u32) (16384 - decay) >> 15) + 1;
  for (k = 1; k <= TX_LW; k++) {
    pm[k] = fs;
    if (fs > 1) fs = (((2 * fs - 2) * (u32) decay) >> 15) + 1;
  }
  cum[0] = 0;
  Fk(2 * TX_LW + 1, cum[k + 1] = cum[k] + pm[ABS(k - TX_LW)]);
}

static INLINE u32 tx_p16(u32 a, u32 t) {
  u32 p = t ? (u32) (((uint64_t) a << 16) / t) : TX_HALF;
  return CLAMP(p, TX_PMIN, 65536 - TX_PMIN);
}

static void tx_epred(tx_st * z, int b, int c, int fine, i32 * P) {
  tx_fr * f = TX_CUR(z), * p2 = TX_PRV(z, 2);
  const i32 * eo = f->eo[c], * en = f->en[c], * es = z->h->Es[c];
  int s0 = orec_bstart, bm = b - (b > s0);
  i32 d1 = b > s0 ? en[b - 1] - eo[b - 1] : 0;
  P[0] = eo[b];  P[1] = es[b];  P[2] = eo[b] + d1;
  P[3] = b > s0 ? es[b] + en[b - 1] - es[b - 1] : es[b];
  if (c) {
    P[4] = eo[b] + f->en[0][b] - f->eo[0][b];
    P[5] = f->en[0][b] + es[b] - z->h->Es[0][b];
  } else {
    P[4] = b > s0 + 1 ? eo[b] + (d1 + en[b - 2] - eo[b - 2]) / 2 : P[2];
    P[5] = p2->en[c][b];
  }
  if (fine && b + 1 < orec_bend && b + 1 < TX_PB)
    P[3] = eo[b] + (en[bm] - eo[bm] + en[b + 1] - eo[b + 1]) / 2;
  P[6] = eo[b] + (b > s0 + 1 ? en[b - 2] - eo[b - 2] : 0);
  P[7] = c && b + 1 < orec_bend && b + 1 < TX_PB
       ? eo[b] + f->en[0][b + 1] - f->eo[0][b + 1] : eo[b] + d1 / 2;
  P[8] = 2 * eo[b] - p2->en[c][b];
}

static int tx_coarse(tx_st * z, oprec * op, int b, int c, int dec) {
  tx_fr * f = TX_CUR(z), * p = TX_PRV(z, 1);
  u32 cum[2 * TX_LW + 2];
  int v = dec ? 0 : op->v, T, t, dir, step = 0, bit, i, lm = orec_LM & 3;
  int re = 0, rq = INT_MAX;
  i32 pred = tx_cpred(z, b, c), P[TX_NP];
  int r0 = tx_fq(f->eo[c][b] - pred, 1 << TX_EQ, 6);
  int pq0 = tx_qb(p->qi[c][b], 4), pb1 = b ? tx_qb(f->qi[c][b - 1], 4) : 9;
  int oc = c ? tx_qb(f->qi[0][b], 4) : 9;
  int lr = c ? tx_fq((int64_t) f->en[0][b] - f->eo[1][b], 1 << TX_EQ, 6) : 9;
  tx_cx x, y;
  tx_in q;
  uint64_t g = TK4(0xC0, f->intra, lm, op->kind);
  if (op->kind != OP_LAPLACE) {
    x.nh = 4;
    x.key[0] = TK3(g, b, 1);
    x.key[1] = TK3(g, r0, 2);
    x.key[2] = TK4(g, b, pq0, 3);
    x.key[3] = TK4(g, oc, r0, 4);
    tx_open(z, &x);
    memset(q.x, 0, sizeof q.x);  q.wf = -1;  q.ty = TX_T_CO;
    q.xn = 2 + 2 * x.nh;  q.ni = (q.xn + 7) & ~7;
    if (op->kind == OP_LOGP) {
      tx_bind(&q, &x);
      return tx_code2(z, &q, TX_HALF, TX_W_CO0 + 60, TX_W_CO1 + 300 + b,
                     (u32) TK2(0xC1, b), v);
    }
    Fi(2,
      tx_bind(&q, &x);
      bit = tx_code2(z, &q, TX_HALF, TX_W_CO0 + 61 + i,
                    TX_W_CO1 + 300 + b, (u32) TK2(0xC2, i), dec ? 0 : v > i);
      if (!bit) return i;
      tx_step(z, &x, bit));
    return 2;
  }
  tx_lap(op->aux, (int) op->ftb, cum);
  tx_epred(z, b, c, 0, P);
  T = (int) blr_fdiv((int64_t) P[1] + P[2] + P[3] + P[4] - 4 * (int64_t) pred,
                     4 << TX_EQ) + 1;
  T = CLAMP(T, -TX_CT, TX_CT);
  x.nh = 4;
  x.key[0] = TK5(g, b, c, T, 1);
  x.key[1] = TK6(g, b, c, r0, T, 2);
  x.key[2] = TK6(g, b, pq0, pb1, c, 4);
  x.key[3] = TK6(g, c, oc, r0, lr, 5);
  x.key[2] = TK2(x.key[2], T);  x.key[3] = TK2(x.key[3], T);
  tx_open(z, &x);
  memset(q.x, 0, sizeof q.x);  q.wf = -1;  q.ty = TX_T_CO;
  q.xn = 2 + 2 * TX_NH;  q.ni = (q.xn + TX_NP + 7) & ~7;
  t = T;  dir = 0;
  if (z->r && z->r->LM == lm) {
    rq = z->r->qi[c][b];
    re = tx_fq((int64_t) z->r->ce[c][b] - pred, 1 << TX_EQ, 60);
  }
  for (;;) {
    int dc = !dir ? 0 : dir > 0 ? 1 : 2;
    int nd = !dir ? 0 : dir > 0 ? 1 + MIN(step, 2) : 4 + MIN(step, 2);
    int sl = nd + 1, bn[6], want;
    u32 lo_ = cum[CLAMP(t + TX_LW, 0, 2 * TX_LW + 1)], p1;
    u32 hi_ = cum[CLAMP(t + TX_LW + 1, 0, 2 * TX_LW + 1)];
    int64_t thr = (int64_t) pred + (int64_t) t * (1 << TX_EQ) - (1 << (TX_EQ - 1));
    if (!dir) {
      p1 = tx_p16(cum[2 * TX_LW + 1] - lo_, cum[2 * TX_LW + 1]);
      want = v >= t;
    } else if (dir > 0) {
      u32 a = cum[2 * TX_LW + 1] - cum[CLAMP(t + TX_LW - 1, 0, 2 * TX_LW + 1)];
      p1 = tx_p16(cum[2 * TX_LW + 1] - lo_, a);
      want = v >= t;
    } else {
      p1 = tx_p16(lo_, hi_);
      want = v < t;
    }
    Fi(TX_NP,
      int64_t e = P[i] - thr;
      if (i < 6) bn[i] = (int) CLAMP(blr_fdiv(e, 1 << (TX_EQ - 2)) + 8, 0, 15);
      q.x[q.xn + i] = tx_num(dir < 0 ? -e : e, 4));
    y.nh = 6;
    y.key[0] = TK3(0xD0, bn[0], bn[1]);
    y.key[1] = TK3(0xD1, bn[2], bn[4]);
    y.key[2] = TK4(0xD2, f->trans * 2 + p->trans, b, bn[1]);
    y.key[3] = TK4(0xD3, lm * 4 + f->intra * 2 + c, b, t + 32);
    y.key[4] = TK3(0xD4, bn[4] * 16 + bn[5], c);
    y.key[5] = TK4(0xD5, b * 2 + c, bn[0], bn[2]);
    tx_open(z, &y);
    Fi(x.nh, q.c[i] = x.bk[i] + sl);
    Fi(y.nh, q.c[x.nh + i] = y.bk[i] + sl);
    q.nc = x.nh + y.nh;  q.nd = 0;
    if (rq != INT_MAX)
      tx_ref(z, dir < 0 ? re < t : re >= t, TX_T_CO, TX_X_C_CO +
             ((re == rq) * 2 + (dir != 0)) * 4 + MIN(ABS(re - t), 3), b);
    bit = tx_code2(z, &q, p1, TX_W_CO0 + (dc * 4 + MIN(step, 3)) * 2 + c,
                   TX_W_CO1 + b * 3 + dc, (u32) TK4(0xC3, dc, bn[2], bn[1]),
                   dec ? 0 : want);
    if (!dir) { dir = bit ? 1 : -1;  t += dir;  continue; }
    if (!bit) { v = dir > 0 ? t - 1 : t;  break; }
    step++;  t += dir;
    if (t > TX_LW || t < -TX_LW) {
      u32 e = dec ? 0 : (u32) (dir > 0 ? v - t + 1 : t - v);
      FATAL_IF_HOT(!dec && e >> TX_ESC)("opus: coarse energy step too large");
      Fi(TX_ESC,
        int eb = tx_raw(dec ? 0 : (int) (e >> (TX_ESC - 1 - i) & 1));
        if (dec) e = e << 1 | (u32) eb);
      v = dir > 0 ? t - 1 + (int) e : t - (int) e;
      break;
    }
  }
  return v;
}

static int tx_vq(i32 v) {
  int l = v > 32 ? (int) ((tx_ilog2q((uint64_t) v) - ((i32) 5 << 16)) >> 15) : 0;
  return MIN(l, 7);
}

static int tx_fine(tx_st * z, oprec * op, int b, int c, int dec) {
  tx_fr * f = TX_CUR(z), * p = TX_PRV(z, 1);
  int nb = (int) op->ftb, v = dec ? 0 : op->v, lo = 0, i, nm, bit, vq, cq;
  int s0 = orec_bstart, lfx = p->fn[c][b] == nb ? p->fv[c][b] : 256;
  const i32 * eo = f->eo[c], * en = f->en[c];
  i32 P[TX_NP], base = en[b] - (1 << (TX_EQ - 1));
  int rv = -1, rx = 0;
  tx_cx x;
  tx_in q;
  tx_epred(z, b, c, 1, P);
  { i32 sum = 0;
    int n = 0, j;
    for (j = b - 1; j >= s0 && j >= b - 3; j--) { sum += ABS(en[j] - eo[j]);  n++; }
    if (c) { sum += 2 * ABS(f->en[0][b] - f->eo[0][b]);  n += 2; }
    vq = tx_vq(z->h->vol[c][b]);  cq = tx_vq(n ? sum / n : z->h->vol[c][b]); }
  memset(q.x, 0, sizeof q.x);  q.wf = -1;  q.ty = TX_T_FI;
  q.xn = 2 + 2 * 6;  q.ni = (q.xn + TX_NP + 7) & ~7;
  nm = MIN(nb, TX_FMOD);
  if (z->r && z->r->LM == (orec_LM & 3)) {
    int64_t e = (int64_t) z->r->en[c][b] - base;
    rx = z->r->fn[c][b] == nb && z->r->ce[c][b] == en[b];
    rv = rx ? z->r->fv[c][b]
            : (int) blr_fdiv(CLAMP(e, 0, (1 << TX_EQ) - 1) << nb, 1 << TX_EQ);
  }
  Fi(nb,
    int half = 1 << (nb - 1 - i), bn[6], j;
    if (i >= nm) bit = tx_raw(dec ? 0 : v >= lo + half);
    else {
      i32 wd = (1 << TX_EQ) >> (i + 1);
      i32 mid = base + (lo + half) * ((1 << TX_EQ) >> nb);
      Fj(TX_NP,
        int64_t e = (int64_t) P[j] - mid;
        if (j < 6) bn[j] = (int) CLAMP(blr_fdiv(e * 4, wd) + 8, 0, 15);
        q.x[q.xn + j] = tx_num(e, 2));
      x.nh = 6;
      x.key[0] = TK4(0xF0, i, bn[0], bn[1]);
      x.key[1] = TK4(0xF1, i, bn[2], bn[4]);
      x.key[2] = TK3(0xF2, i, (vq * 8 + cq) * 16 + bn[0]);
      x.key[3] = TK4(0xF3, i, b * 2 + c, bn[4]);
      x.key[4] = TK4(0xF4, i, (b * 2 + c) * 16 + nb, lfx * 256 + lo);
      x.key[5] = TK4(0xF5, i, nb, bn[3] * 16 + bn[5]);
      tx_open(z, &x);
      tx_bind(&q, &x);
      if (rv >= 0) tx_ref(z, rv >= lo + half, TX_T_FI, TX_X_C_FI + i * 2 + rx, b);
      bit = tx_code2(z, &q, TX_HALF, TX_W_FI0 + i * 2 + c, TX_W_FI1 + b * 4 + i,
                     (u32) TK4(0xF8, i, bn[0], bn[1]), dec ? 0 : v >= lo + half);
    }
    if (bit) lo += half);
  return lo;
}

static int tx_final(tx_st * z, oprec * op, int b, int c, int dec) {
  tx_fr * f = TX_CUR(z), * p = TX_PRV(z, 1);
  int v = dec ? 0 : op->v, fqb = orec_fq[b] & 15;
  int64_t e = ((int64_t) f->eo[c][b] - f->en[c][b]) * (2 << fqb);
  int dq = tx_fq(e, 1 << (TX_EQ - 2), 8);
  int ov = c ? f->fz[0][b] : 9;
  tx_cx x;
  tx_in q;
  x.nh = 6;
  x.key[0] = TK3(0xE1, b, c);
  x.key[1] = TK3(0xE2, dq, fqb);
  x.key[2] = TK4(0xE3, ov, dq, fqb);
  x.key[3] = TK4(0xE4, p->fz[c][b], dq, b);
  x.key[4] = TK4(0xE5, f->fn[c][b], f->fn[c][b] ? f->fv[c][b] & 7 : 0, fqb);
  x.key[5] = TK5(0xE7, b, f->fn[c][b], f->fn[c][b] ? f->fv[c][b] & 7 : 0, c);
  tx_open(z, &x);
  memset(q.x, 0, sizeof q.x);  q.wf = -1;  q.ty = TX_T_FZ;
  q.xn = 2 + 2 * x.nh;  q.ni = (q.xn + 1 + 7) & ~7;
  q.x[q.xn] = tx_num(e, 2);
  tx_bind(&q, &x);
  if (z->r && z->r->fz[c][b])
    tx_ref(z, z->r->fz[c][b] - 1, TX_T_FZ,
           TX_X_C_FZ + (z->r->fv[c][b] == f->fv[c][b]), b);
  return tx_code2(z, &q, TX_HALF, TX_W_FI0 + 64 + MIN(fqb, 7),
                 TX_W_FI1 + 200 + b * 2 + c, (u32) TK3(0xE6, dq, fqb), v);
}

static int tx_heap(int dep, int off, int W) {
  int w;
  if (dep < 0 || dep > 5 || off < 0) return 63;
  w = W >> dep;
  if (w <= 0) return 63;
  return MIN((1 << dep) + off / w, 63);
}

static INLINE u32 tx_thc(int mode, int qn, int x) {
  int h;
  if (x > qn + 1) x = qn + 1;
  if (mode == 0) {
    h = qn / 2 + 1;
    return (u32) (x <= h ? 3 * x : 3 * h + x - h);
  }
  if (mode == 2) {
    h = qn >> 1;
    return (u32) (x <= h + 1 ? x * (x + 1) / 2
                             : (h + 1) * (h + 1) -
                               (qn + 1 - x) * (qn + 2 - x) / 2);
  }
  return (u32) x;
}

static int tx_mass(const tx_fr * f, int role, int b, int lo, int hi) {
  int i, base = TX_EB[b] << f->LM, s = 0;
  if (!f->hy[role][b]) return -1;
  hi = MIN(hi, tx_bandn(f, b));
  for (i = lo; i < hi; i++) s += ABS(f->y[role][base + i]);
  return s;
}

static int tx_ang(const tx_st * z, int64_t el, int64_t er) {
  i32 r;
  int lo = 0, hi = 128;
  if (el <= 0 && er <= 0) return -1;
  if (er <= 0) return 0;
  if (el <= 0) return 16384;
  r = (tx_ilog2q((uint64_t) er) - tx_ilog2q((uint64_t) el)) / 64;
  while (hi - lo > 1) {
    int m = (lo + hi) / 2;
    if (z->l2t[m] <= r) lo = m;  else hi = m;
  }
  return lo * 128 + 64;
}

static int64_t tx_en(const tx_fr * f, int role, int b, int lo, int hi) {
  int i, base = TX_EB[b] << f->LM;
  int64_t s = 0;
  if (!f->hy[role][b]) return -1;
  hi = MIN(hi, tx_bandn(f, b));
  for (i = lo; i < hi; i++) s += (int) f->y[role][base + i] * f->y[role][base + i];
  return s;
}

static int tx_theta(tx_st * z, oprec * op, int b, int dec) {
  tx_fr * f = TX_CUR(z), * p = TX_PRV(z, 1), * p2 = TX_PRV(z, 2);
  int qn = (int) op->nsym - 1, mode = (int) op->ftb, N = (int) op->aux;
  int v = dec ? 0 : op->v, i, lo, hi, dep = 0;
  int st = orec_thst & 1, role = st ? 4 : orec_pvqrole & 3, W = tx_bandn(f, b);
  int hp = st ? 0 : tx_heap(orec_pdep, orec_pvqoff, W);
  int same = p->LM == f->LM && p->trans == f->trans;
  int pth = same ? p->th[b][role][hp] - 1 : -1;
  int pth2 = p2->LM == f->LM ? p2->th[b][role][hp] - 1 : -1;
  int nth = b ? f->th[b - 1][role][st ? 0 : 1] - 1 : -1;
  int part = !st ? f->th[b][role ^ 1][hp] - 1 : -1;
  int sth = z->ths[b][role][hp];
  int pq, pq2, nq, aq, ps, os, lrd, pe = -1, xe = -1;
  int rq = -1, P[6], w0, w1, r0 = MAX(orec_pvqoff, 0), r1 = r0 + N, r2 = r0 + 2 * N;
  uint64_t g;
  tx_cx x;
  tx_in q;
  FATAL_UNLESS(qn >= 1 && qn <= TX_QN && mode >= 0 && mode <= 2 && N >= 0,
               "opus: unexpected angle resolution %d", qn);
  pq = pth < 0 ? -1 : (pth * qn + 8192) / 16384;
  pq2 = pth2 < 0 ? -1 : (pth2 * qn + 8192) / 16384;
  nq = nth < 0 ? -1 : (nth * qn + 8192) / 16384;
  aq = part < 0 ? -1 : (part * qn + 8192) / 16384;
  lrd = f->C == 2
      ? tx_fq((int64_t) f->en[0][b] - f->en[1][b], 1 << (TX_EQ - 1), 8) : 99;
  if (st) {
    ps = tx_share(tx_mass(p, 1, b, 0, W), tx_mass(p, 0, b, 0, W));
    os = tx_share(tx_mass(p2, 1, b, 0, W), tx_mass(p2, 0, b, 0, W));
  } else {
    ps = same ? tx_share(tx_mass(p, role, b, r0, r1), tx_mass(p, role, b, r1, r2))
              : 15;
    os = tx_share(tx_mass(f, role ^ 1, b, r0, r1),
                  tx_mass(f, role ^ 1, b, r1, r2));
    if (same && p->hy[role][b])
      pe = tx_ang(z, tx_en(p, role, b, r0, r1), tx_en(p, role, b, r1, r2));
    if (f->hy[role ^ 1][b])
      xe = tx_ang(z, tx_en(f, role ^ 1, b, r0, r1),
                  tx_en(f, role ^ 1, b, r1, r2));
  }
  P[0] = pth;  P[1] = sth;  P[2] = st ? nth : part;  P[3] = pe;  P[4] = xe;
  P[5] = pth2;
  g = TK4(0x7E, st, qn, mode);
  x.nh = 10;
  x.key[0] = TK4(g, b, orec_pdep, 1);
  x.key[1] = TK4(g, pq, pq2, 2);
  x.key[2] = TK3(g, nq, 3);
  x.key[3] = TK4(g, aq, role, 4);
  x.key[4] = TK5(g, pq, b, orec_pdep, 5);
  x.key[5] = TK4(g, ps, orec_pdep, 6);
  x.key[6] = TK4(g, os, ps, 7);
  x.key[7] = TK4(g, lrd, b, 8);
  x.key[8] = TK5(g, hp, role, b, 9);
  x.key[9] = TK4(g, tx_lb(orec_pb / MAX(N, 1)), N, 10);
  tx_open(z, &x);
  memset(q.x, 0, sizeof q.x);  q.wf = -1;  q.ty = TX_T_TH;
  q.xn = 2 + 2 * x.nh;  q.ni = (q.xn + 6 + 7) & ~7;
  w0 = TX_W_TH0 + ((st * 3 + mode) * 4 +
                   (qn < 16 ? 0 : qn < 64 ? 1 : qn < 200 ? 2 : 3)) * 9;
  w1 = TX_W_TH1 + (b * 2 + st) * 9;
  lo = 0;  hi = qn;
  if (z->r && z->r->LM == f->LM && z->r->trans == f->trans)
    rq = z->r->th[b][role][hp] - 1;
  if (rq >= 0) rq = (rq * qn + 8192) / 16384;
  while (lo < hi) {
    int mid = lo + (hi - lo + 1) / 2, bit;
    u32 a = tx_thc(mode, qn, hi + 1) - tx_thc(mode, qn, mid);
    u32 t = tx_thc(mode, qn, hi + 1) - tx_thc(mode, qn, lo);
    Fi(6,
      int64_t e = P[i] < 0 ? 0 : (int64_t) P[i] * qn - (int64_t) mid * 16384 + 8192;
      q.x[q.xn + i] = P[i] < 0 ? 0 : tx_num(e, (int64_t) 16 * (hi - lo + 1)));
    tx_bind(&q, &x);
    if (rq >= 0)
      tx_ref(z, rq >= mid, TX_T_TH,
             TX_X_C_TH + st * 8 + MIN(tx_lb(2 * ABS(2 * (rq - mid) + 1)), 7), b);
    bit = tx_code2(z, &q, tx_p16(a, t), w0 + MIN(dep, 8), w1 + MIN(dep, 8),
                  (u32) TK4(g, x.node, dep, pq), dec ? 0 : v >= mid);
    if (bit) lo = mid;  else hi = mid - 1;
    tx_step(z, &x, bit);
    dep++;
  }
  v = lo;
  { int th = v * 16384 / qn;
    short * s = &z->ths[b][role][hp];
    f->th[b][role][hp] = (short) (1 + th);
    *s = (short) (*s < 0 ? th : *s + ((th - *s) >> TX_THR)); }
  return v;
}

static int tx_grow(tx_tn * t, const u32 * cum, int lo, int hi, int * cnt) {
  u32 tot = cum[hi + 1] - cum[lo], half = tot / 2;
  int a = lo, c = hi - 1, s, id = (*cnt)++;
  while (a < c) {
    int m = (a + c) / 2;
    if (cum[m + 1] - cum[lo] >= half) c = m;  else a = m + 1;
  }
  s = a;
  if (s > lo && 2 * (cum[s] - cum[lo]) + (cum[s + 1] - cum[s]) > tot) s--;
  t[id].s = (u8) s;  t[id].id = (u8) id;
  t[id].p1 = (u16) tx_p16(tot - (cum[s + 1] - cum[lo]), tot);
  t[id].l = (u8) (lo < s ? tx_grow(t, cum, lo, s, cnt) : 0);
  t[id].r = (u8) (s + 1 < hi ? tx_grow(t, cum, s + 1, hi, cnt) : 0);
  return id;
}

static const tx_tn * tx_prior(tx_st * z, int n, int k) {
  tx_tn ** s = z->pc + (sz) n * TX_VK + k;
  i32 lg[TX_VK + 1], mx = INT32_MIN;
  u32 c[TX_VK + 2];
  int n1 = n >> 1, n2 = n - n1, i, cnt = 0;
  if (*s) return *s;
  *s = xmalloc((sz) k * sizeof **s);
  for (i = 0; i <= k; i++) {
    lg[i] = z->LV[(sz) n1 * TX_VK + i] + z->LV[(sz) n2 * TX_VK + k - i];
    if (lg[i] > mx) mx = lg[i];
  }
  c[0] = 0;
  for (i = 0; i <= k; i++) {
    i32 d = mx - lg[i];
    u32 m = d >= (i32) 24 << 16 ? 1
          : (u32) (((uint64_t) 1 << (24 - (d >> 16))) * z->X2[(d >> 8) & 255]
                   >> 30);
    c[i + 1] = c[i] + (m ? m : 1);
  }
  tx_grow(*s, c, 0, k, &cnt);
  return *s;
}

static INLINE int tx_rel(int mid, i32 kq) {
  i32 d, m;
  if (kq < 0) return 0;
  d = (i32) mid * 256 - kq;  m = ABS(d);
  return 1 + (m <= 128 ? 0 : m <= 384 ? 1 : m <= 768 ? 2 : m <= 1536 ? 3 : 4) +
         (d > 0) * 5;
}

static INLINE int tx_sg3(int v) { return v > 0 ? 1 : v < 0 ? 2 : 0; }

static int tx_sign(tx_st * z, tx_pv * g, const int * y, int j, int mg,
                         int neg) {
  int at = g->at + j, o = g->yx ? g->yx[j] : 0, pos = g->base + j;
  int pv = g->yp ? g->yp[j] : 0, ms = g->role >> 1, m3 = MIN(mg, 3) - 1;
  int nl = 0, rel = 0, zb, h = 0, i, s, s0, s1, bit, wsel, vsel, e, dist;
  u32 * ca = NULL, * cb = NULL, * cc, * cd, * ce = NULL, * ch;
  u32 pm, pf;
  i16 x[TX_SG_N];
  memset(x, 0, sizeof x);
  x[TX_SG_N - 1] = 256;
  if (o) {
    int pc = z->spc[ms * 2 + g->tr][at];
    for (i = 1; i <= 3; i++)
      if (j >= i && y[j - i] && g->yx[j - i])
        nl += ((y[j - i] < 0) == (g->yx[j - i] < 0) ? 1 : -1) * (i == 1 ? 2 : 1);
    rel = MIN(tx_lb(ABS(o)) + (ABS(o) > 1), 7);
    zb = CLAMP((pc >> 5) + 8, 0, 15);
    ca = z->sga + (((ms * 16 + zb) * 8 + rel) * 4 + m3);
    cb = z->sgb + (((ms * 9 + nl + 4) * 8 + rel) * 4 + m3);
    s = o < 0 ? 1 : -1;
    x[0] = (i16) (s * (*ca & TX_CMAX ? cm_str16[*ca >> 16] : 0));
    x[1] = (i16) (s * (*cb & TX_CMAX ? cm_str16[*cb >> 16] : 0));
    x[2] = (i16) (s * nl * 128);
    wsel = (ms * 8 + rel) * 4 + m3;
  } else wsel = 64 + (pv != 0) * 16 + MIN(g->ag, 3) * 4 + MIN(g->dg, 3);
  cc = z->sgc + ((g->role & 3) * TX_PBIN + at);
  for (i = 1; i <= 3; i++) h = h * 3 + (j < i ? 0 : tx_sg3(y[j - i]));
  cd = z->sgd + ((g->b * 4 + (g->role & 3)) * 27 + h);
  x[3] = tx_sin(*cc);
  x[4] = tx_sin(*cd);
  if (pv) {
    ce = z->sge + ((((MIN(ABS(pv), 4) - 1) * 4 + m3) * 4 + MIN(g->ag, 3)) * 4 +
                   MIN(g->dg, 3)) * 2 + (g->role & 1);
    x[5] = (i16) ((pv < 0 ? 1 : -1) * (*ce & TX_CMAX ? cm_str16[*ce >> 16] : 0));
  }
  dist = MIN(tx_lb(MAX(pos - z->lastsgd, 0)) + (pos - z->lastsgd > 1), 5);
  ch = z->sgh + ((z->lastsg * 6 + dist) * 2 + (g->B > 1)) * 2 + (mg > 1);
  x[6] = tx_sin(*ch);
  vsel = ((tx_sg3(pv) * 3 + tx_sg3(o)) * 3 + z->lastsg) * 2 + (mg > 1);
  s0 = tx_cl(sk_dot(x, z->sgw[wsel], TX_SG_N) >> TX_SG_SH);
  s1 = tx_cl(sk_dot(x, z->sgv[vsel], TX_SG_N) >> TX_SG_SH);
  s = (s0 + s1) >> 1;
  pm = cm_squash16[s + 2048];
  pf = CLAMP(pm, TX_SG_PMIN, 65536 - TX_SG_PMIN);
  if (UNLIKELY(g->yr != NULL) && g->yr[j])
    tx_ref(z, g->yr[j] < 0, TX_X_SG,
           TX_X_C_SG + (ABS(g->yr[j]) == mg) * 4 + MIN(mg, 4) - 1, g->b);
  bit = tx_bit(z, pf, neg);
  e = (((bit << 16) - (int) cm_squash16[s0 + 2048]) >> 1) * TX_SG_RT >> 8;
  sk_train(x, z->sgw[wsel], CLAMP(e, -32767, 32767), TX_SG_N);
  e = (((bit << 16) - (int) cm_squash16[s1 + 2048]) >> 1) * TX_SG_RT >> 8;
  sk_train(x, z->sgv[vsel], CLAMP(e, -32767, 32767), TX_SG_N);
  if (o) {
    int same = bit == (o < 0);
    *ca = tx_upd(*ca, TX_HALF, same, z->rec, TX_NMAX);
    *cb = tx_upd(*cb, TX_HALF, same, z->rec, TX_NMAX);
  }
  *cc = tx_upd(*cc, TX_HALF, bit, z->rec, TX_NMAX);
  *cd = tx_upd(*cd, TX_HALF, bit, z->rec, TX_NMAX);
  *ch = tx_upd(*ch, TX_HALF, bit, z->rec, TX_NMAX);
  if (pv) {
    int same = bit == (pv < 0);
    *ce = tx_upd(*ce, TX_HALF, same, z->rec, TX_NMAX);
    if (same) g->ag++;  else g->dg++;
  }
  z->lastsg = bit ? 2 : 1;  z->lastsgd = pos;
  return bit;
}

typedef void (* tx_nodef)(tx_st * z, tx_pv * g, int off, int n, int k, int dep,
                          int par, int gp, int sk_, int * y, int dec);

static INLINE void tx_node(tx_st * z, tx_pv * g, int off, int n, int k, int dep,
                           int par, int gp, int sk_, int * y, int dec,
                           const tx_var v, tx_nodef self) {
  const tx_tn * tn, * tc;
  int n1, n2, k1 = 0, i, lo, hi, step = 0;
  int ps, os, nbk, dp, pk, bk, av, ws[TX_NWS];
  i32 kp, kx, ku, kf, kg, kr = -1;
  int rc0 = 0;
  uint64_t gk;
  u32 * dcb, a1k, a2k;
  tx_cx x;
  tx_in q;
  if (k == 0) { Fi(n, y[off + i] = 0);  return; }
  if (n == 1) {
    int neg = tx_sign(z, g, y, off, k, dec ? 0 : y[off] < 0);
    y[off] = neg ? -k : k;
    return;
  }
  n1 = n >> 1;  n2 = n - n1;
  tn = tc = tx_prior(z, n, k);
  if (!dec) Fi(n1, k1 += ABS(y[off + i]));
  { int a = g->hp ? (int) (g->pp[off + n1] - g->pp[off]) : -1;
    int e = g->hp ? (int) (g->pp[off + n] - g->pp[off + n1]) : -1;
    int ax = g->pavail ? (int) (g->px[off + n1] - g->px[off]) : -1;
    int ex = g->pavail ? (int) (g->px[off + n] - g->px[off + n1]) : -1;
    u32 af = g->pf0[off + n1] - g->pf0[off], tf = g->pf0[off + n] - g->pf0[off];
    u32 ag = g->pf1[off + n1] - g->pf1[off], tg = g->pf1[off + n] - g->pf1[off];
    ps = tx_shq(z, a, e);  os = tx_shq(z, ax, ex);
    kp = a < 0 ? -1 : tx_khq(z, k, (u32) a, (u32) (a + e));
    kx = ax < 0 ? -1 : tx_khq(z, k, (u32) ax, (u32) (ax + ex));
    tx_fit(&af, &tf);  tx_fit(&ag, &tg);
    kf = g->hf ? tx_khq(z, k, af, tf) : -1;
    kg = g->hf ? tx_khq(z, k, ag, tg) : -1; }
  if (UNLIKELY(g->yr != NULL) && g->pr[off + n] != g->pr[off]) {
    int t = (int) (g->pr[off + n] - g->pr[off]);
    kr = (i32) (((g->pr[off + n1] - g->pr[off]) * (u32) k << 8) / (u32) t);
    rc0 = ABS(t - k);
    rc0 = (rc0 < 3 ? rc0 : rc0 < 5 ? 3 : 4) * 16 + MIN(k, 4) - 1;
  }
  ku = (i32) tx_div(z, ((u32) k * (u32) n1) << 8, (u32) n);
  nbk = tx_lb(n);
  dp = MIN(6, dep);  pk = par < 0 ? 15 : par;
  bk = tx_bk9(k);  av = (kx >= 0) * 2 + (kp >= 0);
  gk = (uint64_t) n | (uint64_t) k << 8;
  x.nh = v.nh;
  x.key[0] = TXK(gk, 1, g->b | g->role << 5);
  x.key[1] = TXK(gk, 12, (off ? ABS(y[off - 1]) : 255) |
                         (off > 1 ? ABS(y[off - 2]) : 255) << 8);
  x.key[2] = TXK(gk, 6, pk | (gp + 1) << 4 | dp << 8);
  x.key[3] = TXK(gk, 2, os);
  x.key[4] = TXK(gk, 9, pk | (sk_ < 0 ? 8 : MIN(7, sk_)) << 4);
  x.key[5] = TXK(gk, 13, g->K * 8 / g->N);
  x.key[6] = TXK(gk, 11, g->b | g->LM << 5 | (orec_spread & 3) << 7);
  tx_open(z, &x);
  memset(q.x, 0, sizeof q.x);  q.wf = -1;  q.ty = TX_T_SP;
  q.xn = 2 + 2 * x.nh + v.nd;  q.ni = (q.xn + TX_SPX + 7) & ~7;
  ws[0] = TX_W_SP0 + ((dp * 4) * 9 + bk) * 4 + av;
  ws[1] = TX_W_SP1 + ((g->b * 4 + g->role) * 8 + MIN(nbk, 7)) * 4;
  ws[2] = TX_W_SP2 + (ps * 16 + os) * 4;
  a1k = (u32) (gk * K_GOLD >> 40);
  a2k = (u32) ((gk | (uint64_t) ps << 16 | (uint64_t) os << 20) * K_MIX >> 40);
  dcb = z->dc;
  lo = 0;  hi = k;
  while (lo < hi) {
    int s = tc->s, bit, sb = MIN(3, step), up, wd = hi - lo;
    int di, nd = v.nd, wx[TX_NWS], th, rc;
    up = (s + 1) * 2 > k;
    tx_bind(&q, &x);
    di = ((dp * 4 + sb) * 11) * 9 * 2;
    if (nd > 0) q.d[q.nd++] = dcb + di + (tx_rel(s + 1, kp) * 9 + bk) * 2 + up;
    if (nd > 1)
      q.d[q.nd++] = dcb + TX_D_SP + di + (tx_rel(s + 1, kx) * 9 + bk) * 2 + up;
    if (nd > 2)
      q.d[q.nd++] = dcb + 2 * TX_D_SP + di + (tx_rel(s + 1, kf) * 9 + bk) * 2 + up;
    if (nd > 3)
      q.d[q.nd++] = dcb + 3 * TX_D_SP + di + (tx_rel(s + 1, kg) * 9 + bk) * 2 + up;
    th = s * 256 + 128;  rc = z->rcp[wd];
    q.x[q.xn] = kx < 0 ? 0 : tx_nr(kx - th, rc);
    q.x[q.xn + 1] = kf < 0 ? 0 : tx_nr(kf - th, rc);
    q.x[q.xn + 2] = kg < 0 ? 0 : tx_nr(kg - th, rc);
    q.x[q.xn + 3] = tx_nr(ku - th, rc);
    wx[0] = ws[0] + sb * 36;  wx[1] = ws[1] + sb;  wx[2] = ws[2] + sb;
    if (v.fm) q.wf = TX_W_SP3 + sb * TX_W_FM;
    if (UNLIKELY(kr >= 0))
      tx_ref(z, kr > th, TX_T_SP, rc0 + MIN(ABS(kr - th) >> 8, 3) * 4, g->b);
    bit = tx_code(z, &q, tc->p1, wx, v.nws,
                  a1k + (u32) tc->id * TX_AK,
                  v.a2 ? (a2k + (u32) tc->id * TX_AK) | 1 : 0,
                  dec ? 0 : k1 > s);
    if (bit) { lo = s + 1;  tc = tn + tc->r; } else { hi = s;  tc = tn + tc->l; }
    step++;
    if (lo < hi) tx_step(z, &x, bit);
  }
  k1 = lo;
  { int sb = (16 * k1 + k) / (2 * k);
    self(z, g, off, n1, k1, dep + 1, sb, par, -1, y, dec);
    self(z, g, off + n1, n2, k - k1, dep + 1, sb, par, k1, y, dec); }
}

#define TX_NODE(i, ...) \
  static void tx_node##i(tx_st * z, tx_pv * g, int off, int n, int k, int dep, \
                         int par, int gp, int sk_, int * y, int dec) { \
    static const tx_var v = __VA_ARGS__; \
    tx_node(z, g, off, n, k, dep, par, gp, sk_, y, dec, v, tx_node##i); \
  }
TX_NODE(0, TX_V0)
TX_NODE(1, TX_V1)
TX_NODE(2, TX_V2)
TX_NODE(3, TX_V3)
TX_NODE(4, TX_V4)

static const tx_nodef TX_NODES[TX_NVAR] = {
  tx_node0, tx_node1, tx_node2, tx_node3, tx_node4
};

static tx_st * tx_new(int var) {
  tx_st * z = xcalloc(1, sizeof *z);
  const tx_var * v = TX_VAR + CLAMP(var, 0, TX_NVAR - 1);
  int i, j;
  cm_prepare();
  z->tb = v->tb;  z->node = TX_NODES[v - TX_VAR];
  bm_alloc_huge(&z->map, ((sz) 1 << z->tb) * sizeof *z->t);
  z->t = (u32 *) (void *) z->map.p;
  Fi(TX_CMAX + 1,
    z->conf[i] = (i16) (MIN(i, TX_CONF) * 256 / TX_CONF);
    z->rec[i] = (u16) (TX_RECN / (2 * MIN(i, TX_NMAX) + 3)));
  Fi(4096, z->st[i] = cm_str16[i * 16 + 8]);
  Fi(TX_VK, z->rcp[i + 1] = (u16) (65535 / (i + 1)));
  for (i = 1; i < TX_RQ; i++)
    z->rq[i] = (((uint64_t) 1 << 32) + (uint64_t) i - 1) / (uint64_t) i;
  Fi(256, z->rt[i] = (i16) (TX_RT0 + TX_RT1 * TX_RTH / (TX_RTH + i)));
  Fi(TX_NW,
    Fj(TX_NH, z->w[i][2 + 2 * j] = TX_W_C;  z->w[i][3 + 2 * j] = TX_W_H);
    z->w[i][0] = TX_ONE;  z->w[i][1] = 0);
  Fi(TX_NA, Fj(TX_AN, z->ap[i][j] = cm_squash16[CLAMP(j * 128, 0, 4095)]));
  if (v->a2) memcpy(z->ap2, z->ap, sizeof z->ap);
  Fi(TX_X_N * 4, z->xw[i][0] = TX_X_W0;  z->xw[i][1] = TX_X_W1;
                 z->xw[i][2] = z->xw[i][3] = TX_X_W2);
  z->xb = -1;
  Fi(TX_T_N * TX_NH,
    int k;
    Fj(TX_HN, Fk(TX_HP, z->sm[i][j][k] = cm_squash16[k * 512 + 256])));
  Fi(TX_SG_W, z->sgw[i][0] = z->sgw[i][1] = TX_SG_W0;
              z->sgw[i][3] = z->sgw[i][4] = z->sgw[i][5] = TX_SG_W1);
  Fi(TX_SG_V, z->sgv[i][0] = z->sgv[i][1] = TX_SG_W0;
              z->sgv[i][3] = z->sgv[i][4] = z->sgv[i][5] = TX_SG_W1);
  z->h = xcalloc(1, sizeof *z->h);
  z->h->lastfs = -1;
  Fi(TX_PB, Fj(5, int k;  Fk(64, z->ths[i][j][k] = -1)));
  tx_tables(z);
  return z;
}

static void tx_pvq(tx_st * z, oprec * op, int b, int dec) {
  int y[TX_UN + 8];
  tx_pv g;
  tx_fr * f = TX_CUR(z), * p = TX_PRV(z, 1);
  int N = orec_pvqN, K = orec_pvqK, i, at;
  u16 * pf0, * pf1;
  g.b = b;  g.role = orec_pvqrole & 3;
  g.LM = orec_LM & 3;  f->LM = g.LM;
  g.W = tx_bandn(f, b);  g.base = MAX(orec_pvqoff, 0);  g.N = N;  g.K = K;
  g.B = orec_pB;
  at = (TX_EB[b] << g.LM) + g.base;
  g.at = at;  g.ok = g.base + N <= g.W && at + N <= TX_PBIN;
  if (!g.ok) { g.at = at = 0;  }
  g.prole = g.role ^ 1;  g.pavail = g.ok && f->hy[g.prole][b];
  g.hp = g.ok && p->LM == g.LM && p->trans == f->trans && p->hy[g.role][b];
  g.yp = g.hp ? p->y[g.role] + at : NULL;
  g.yx = g.pavail ? f->y[g.prole] + at : NULL;
  g.ag = g.dg = 0;  g.tr = f->trans & 1;  g.hf = g.ok;
  pf0 = z->pfl[0][g.role * 2 + g.tr] + at;
  pf1 = z->pfl[1][g.role * 2 + g.tr] + at;
  g.yr = z->r && g.ok && z->r->LM == g.LM && z->r->trans == f->trans &&
         z->r->hy[g.role][b] ? z->r->y[g.role] + at : NULL;
  g.pr[0] = 0;
  if (UNLIKELY(g.yr != NULL)) Fi(N, g.pr[i + 1] = g.pr[i] + (u32) ABS(g.yr[i]));
  g.pp[0] = g.px[0] = g.pf0[0] = g.pf1[0] = 0;
  if (g.hp) Fi(N, g.pp[i + 1] = g.pp[i] + (u32) ABS(g.yp[i]));
  if (g.pavail) Fi(N, g.px[i + 1] = g.px[i] + (u32) ABS(g.yx[i]));
  Fi(N, g.pf0[i + 1] = g.pf0[i] + pf0[i];  g.pf1[i + 1] = g.pf1[i] + pf1[i]);
  if (!g.pf1[N]) g.hf = 0;
  if (!dec) cw_dec(pvq_ut, N, K, (u32) op->v, y);
  z->node(z, &g, 0, N, K, 0, -1, -1, -1, y, dec);
  if (dec) op->v = (opus_int32) cw_enc(pvq_ut, N, K, y);
  if (!g.ok) return;
  if (g.pavail) {
    i16 * pc = z->spc[(g.role >> 1) * 2 + g.tr] + at;
    Fi(N,
      int v = y[i] * g.yx[i];
      v = CLAMP(v, -TX_SP_CL, TX_SP_CL) * TX_SP_SC;
      pc[i] = (i16) (pc[i] + ((v - pc[i]) >> TX_SP_SR)));
  }
  Fi(N,
    int m = MIN(ABS(y[i]), 127) << 8;
    pf0[i] = (u16) (pf0[i] + ((m - pf0[i]) >> TX_PF_R0));
    pf1[i] = (u16) (pf1[i] + ((m - pf1[i]) >> TX_PF_R1));
    f->y[g.role][at + i] = (signed char) CLAMP(y[i], -127, 127));
  f->hy[g.role][b] = 1;  f->kband[g.role][b] += K;
}

static void tx_gen_cx(tx_st * z, tx_cx * x, int site, int b, int c) {
  tx_fr * f = TX_CUR(z), * p = TX_PRV(z, 1);
  int pv, sh = z->sitehist[site & 127];
  switch (site) {
  case OREC_S_CELT_TF: pv = p->tfb[b] + 2 * p->tf[b];  break;
  case OREC_S_CELT_DYNALLOC: pv = p->dyn[b];  break;
  case OREC_S_CELT_SPREAD: pv = p->spread;  break;
  case OREC_S_CELT_TRIM: pv = p->trim;  break;
  case OREC_S_CELT_TRANSIENT: pv = p->trans + 2 * TX_PRV(z, 2)->trans;  break;
  case OREC_S_CELT_INTRA: pv = p->intra;  break;
  case OREC_S_CELT_INTENSITY: pv = p->inten;  break;
  case OREC_S_CELT_DUAL: pv = p->dual;  break;
  case OREC_S_CELT_PF_FLAG: pv = p->pf;  break;
  case OREC_S_CELT_PF_OCTAVE: pv = p->pfo;  break;
  case OREC_S_CELT_PF_PITCH: pv = p->pfp;  break;
  case OREC_S_CELT_PF_GAIN: pv = p->pfg;  break;
  case OREC_S_CELT_PF_TAPSET: pv = p->pft;  break;
  case OREC_S_CELT_SKIP: pv = p->cb * 4 + (b >= p->cb);  break;
  default: pv = z->lastsite[site & 127];  break;
  }
  x->nh = 8;
  x->key[0] = TK2(site, 1);
  x->key[1] = TK3(site, b, c);
  x->key[2] = TK4(site, b, pv, 2);
  x->key[3] = TK3(site, sh & 0xFF, 3);
  x->key[4] = TK5(site, b, orec_LM, f->trans, 4);
  x->key[5] = TK5(site, pv, sh & 0xF, b, 6);
  x->key[6] = TK2(site, 7);
  x->key[7] = TK2(site, 8);
  if (site == OREC_S_CELT_TF) {
    x->key[6] = TK5(site, b, z->h->tfcur, f->trans, 7);
    x->key[7] = TK5(site, b, tx_fq(f->en[0][b] - f->eo[0][b], 1 << TX_EQ, 4),
                    f->trans, 9);
  } else if (site == OREC_S_CELT_DYNALLOC) {
    int dyne;
    if (f->flen < OPA_DYNMIN(orec_LM & 3)) dyne = 10;
    else {
      if (f->dynfs != (int) orec_fstart) {
        i32 L[2][TX_PB];
        int i, j;
        Fj(2, Fi(TX_PB, L[j][i] = (i32) blr_fdiv(f->en[j][i], 1 << (TX_EQ - 8))));
        opa_dynest(L[0], L[1], f->C == 2 ? 2 : 1, orec_bstart, orec_bend,
                   orec_LM & 3, f->dest);
        f->dynfs = (int) orec_fstart;
      }
      dyne = f->dest[b] - 2 * f->dyn[b];
      dyne = CLAMP(dyne, -2, 6) + 3;
    }
    x->key[6] = TK5(site, b, f->dyn[b], p->dyn[b], 7);
    x->key[7] = TK5(site, dyne, f->trans, orec_LM, 11);
    x->key[5] = TK5(site, b, dyne, p->dyn[b], 12);
    x->key[3] = TK5(site, b, tx_fq(f->en[0][b] - (b ? f->en[0][b - 1] : 0),
                                   1 << TX_EQ, 4), f->dyn[b], 9);
  } else if (site == OREC_S_CELT_SKIP) {
    x->key[6] = TK4(site, b, f->nskip, 7);
    x->key[7] = TK5(site, b, p->cb, tx_lb(f->flen), 8);
  } else if (site == OREC_S_CELT_TRIM || site == OREC_S_CELT_SPREAD) {
    x->key[6] = TK5(site, p->trim, p->spread, f->trans, 7);
    x->key[7] = TK5(site, tx_fq(f->en[0][TX_PB - 1] - f->en[0][5], 2 << TX_EQ, 6),
                    f->trans, TX_PRV(z, 2)->trim, 8);
  } else if (site == OREC_S_CELT_INTENSITY || site == OREC_S_CELT_DUAL) {
    x->key[6] = TK5(site, p->inten, f->cb, p->dual, 7);
  }
}

static void tx_silk_cx(tx_st * z, tx_cx * x, int site, uint64_t tab) {
  int fr = orec_sfr & 3, sc = orec_sctx, pos = orec_spos & 31;
  int last = z->sklast[fr][site], h2 = z->skhist[fr][site] & 0xFF;
  int lay = orec_sinfo & 0x1FFF;
  uint64_t st = TK2(site, tab);
  x->nh = 8;
  x->key[0] = TK2(st, 1);
  x->key[1] = TK3(st, sc, 2);
  x->key[2] = TK4(st, last, fr, 3);
  x->key[3] = TK3(st, h2, 4);
  x->key[4] = TK5(st, sc, last, fr, 5);
  x->key[5] = TK5(st, pos, last, fr, 6);
  x->key[6] = TK4(st, lay, fr, 7);
  x->key[7] = TK4(st, sc, pos, 8);
}

static int tx_gb(int site, int b) {
  return site == OREC_S_CELT_TF || site == OREC_S_CELT_SKIP ||
         (site >= OREC_S_CELT_THETA && site <= OREC_S_CELT_SIDE_SIGN) ? b : 0;
}

static int tx_gen(tx_st * z, oprec * op, int b, int c, int dec) {
  int site = op->site & 127, v = dec ? 0 : op->v, w0, w1, bit, dep = 0, i;
  int rv = -1;
  u32 cum[66], n = 0, lo, hi;
  uint64_t tab = 0;
  tx_cx x;
  tx_in q;
  if (op->kind == OP_UINT && op->nsym > 1024) {
    u32 u = (u32) op->v;
    p_uniform(&u, op->nsym);
    return (int) u;
  }
  if (op->kind == OP_BITS && op->ftb > 8) {
    u32 u = dec ? 0 : (u32) op->v;
    p_raw(&u, (int) op->ftb);
    return (int) u;
  }
  if (op->kind == OP_BITS && !op->ftb) return 0;
  if (op->kind == OP_ICDF || op->kind == OP_ICDF16) {
    u32 prev = 1U << op->ftb;
    cum[0] = 0;
    for (;;) {
      u32 cur = op->kind == OP_ICDF ? ((const u8 *) op->pdf)[n]
                                    : ((const u16 *) op->pdf)[n];
      cum[n + 1] = cum[n] + (prev > cur ? prev - cur : 1);
      n++;  prev = cur;
      if (!cur || n >= 64) break;
    }
    if (site <= OREC_S_SILK_SIGN && op->kind == OP_ICDF) {
      const u8 * t = op->pdf;
      int k = 0;
      tab = 1;
      do tab = TK2(tab, t[k]); while (t[k++] && k < 64);
    }
  } else if (op->kind == OP_LOGP) n = 2;
  else if (op->kind == OP_UINT) n = op->nsym;
  else n = 1U << op->ftb;
  if (n < 2) return 0;
  FATAL_IF_HOT(!dec && (u32) v >= n)("opus: symbol %d of %lu", v,
                                     (unsigned long) n);
  if (tab) tx_silk_cx(z, &x, site, tab);
  else tx_gen_cx(z, &x, site, b, c);
  Fi(x.nh, x.key[i] = TK3(x.key[i], n, op->kind));
  tx_open(z, &x);
  memset(q.x, 0, sizeof q.x);  q.wf = -1;  q.ty = TX_T_GN;
  q.xn = 2 + 2 * x.nh;  q.ni = (q.xn + 0 + 7) & ~7;
  w0 = TX_W_GN0 + site;
  if (z->r && site >= OREC_S_CELT_SILENCE && site <= OREC_S_CELT_FINALISE)
    rv = site == OREC_S_CELT_DYNALLOC ? TX_CUR(z)->dyn[b] < z->r->dyn[b]
                                      : z->rh->gv[z->rj][site][tx_gb(site, b)];
  lo = 0;  hi = n - 1;
  while (lo < hi) {
    u32 s, p1;
    if (op->kind == OP_ICDF || op->kind == OP_ICDF16) {
      u32 tot = cum[hi + 1] - cum[lo], half = tot / 2, a = lo, e = hi - 1;
      while (a < e) {
        u32 m = (a + e) / 2;
        if (cum[m + 1] - cum[lo] >= half) e = m;  else a = m + 1;
      }
      s = a;
      p1 = tx_p16(tot - (cum[s + 1] - cum[lo]), tot);
    } else if (op->kind == OP_LOGP) {
      s = 0;  p1 = op->ftb < 16 ? 65536U >> op->ftb : 1;
    } else {
      s = lo + (hi - lo + 1) / 2 - 1;
      p1 = tx_p16(hi - s, hi - lo + 1);
    }
    w1 = TX_W_GN1 + ((site * 8 + MIN(dep, 7)) & 2047);
    tx_bind(&q, &x);
    if (rv >= 0)
      tx_ref(z, rv > (int) s, TX_T_GN, TX_X_C_GN + (site - OREC_S_CELT_SILENCE),
             b);
    bit = tx_code2(z, &q, p1, w0, w1, (u32) TK4(0x6E, site, x.node, dep),
                  dec ? 0 : (u32) v > s);
    if (bit) lo = s + 1;  else hi = s;
    dep++;
    if (lo < hi) tx_step(z, &x, bit);
  }
  return (int) lo;
}

static void tx_note(tx_st * z, int site, int v) {
  if (site <= OREC_S_SILK_SIGN) {
    int fr = orec_sfr & 3;
    z->sklast[fr][site] = v;
    z->skhist[fr][site] = (int) ((unsigned) z->skhist[fr][site] << 4 |
                                 (unsigned) (v & 15));
  }
  z->lastsite[site & 127] = v;
  z->sitehist[site & 127] = (int) ((unsigned) z->sitehist[site & 127] << 4 |
                                   (unsigned) (v & 15));
}

static void tx_put(tx_st * z, const oprec * op, int b, int c, int v) {
  tx_fr * f = TX_CUR(z);
  switch (op->site) {
  case OREC_S_CELT_COARSE: case OREC_S_CELT_COARSE_SMALL:
  case OREC_S_CELT_COARSE_BIT:
    if (op->kind == OP_ICDF) tx_cupd(z, b, c, (v >> 1) ^ -(v & 1));
    else if (op->kind == OP_LOGP) tx_cupd(z, b, c, -v);
    else tx_cupd(z, b, c, v);
    break;
  case OREC_S_CELT_FINE:
    if (op->kind != OP_BITS || op->ftb < 1 || op->ftb > 8) break;
    f->en[c][b] += (((2 * v + 1) << TX_EQ) >> (op->ftb + 1)) - (1 << (TX_EQ - 1));
    z->h->Eold[c][b] = f->en[c][b];
    if (f->C == 1) { f->en[1][b] = f->en[0][b];  z->h->Eold[1][b] = f->en[0][b]; }
    f->fv[c][b] = v;  f->fn[c][b] = (int) op->ftb;
    break;
  case OREC_S_CELT_FINALISE:
    if (op->kind != OP_BITS || op->ftb != 1) break;
    f->en[c][b] += (i32) blr_fdiv((2 * v - 1) * (1 << TX_EQ),
                                 (int64_t) 1 << ((orec_fq[b] & 15) + 2));
    z->h->Eold[c][b] = f->en[c][b];
    if (f->C == 1) { f->en[1][b] = f->en[0][b];  z->h->Eold[1][b] = f->en[0][b]; }
    f->fz[c][b] = 1 + v;
    break;
  case OREC_S_CELT_PF_FLAG: f->pf = v;  break;
  case OREC_S_CELT_PF_OCTAVE: f->pfo = v;  break;
  case OREC_S_CELT_PF_PITCH: f->pfp = v;  break;
  case OREC_S_CELT_PF_GAIN: f->pfg = v;  break;
  case OREC_S_CELT_PF_TAPSET: f->pft = v;  break;
  case OREC_S_CELT_TRANSIENT: f->trans = v;  break;
  case OREC_S_CELT_INTRA: f->intra = v;  f->LM = orec_LM & 3;  break;
  case OREC_S_CELT_TF:
    f->tfb[b] = v;  z->h->tfcur ^= v;  f->tf[b] = z->h->tfcur;  break;
  case OREC_S_CELT_SPREAD: f->spread = v;  break;
  case OREC_S_CELT_DYNALLOC: if (v) f->dyn[b]++;  break;
  case OREC_S_CELT_TRIM: f->trim = v;  break;
  case OREC_S_CELT_SKIP: f->nskip++;  f->cb = b + 1;  break;
  case OREC_S_CELT_INTENSITY: f->inten = v;  break;
  case OREC_S_CELT_DUAL: f->dual = v;  break;
  default: break;
  }
}

static int tx_pvq_ok(const oprec * op) {
  return orec_pvqN >= 1 && orec_pvqN <= TX_UN && orec_pvqK >= 1 &&
         orec_pvqK < TX_VK && op->kind == OP_UINT &&
         op->nsym == cw_V(pvq_ut, orec_pvqN, orec_pvqK);
}

static void tx_see(tx_st * z, const oprec * op) {
  int b = CLAMP(orec_band, 0, TX_PB - 1), c = orec_ch & 1, i;
  tx_fr * f;
  tx_frame(z);
  f = TX_CUR(z);  f->LM = orec_LM & 3;
  if (op->site == OREC_S_CELT_PVQ) {
    int y[TX_UN + 8], base = MAX(orec_pvqoff, 0), N = orec_pvqN;
    int role = orec_pvqrole & 3, at = (TX_EB[b] << f->LM) + base;
    if (tx_pvq_ok(op) && base + N <= tx_bandn(f, b) && at + N <= TX_PBIN) {
      cw_dec(pvq_ut, N, orec_pvqK, (u32) op->v, y);
      Fi(N, f->y[role][at + i] = (signed char) CLAMP(y[i], -127, 127));
      f->hy[role][b] = 1;  f->kband[role][b] += orec_pvqK;
    }
    orec_pvqK = 0;
    return;
  }
  if (op->site == OREC_S_CELT_THETA && op->kind == OP_THETA && op->nsym > 1) {
    int st = orec_thst & 1, qn = (int) op->nsym - 1;
    int hp = st ? 0 : tx_heap(orec_pdep, orec_pvqoff, tx_bandn(f, b));
    f->th[b][st ? 4 : orec_pvqrole & 3][hp] = (short) (1 + op->v * 16384 / qn);
  }
  tx_put(z, op, b, c, op->v);
  if (op->site < OREC_S_COUNT)
    z->h->gv[z->h->fi & 3][op->site][tx_gb(op->site, b)] = (short) op->v;
}

static void tx_op(tx_st * z, oprec * op, int dec) {
  int b = CLAMP(orec_band, 0, TX_PB - 1), c = orec_ch & 1, v = 0;
  if (UNLIKELY(z->sink)) { tx_see(z, op);  return; }
  tx_frame(z);
  switch (op->site) {
  case OREC_S_CELT_COARSE: case OREC_S_CELT_COARSE_SMALL:
  case OREC_S_CELT_COARSE_BIT:
    TX_CUR(z)->LM = orec_LM & 3;
    v = tx_coarse(z, op, b, c, dec);
    break;
  case OREC_S_CELT_FINE:
    if (op->kind != OP_BITS || op->ftb < 1 || op->ftb > 8)
      v = tx_gen(z, op, b, c, dec);
    else v = tx_fine(z, op, b, c, dec);
    break;
  case OREC_S_CELT_FINALISE:
    if (op->kind != OP_BITS || op->ftb != 1) v = tx_gen(z, op, b, c, dec);
    else v = tx_final(z, op, b, c, dec);
    break;
  case OREC_S_CELT_THETA:
    if (op->kind != OP_THETA) v = tx_gen(z, op, b, c, dec);
    else v = tx_theta(z, op, b, dec);
    break;
  case OREC_S_CELT_PVQ:
    if (tx_pvq_ok(op)) {
      tx_pvq(z, op, b, dec);
      orec_pvqK = 0;
      return;
    }
    v = tx_gen(z, op, b, c, dec);
    break;
  default:
    v = tx_gen(z, op, b, c, dec);
    break;
  }
  tx_put(z, op, b, c, v);
  tx_note(z, op->site, v);
  op->v = v;
}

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

#ifndef BLR_VBXC_H
#define BLR_VBXC_H

#include "coder/rc.h"
#include "coder/cm.h"
#include "vorbis/vb.h"
#include "vorbis/acm.h"
#include "sys/map.h"

#define XC_CH    8
#define XC_BIN   4096
#define XC_PAD   32
#define XC_LW    (XC_BIN + 2 * XC_PAD)
#define XC_Z0    (-192)
#define XC_NC    5
#define XC_LI    32
#define XC_NM    2
#define XC_APR   33
#define XC_AP0   2048
#define XC_AP1   4096
#define XC_SAP   1024
#define XC_SG2   1152
#define XC_SNC   15
#define XC_LSL   VBA_LSL
#define XC_NR    VBA_NR
#define XC_NF    7
#define XC_GLN   1408
#define XC_GFL   128
#define XC_GK    218
#define XC_NOGG  9
#define XC_LSLO  256
#define XC_LSWARM 48
#define XC_OC    12
#define XC_OV    8
#define XC_OSEL  1024
#define XC_NPART 1024
#define XC_PPAD  8
#define XC_LGN   4096
#define XC_LGMAX 4000
#define XC_NBK   64
#define XB_MAG   32
#define XK_ONE   4096
#define XL_N     128
#define XL_STEP  32
#define XL_ONE   16
#define XL_GAIN  2
#define XL_HALF  100
#define XR_RATE  18
#define XS_RATE  80
#define XO_RATE  32
#define XC_CLIM  250
#define XC_OLIM  127
#define XC_HR0   128
#define XC_NOHQ  12
#define XC_HQSEL 7
#define XK_HMAX  8192
#define XK_RINGL 21
#define XK_RINGB 22
#define XK_SG    64
#define XK_CG    8
#define XK_KR    8
#define XK_FKR   4
#define XK_FIN   64
#define XK_CRMAX 200000
#define XK_CRPK  2048
#define XK_CRSYM 128
#define XK_NONE  (-256)
#define XK_REBASE (1 << 30)

#define XF_Z     1
#define XF_NZ    2
#define XF_S     4
#define XF_NEG   8
#define XF_FIX   16
#define XP_END   32767
#define XP_YES   32766

#define XO_LS    0x01
#define XO_LSLO  0x02
#define XO_LSA   0x04
#define XO_FAST  0x08

#define XL_NS    4096
#define XL_ROWS  9216
#define XL_SNC   5
#define XL_SNF   10
#define XL_SROWS 1472
#define XL_ROW3  256
#define XL_TBL   16
#define XL_TBF   18
#define XL_OBL   14
#define XL_OBF   16
#define XL_SBF   14
#define XL_PAGE  262144
#define XL_SZK   6
#define XL_SSH   10
#define XL_ONC   8
#define XL_ONV   6
#define XL_OLH   512
#define XL_SLK   8

typedef struct {
  u32 id, nv, dim, mm, rs;
  u32 pw[25], roff[25];
  i16 * rec;
  uint64_t * cum;
  i16 * pri;
  int64_t del;
  uint64_t rdel;
  int ld;
} xbook;

typedef struct {
  u32 ncl, pv, nn;
  u32 pw[25];
  uint64_t * m[25];
  u16 * nc[25];
  i16 * pr[25];
} xres;

typedef struct {
  vb_res * r;
  vb_book * cb;
  u32 il, vch, np, pv, w;
  sz clo, ofo;
  u32 * cl, * off;
  u8 ch[VB_MAXCH];
} xsub;

typedef void xtree(void * ctx, const vb_res * r, vb_book * b, u32 pass, u32 g,
                   u32 il, const u8 * chs, u32 * sym, u32 n);

typedef struct {
  u32 * sym, * cl, * off;
  sz nsym, ncl, noff, used;
  xsub sub[VB_MAXSUB];
  u32 ns;
} xpkt;

typedef struct {
  int bf, book, pass, psz, posp, nzp, mxp, nch;
  const u8 * chs;
  const signed char * xr;
} xpart;

typedef struct {
  int valid, n, pn;
  u8 used[XC_CH];
  u8 flo[XC_CH][XC_BIN];
  i32 lr[XC_CH][XC_BIN];
} xfr;

typedef struct { u32 off;  u16 n, np;  u8 kind, nch; } xkept;

typedef struct { u32 sh, ag, nz; } xsgn;

typedef struct {
  i16 * cu, * sc;
  i32 * acc;
  i8 * q8;
  const i16 * co, * so, * fx, * rm, * pq;
  const u8 * flo;
  const i8 * kb;
  const i32 * xa, * pc, * po, * ao;
  const i16 * pl, * plo, * ps, * pso, * s1, * s2, * gl;
  const u8 * gg;
  int c, kz, ot, oj;
  u32 cb, base, sh, ag, nz;
} xrow;

typedef struct {
  u32 ent, nv, ms[XB_MAG], mn[XB_MAG];
  const u8 * len, * ref;
  uint64_t rem;
} xlens;

typedef struct vbx vbx;

typedef struct {
  const i16 * pr;
  u32 h[XL_ONC], r0, r1, ra;
  int v[XL_ONV], node;
} xask;

typedef struct { int n, d[XK_KR], at[XK_KR]; } xhits;

typedef struct { int lo, hi, kind;  u8 * fc, * cc;  u16 * id; } xpast;

typedef struct vbx_lkern {
  void (*part)(vbx * m, const vb_book * b, xpart * g, u32 * sym, u32 cnt,
               u32 p0, u32 step, u32 adv);
  u32 (*sym)(vbx * m, u32 val, u32 n, const xask * a);
  int (*flag)(vbx * m, int bit, u32 node, const xask * a);
  void (*find)(vbx * m, const xpast * s, int both, int first, int K,
               xhits * h);
  void (*past)(const i16 * sc, const u8 * flo, i16 * fa, i16 * fx, int n);
  int (*like)(const i8 * a, const i8 * b, int n);
  u32 (*mass)(const i32 * a, int n);
} vbx_lkern;

extern const i16 vbx_wr[2][42][48], vbx_w3[32][48], vbx_ws[2][22][32],
                 vbx_wo[128][16];

extern const vbx_lkern vbx_lkern_scalar;
#if defined(HAVE_SSE2)
extern const vbx_lkern vbx_lkern_sse2;
#endif
#if defined(HAVE_AVX2)
extern const vbx_lkern vbx_lkern_avx2;
#endif

struct vbx {
  rc_enc * e;  rc_dec * d;
  xtree * tree;
  void * tz;
  u16 wn[XL_ROWS], wsn[XL_SROWS], rr[XL_N], rs[XL_N];
  const vbx_lkern * lk;
  xsgn sr[XC_CH], sn[XC_CH];
  int fast, kxn, chi, lfb, full, have, zf;
  i16 * wx;
  i8 kx[XC_CH][XC_LW];
  i16 nul[XC_LW];
  blr_map mem, mem2;
  void (*get)(blr_map * p, sz n);
  u32 rsz;
  int szk;
  int opt, bf, nch, n, pcok, hr;
  u8 * ring, * sig;
  xkept * hp;
  u8 ksg[2 * XK_SG];
  u8 kcs[16];
  xpast kp[2];
  u16 * lf;
  xask qa;
  u32 head;
  int nh, hlo, credit, rlast, cand, kind, any, rmw;
  int kn, kcur, kref[XK_KR], kh[XK_KR], kbn[XK_KR];
  int fkn, fnp[XK_FKR], chit[XC_CH], fhit;
  const u8 * fkc[XK_FKR], * rfin;
  const i8 * kb[XK_KR];
  i8 q8[XC_CH][XC_LW];
  u8 fin[XC_CH][XK_FIN];
  u32 nbk;
  sz tbl;
  xpkt p;
  u32 * t[XC_NC + 1], * sg[XL_SNF], * ot[XL_ONC];
  int ts, gs, os;
  i16 * w3;
  u16 w3n[XL_ROW3];
  i16 * w;
  u16 * ap[2];
  i16 * ws;
  i16 * ow;
  u16 * oa, * sa;
  int wr[XC_CH];
  int role[XC_CH], partner[XC_CH], oc[XC_CH];
  i32 acc[XC_CH][XC_LW];
  i16 (*cu)[XC_LW], (*pq[2])[XC_LW], cub[3][XC_CH][XC_LW];
  int cuw[3][XC_CH], cui, pqi[2];
  i16 sc[XC_CH][XC_LW], rm[XC_CH][XC_LW];
  i16 pl[XC_CH][XC_LW], ps[XC_CH][XC_LW];
  i16 fa[2][XC_CH][XC_LW], fx[2][XC_CH][XC_LW];
  i16 s1[2][XC_CH][XC_LW], s2[2][XC_CH][XC_LW];
  i32 pc[XC_CH][XC_BIN];
  i16 el[2][XC_CH][XC_BIN];
  int lsn, lsw[2], lsk[2], lsa, tq;
  xfr f[XC_NF];
  u32 hl[64][2], hh[4];
  int hx[XC_CH];
  u8 xs[XC_CH][XC_CH];
  signed char xref[XC_CH];
  int ci, pi[2], p2[2], p3[2];
  vba_lsq * ls[2][XC_CH];
  i32 * rg;
  int64_t ga, gc;
  i32 pu[XC_CH][XC_BIN];
  i16 gl[XC_CH][XC_BIN];
  u8 gg[XC_CH][XC_BIN];
  int64_t tn[2][XC_CH][XC_BIN], td[2][XC_CH][XC_BIN];
  u8 used[XC_CH], pused[2][XC_CH];
  int fno[XC_CH], pfno[2][XC_CH];
  short fy[XC_CH][VB_MAXPOST], fraw[XC_CH][VB_MAXPOST];
  short pfy[2][XC_CH][VB_MAXPOST], praw[2][XC_CH][VB_MAXPOST];
  short p2fy[2][XC_CH][VB_MAXPOST];
  u8 p2used[2][XC_CH];
  int p2fno[2][XC_CH];
  u16 fcl[XC_CH][VB_MAXPART], pfcl[2][XC_CH][VB_MAXPART],
      p2fcl[2][XC_CH][VB_MAXPART];
  u8 uh[XC_CH];
  u8 rcl[XC_CH][XC_NPART + 2 * XC_PPAD], prcl[2][XC_CH][XC_NPART + 2 * XC_PPAD];
  u32 pe[2][XC_CH][XC_NPART];
  xrow rw[VB_MAXCH];
};

extern i16 vbx_lg[XC_LGN];
extern u32 vbx_rec[256];
extern u32 vbx_iv[XC_GLN];
extern i16 vbx_st[4096];
extern u16 vbx_cf[256];
extern i16 vbx_ol[2 * XL_OLH];

#define XC_SQ(s) ((int) cm_squash16[(s) + 2048])
#define XC_LV(x) ((u32) ((x) - XC_Z0) >> 5)
#define XC_FLV(x) ((x) * 93 >> 4)
#define XK_LV(x) ((u32) ((x) - XK_NONE) >> 5)

static INLINE u32 vbx_h2(u32 a, u32 b) {
  const uint64_t h = ((uint64_t) a << 32 | b) * 0xD1342543DE82EF95u;
  return (u32) (h >> 32 ^ h >> 11);
}

static INLINE u32 vbx_mx(u32 x) {
  x = (x + 0x5851F42Du) * 0xDA942042u + (x >> 3);
  return x ^ x >> 14;
}

static INLINE int vbx_lvl(int64_t a) {
  uint64_t x = (uint64_t) ABS(a) >> 8;
  return vbx_lg[MIN(x, XC_LGMAX)];
}

static INLINE int vbx_z(int64_t num, int64_t iv) {
  int64_t z = ((num * iv) >> 16) * XC_GK >> 16;
  return (int) CLAMP(z, -2047, 2047);
}

static INLINE int vbx_apm(const u16 * t, int s, u32 cx, u32 * idx) {
  const int x = s + 2048, f = x & 127;
  const u16 * p = t + cx * XC_APR + (x >> 7);
  *idx = (u32) (p - t) + (f >= 64);
  return (p[0] * (128 - f) + p[1] * f) >> 7;
}

static INLINE void vbx_apu(u16 * t, u32 i, int tgt) {
  t[i] = (u16) (t[i] + ((tgt - (int) t[i]) >> 6));
}

vbx * vbx_new(int opt, sz len);
void vbx_free(vbx * m);
int vbx_tonal(const vbx * m);
void vbx_bind(vbx * m, rc_enc * e, rc_dec * d);
void vbx_link(vbx * m);
void vbx_book_free(void * p);
void vbx_res_free(void * p);
xpkt * vbx_pkt(vbx * m);

void vbx_frame(vbx * m, int bf, u32 n, u32 nch);
void vbx_couple(vbx * m, u32 mag, u32 ang);
int vbx_floor(vbx * m, const vb_setup * s, u32 k, u32 fno, const vb_floor * f,
              u32 * y, u32 * classes, int u);
void vbx_ready(vbx * m);
void vbx_near(vbx * m, const xsub * subs, u32 ns);
void vbx_classes(vbx * m, xsub * q);
void vbx_used(vbx * m, u32 k, u32 fno, int u, int level);
void vbx_hook(vbx * m, xtree * fn, void * ctx);
void vbx_note(vbx * m, const vb_book * b, u32 ch, u32 c, i32 d);
void vbx_values(vbx * m, const vb_setup * s, xsub * subs, u32 ns, u32 * sym);
void vbx_frame_end(vbx * m);

u32 vbx_field(vbx * m, int k, u32 r);
u32 vbx_tbits(vbx * m, int slot, int dep, u32 v);
void vbx_lens(xlens * q, u32 ent, u32 nv, const u8 * len, const u8 * ref);
u32 vbx_len(vbx * m, xlens * q, u32 i, int sparse, u32 v);

void vbx_prepare(void);

#endif

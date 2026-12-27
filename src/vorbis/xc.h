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
#define XC_NI    40
#define XC_NM    2
#define XC_NS    3
#define XC_TB    14
#define XC_NSEL  8192
#define XC_APR   33
#define XC_AP0   2048
#define XC_AP1   16384
#define XC_SGB   14
#define XC_SGN   2048
#define XC_SAP   1024
#define XC_SG2   1152
#define XC_SNI   40
#define XC_SNC   15
#define XC_SNL   8
#define XC_SN0   (XC_SNC + 1)
#define XC_SDL   4
#define XC_LSL   VBA_LSL
#define XC_NR    VBA_NR
#define XC_NF    7
#define XC_GLN   1408
#define XC_GFL   128
#define XC_GK    218
#define XC_NOGG  9
#define XC_LSLO  256
#define XC_LSWARM 48
#define XC_SBK   30
#define XC_OC    12
#define XC_ON    24
#define XC_OV    8
#define XC_OB    16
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
#define XO_RATE  40
#define XC_CLIM  250
#define XC_OLIM  127
#define XC_SLIM  255
#define XC_HR0   128
#define XC_NOHQ  12
#define XC_HQSEL 7
#define XK_HMAX  8192
#define XK_RINGB 22
#define XK_RING  ((u32) 1 << XK_RINGB)
#define XK_SG    64
#define XK_CG    8
#define XK_BOUND 0x8000
#define XK_KR    8
#define XK_FKR   4
#define XK_FIN   64
#define XK_CRMAX (1 << 18)
#define XK_CRPK  1024
#define XK_CRSYM 256
#define XK_NONE  (-256)
#define XK_REBASE (1 << 30)

#define XF_Z     1
#define XF_NZ    2
#define XF_S     4
#define XF_NEG   8
#define XF_FIX   16
#define XP_END   32767
#define XP_YES   32766

#define XO_KNN   0x01
#define XO_LS    0x02
#define XO_LSLO  0x04
#define XO_LEAN  0x08
#define XO_LSA   0x10

typedef struct {
  u32 id, nv, dim, mm, rs;
  u32 pw[25], roff[25];
  i16 * rec;
  uint64_t * cum;
  int64_t del;
  uint64_t rdel;
  int ld;
} xbook;

typedef struct {
  u32 ncl, pv, nn;
  u32 pw[25];
  uint64_t * m[25];
  u16 * nc[25];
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
  int valid, n;
  u8 used[XC_CH];
  u8 flo[XC_CH][XC_BIN];
  i32 lr[XC_CH][XC_BIN];
} xfr;

typedef struct { u32 off;  u16 n, np;  u8 kind, nch; } xkept;

typedef struct {
  u32 ent, nv, ms[XB_MAG], mn[XB_MAG];
  const u8 * len, * ref;
  uint64_t rem;
} xlens;

typedef struct vbx vbx;

typedef struct vbx_kern {
  void (*part)(vbx * m, const vb_book * b, xpart * g, u32 * sym, u32 cnt,
               u32 p0, u32 step, u32 adv);
  int (*obit)(vbx * m, int bit, u32 node, int prior, int s1, int s2, int s3);
  int (*find)(vbx * m, const u8 * sg, const u8 * sc, int prefer, int K,
              int * ref, int * sco);
} vbx_kern;

extern const vbx_kern vbx_kern_scalar;
#if defined(HAVE_SSE2)
extern const vbx_kern vbx_kern_sse2;
#endif
#if defined(HAVE_AVX2)
extern const vbx_kern vbx_kern_avx2;
#endif

struct vbx {
  rc_enc * e;  rc_dec * d;
  xtree * tree;
  void * tz;
  u16 wn[XC_NM * XC_NSEL], wsn[XC_SGN], rr[XL_N], rs[XL_N];
  const vbx_kern * k;
  blr_map mem;
  int opt, bf, nch, n, pcok, hr;
  u8 * ring, * sig, * sic;
  u16 * hd, * cg, * cgc;
  xkept * hp;
  u8 ksg[2 * XK_SG];
  u16 kcg[2 * XK_CG];
  u32 head;
  int nh, hlo, fstop, credit, rlast, cand, kind, any, rmw;
  int kn, kcur, kref[XK_KR], kh[XK_KR], kbn[XK_KR];
  int fkn, fnp[XK_FKR], chit[XC_CH], fhit;
  const u8 * fkc[XK_FKR], * rfin;
  const i8 * kb[XK_KR];
  i8 q8[XC_CH][XC_LW];
  u8 fin[XC_CH][XK_FIN];
  u32 nbk;
  sz tbl;
  xpkt p;
  u32 * t;
  i16 * w;
  i32 wf[4][XC_NM + 1];
  u16 * ap[3];
  u32 * sg;
  i16 * ws;
  u32 * ot;
  i16 * ow;
  u16 * oa, * sa;
  u32 ocx[XC_OC];
  int onc, opv[XC_OV];
  i16 onum[XC_OV];
  int wr[XC_CH];
  int role[XC_CH], partner[XC_CH], oc[XC_CH];
  i32 acc[XC_CH][XC_LW];
  i16 cu[XC_CH][XC_LW], sc[XC_CH][XC_LW], rm[XC_CH][XC_LW];
  i16 pl[XC_CH][XC_LW], ps[XC_CH][XC_LW];
  i16 pq[2][XC_CH][XC_LW], fa[2][XC_CH][XC_LW], fx[2][XC_CH][XC_LW];
  i16 s1[2][XC_CH][XC_LW], s2[2][XC_CH][XC_LW];
  i32 pc[XC_CH][XC_BIN];
  i16 el[2][XC_CH][XC_BIN];
  int lsn, lsw[2], lsk[2], snc, lsa, tq, tfr, ttn, lsp, giv;
  xfr f[XC_NF];
  u32 hl[64][2], hh[4];
  int hs[3], hx[XC_CH];
  u8 xs[XC_CH][XC_CH];
  signed char xref[XC_CH];
  int ci, pi[2], p2[2], p3[2];
  vba_lsq * ls[2][XC_CH];
  i32 * rg;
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
};

extern i16 vbx_lg[XC_LGN];
extern u32 vbx_rec[256];
extern u32 vbx_iv[XC_GLN];

#define XC_SQ(s) ((int) cm_squash16[(s) + 2048])
#define XC_LV(x) ((u32) ((x) - XC_Z0) >> 5)
#define XC_FLV(x) ((x) * 93 >> 4)
#define XK_LV(x) ((u32) ((x) - XK_NONE) >> 5)

static INLINE int vbx_code(vbx * m, int bit, u32 p) {
  if (m->e) rc_enc_bit_raw(m->e, 65536 - p, bit);
  else bit = rc_dec_bit_raw(m->d, 65536 - p);
  return bit;
}

static INLINE u32 vbx_h2(u32 a, u32 b) {
  u32 h = (a ^ b * 0x9E3779B1u) * 0x85EBCA6Bu;
  h ^= h >> 15;
  return h * 0xC2B2AE3Du;
}

static INLINE u32 vbx_h3(u32 a, u32 b, u32 c) {
  u32 h = a * 2654435761u + b * 2246822519u + c * 3266489917u;
  h ^= h >> 15;  h *= 668265263u;  h ^= h >> 13;  h *= 2246822519u;
  return h ^ h >> 16;
}

static INLINE int vbx_lvl(int64_t a) {
  uint64_t x = (uint64_t) ABS(a) >> 8;
  return vbx_lg[MIN(x, XC_LGMAX)];
}

static INLINE int vbx_z(int64_t num, int64_t iv) {
  int64_t z = ((num * iv) >> 16) * XC_GK >> 16;
  return (int) CLAMP(z, -2047, 2047);
}

static INLINE u32 vbx_upc(u32 v, u32 tgt, u32 p0, u32 lim) {
  u32 n = v & 65535;
  if (!n) v = p0 << 16;
  return v + ((tgt - (v >> 16)) * vbx_rec[n] & 0xFFFF0000u) + (n < lim);
}

static INLINE void vbx_coarse(const u8 * s, u16 * g) {
  int i, j;
  Fi(XK_CG,
    u32 t = 0;
    Fj(XK_SG / XK_CG, t += s[i * (XK_SG / XK_CG) + j]);
    g[i] = (u16) t);
}

static INLINE int vbx_apm(const u16 * t, int s, u32 cx, u32 * idx) {
  u32 x = (u32) (s + 2048), lo = x >> 7, w = x & 127, i = cx * XC_APR + lo;
  *idx = i + (w >> 6);
  return (int) t[i] + (((int) t[i + 1] - (int) t[i]) * (int) w >> 7);
}

static INLINE void vbx_apu(u16 * t, u32 i, int tgt) {
  t[i] = (u16) (t[i] + ((tgt - (int) t[i]) >> 6));
}

vbx * vbx_new(int opt);
void vbx_free(vbx * m);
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
int vbx_tonal(const vbx * m);

u32 vbx_field(vbx * m, int k, u32 r);
u32 vbx_tbits(vbx * m, int slot, int dep, u32 v);
void vbx_lens(xlens * q, u32 ent, u32 nv, const u8 * len, const u8 * ref);
u32 vbx_len(vbx * m, xlens * q, u32 i, int sparse, u32 v);

void vbx_prepare(void);

#endif

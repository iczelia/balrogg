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
#include "sys/cpu.h"

#define TBUDGET  ((sz) 32 << 20)
#define ZN_LO    1
#define ZN_HI    65535
#define XE_MAX   65536
#define XO_N0    256
#define XX_MIN   64
#define XX_TOT   8
#define XH_S1    768
#define XH_S2    992
#define XH_S3    768
#define XH_FIELD 0x5000000
#define XH_TREE  0x5100000
#define XH_SLOT  100
#define XH_MANT  64
#define XB_ALL   ((uint64_t) 1 << 32)
#define XB_ONE   33
#define XB_DIG   24
#define XT_ONE   256
#define XT_ON    248
#define XT_OFF   320
#define XT_WARM  8
#define XG_ON    36
#define XG_OFF   31
#define XG_LEN   32
#define XC_GL0   512
#define XC_ELS   2
#define XC_TTS   2
#define T_HLEN   1
#define T_HUSE   2
#define T_USED   3
#define T_Y01    4
#define T_FCLS   6
#define T_FVAL   7
#define S_CLASS  256
#define S_CLMAX  383
#define XK_SLACK 64
#define XK_CLS   6
#define XK_HFAR  50
#define XK_HNEAR 2
#define XK_HR_LO 40
#define XK_HR_MID 128
#define XK_HR_HI 230
#define XK_SWAP  32
#define XK_MEAN  32
#define XK_BLK   32

i16 vbx_lg[XC_LGN];
u32 vbx_rec[256];
u32 vbx_iv[XC_GLN];
i16 vbx_st[4096];
u16 vbx_cf[256];
i16 vbx_ol[2 * XL_OLH];
static int vbx_done;

static int lg64(u32 v) {
  u32 l = blr_ilog(v) - 1;
  uint64_t x = (uint64_t) v << (31 - l);
  int r = (int) l, i;
  Fi(8, x = x * x >> 31;  r *= 2;  if (x >> 32) { x >>= 1;  r++; });
  return (r + 2) >> 2;
}

void vbx_prepare(void) {
  int i;
  if (vbx_done) return;
  cm_prepare();
  Fi(XC_LGN, vbx_lg[i] = (i16) lg64((u32) i + 1));
  Fi(256, vbx_rec[i] = 131072u / (2 * (u32) i + 3));
  Fi(2 * XL_OLH,
    const int d = 2 * (i - XL_OLH) + 1, a = ABS(d),
              l = MIN(XO_N0 + 2 * vbx_lg[a], 2047);
    vbx_ol[i] = (i16) (d < 0 ? -l : l));
  Fi(256, vbx_cf[i] = (u16) (MIN(i, 3) * 256 / 3));
  Fi(4096, vbx_st[i] = cm_str16[i * 16 + 8]);
  { uint64_t q = (uint64_t) 1 << 31;
    Fi(6, q = blr_isqrt64(q << 32));
    vbx_iv[0] = (u32) 1 << 24;
    for (i = 1; i < XC_GLN; i++)
      vbx_iv[i] = (u32) ((vbx_iv[i - 1] * q + ((uint64_t) 1 << 31)) >> 32); }
  vbx_done = 1;
}

static int xl_lv(uint64_t x) {
  int l;
  if (x < XC_LGN) return vbx_lg[x ? x - 1 : 0];
  l = (int) blr_ilog64(x) - 12;
  return 64 * l + vbx_lg[(x >> l) - 1];
}

static void aprows(u16 * t, sz rows) {
  u16 row[XC_APR];
  sz i;
  Fi(XC_APR, row[i] = cm_squash16[MIN(i * 128, 4095)]);
  Fi(rows, memcpy(t + i * XC_APR, row, sizeof row));
}

#define M_PAD(n) (((sz) (n) + 63) & ~(sz) 63)
#define M_LN(b) ((sz) 1 << (b) << 2)
#define M_W    M_PAD((sz) XL_ROWS * XC_LI * sizeof (i16))
#define M_WX   M_PAD((sz) XL_ROWS * 16 * sizeof (i16))
#define M_W3   M_PAD((sz) XL_ROW3 * 48 * sizeof (i16))
#define M_AP0  M_PAD((sz) XC_AP0 * XC_APR * sizeof (u16))
#define M_AP1  M_PAD((sz) XC_AP1 * XC_APR * sizeof (u16))
#define M_WS   M_PAD((sz) XL_SROWS * 32 * sizeof (i16))
#define M_SA   M_PAD((sz) XC_SAP * XC_APR * sizeof (u16))
#define M_OW   M_PAD((sz) 2 * XC_OSEL * 16 * sizeof (i16))
#define M_OA   M_PAD((sz) XC_OSEL * XC_APR * sizeof (u16))
#define M_SIG  M_PAD((sz) XK_HMAX * 2 * XK_SG)
#define M_HP   M_PAD((sz) XK_HMAX * sizeof (xkept))
#define M_FC   M_PAD((sz) XK_HMAX * 8)
#define M_ID   M_PAD((sz) XK_HMAX * sizeof (u16))
#define M_ALL  (M_W + M_AP0 + M_WS + M_OW + M_OA + M_SIG + M_HP + \
                4 * M_FC + 3 * M_ID)
#define M_FULL (M_WX + M_W3 + M_AP1 + M_SA)

static int xl_r(sz i) {
  const int k = (int) (i % XL_NS);
  if (i >= 2 * XL_NS) return 40 + ((i & 256) != 0);
  if (i >= XL_NS) return 24 + (k >> 10 & 1) * 8 + (k >> 7 & 7);
  return k & 1024 ? 8 + (k >> 11) * 8 + MIN((k & 31) >> 1, 7)
                  : (k >> 11) * 4 + ((k & 63) >> 4);
}

static int xl_s(sz i) {
  return (int) (i < XC_SG2 ? i % 192 / 16 : 12 + MIN((i - XC_SG2) / 32, 9));
}

static void xl_start(vbx * m) {
  const int f = !m->fast;
  sz i;
  Fi(2 * XC_OSEL, memcpy(m->ow + i * 16, vbx_wo[i / 16], sizeof *vbx_wo));
  Fi(XL_ROWS, memcpy(m->w + i * XC_LI, vbx_wr[f][xl_r(i)], XC_LI * sizeof (i16)));
  Fi(XL_SROWS, memcpy(m->ws + i * 32, vbx_ws[f][xl_s(i)], sizeof **vbx_ws));
}

static void * carve(u8 ** p, sz n) {
  void * q = *p;
  *p += n;
  return q;
}

static void xl_wide(vbx * m) {
  const int tb = 36 - m->ts, gb = 32 - m->gs;
  u8 * p;
  sz i;
  if (m->mem2.p) return;
  m->get(&m->mem2, M_LN(tb) + (XL_SNF - XL_SNC) * M_LN(gb) + M_FULL);
  p = m->mem2.p;
  m->t[XC_NC] = carve(&p, M_LN(tb));
  for (i = XL_SNC; i < XL_SNF; i++) m->sg[i] = carve(&p, M_LN(gb));
  m->wx = carve(&p, M_WX);  m->w3 = carve(&p, M_W3);
  m->ap[1] = carve(&p, M_AP1);  m->sa = carve(&p, M_SA);
  Fi(XL_ROWS,
    memcpy(m->wx + i * 16, vbx_wr[1][xl_r(i)] + XC_LI, 16 * sizeof (i16)));
  Fi(XL_ROW3,
    memcpy(m->w3 + i * 48, vbx_w3[(i & ~(sz) 63) / 8 + (i & 31) / 4],
           sizeof *vbx_w3));
  aprows(m->ap[1], XC_AP1);  aprows(m->sa, XC_SAP);
  memset(m->el, 0xFF, sizeof m->el);
}

static void xl_open(vbx * m) {
  const int k = m->szk, tb = MIN(12 + k, m->fast ? XL_TBL : XL_TBF),
            gb = MIN(9 + k, XL_SBF),
            ob = CLAMP(11 + k, 12, m->fast ? XL_OBL : XL_OBF);
  u8 * p;
  sz i;
  m->ts = 36 - tb;  m->gs = 32 - gb;  m->os = 36 - ob;
  m->get(&m->mem, XC_NC * M_LN(tb) + XL_SNC * M_LN(gb) + XL_ONC * M_LN(ob) +
                  M_PAD(m->rsz + XK_SLACK) + M_ALL);
  p = m->mem.p;
  Fi(XC_NC, m->t[i] = carve(&p, M_LN(tb)));
  Fi(XL_ONC, m->ot[i] = carve(&p, M_LN(ob)));
  Fi(XL_SNC, m->sg[i] = carve(&p, M_LN(gb)));
  m->w = carve(&p, M_W);  m->ap[0] = carve(&p, M_AP0);
  m->ws = carve(&p, M_WS);  m->ow = carve(&p, M_OW);
  m->oa = carve(&p, M_OA);  m->hp = carve(&p, M_HP);
  m->lf = carve(&p, M_ID);
  Fi(2,
    m->kp[i].fc = carve(&p, M_FC);  m->kp[i].cc = carve(&p, M_FC);
    m->kp[i].id = carve(&p, M_ID));
  m->sig = carve(&p, M_SIG);  m->ring = carve(&p, M_PAD(m->rsz + XK_SLACK));
  xl_start(m);
  aprows(m->ap[0], XC_AP0);  aprows(m->oa, XC_OSEL);
  m->full = !m->fast;
  if (m->full) xl_wide(m);
}

vbx * vbx_new(int opt, sz len) {
  vbx * m = xcalloc(1, sizeof *m);
  sz i, j;
  vbx_prepare();
  m->opt = opt;  m->fast = (opt & XO_FAST) != 0;
  m->szk = len ? CLAMP((int) blr_ilog64(len) - 12, 0, XL_SZK) : XL_SZK;
  m->get = m->fast || (len && len < XL_PAGE) ? bm_alloc : bm_alloc_huge;
  m->rsz = (u32) 1 << (m->fast ? XK_RINGL : XK_RINGB);
  Fi(XL_N,
    const int g = XL_ONE + XL_ONE * XL_GAIN * XL_HALF /
                           (XL_HALF + (int) i * XL_STEP);
    m->rr[i] = (u16) (XR_RATE * g / XL_ONE);
    m->rs[i] = (u16) (XS_RATE * g / XL_ONE));
  m->lsn = opt & XO_LS ? XC_BIN : opt & (XO_LSLO | XO_LSA) ? XC_LSLO : 0;
  m->lsa = !(opt & XO_LSA);  m->tq = XT_ONE * 16;
  if (m->lsn) m->rg = xcalloc((sz) XC_CH * m->lsn * XC_NR, sizeof *m->rg);
  m->lk = &vbx_lkern_scalar;
#if defined(HAVE_SSE2)
  if (blr_cpu_sse2()) m->lk = &vbx_lkern_sse2;
#endif
#if defined(HAVE_AVX2)
  if (blr_cpu_avx2()) m->lk = &vbx_lkern_avx2;
#endif
  Fi(3, Fj(XC_CH, m->cuw[i][j] = XC_LW));
  m->cu = m->cub[0];  m->pq[0] = m->cub[1];  m->pq[1] = m->cub[2];
  m->pqi[0] = 1;  m->pqi[1] = 2;
  m->ci = 6;  m->pi[0] = 0;  m->pi[1] = 1;  m->p2[0] = 2;  m->p2[1] = 3;
  m->p3[0] = 4;  m->p3[1] = 5;
  m->hr = XC_HR0;  m->rlast = -1;
  memset(m->xref, -1, sizeof m->xref);
  return m;
}

int vbx_tonal(const vbx * m) { return m->gc * 100 > m->ga * XG_ON; }

void vbx_free(vbx * m) {
  int i;
  if (!m) return;
  bm_free(&m->mem);  bm_free(&m->mem2);
  Fi(XC_CH, xfree(m->ls[0][i]);  xfree(m->ls[1][i]));
  xfree(m->rg);
  xfree(m->p.sym);  xfree(m->p.cl);  xfree(m->p.off);
  xfree(m);
}

void vbx_bind(vbx * m, rc_enc * e, rc_dec * d) {
  m->e = e;  m->d = d;
  if (m->mem.p) return;
  if (e) rc_enc_bits(e, (uint64_t) m->szk, 3);
  else m->szk = (int) rc_dec_bits(d, 3);
  FATAL_UNLESS(m->szk <= XL_SZK, "vorbis: invalid model size");
  xl_open(m);
}

void vbx_hook(vbx * m, xtree * fn, void * ctx) { m->tree = fn;  m->tz = ctx; }

void vbx_link(vbx * m) {
  int i;
  Fi(XC_NF, m->f[i].valid = 0);
  memset(m->pused, 0, sizeof m->pused);
}

xpkt * vbx_pkt(vbx * m) { return &m->p; }

static u16 pclamp(u32 p) { return (u16) CLAMP(p, 2, 65534); }

static void mkrec(i16 * r, const uint64_t * w, const int * dd, u32 nv,
                  u32 mm) {
  uint64_t ms[3] = { 0, 0, 0 };
  u32 i, j, k;
  int f, fix, val = 0;
  Fi(nv, ms[dd[i] < 0 ? 0 : dd[i] > 0 ? 2 : 1] += w[i]);
  f = (ms[1] && (ms[0] || ms[2]) ? XF_Z : 0) | (!ms[1] ? XF_NZ : 0) |
      (ms[0] && ms[2] ? XF_S : 0) | (ms[0] ? XF_NEG : 0);
  r[1] = cm_str16[pclamp(vb_pfrac(ms[0] + ms[2], ms[1]))];
  r[2] = cm_str16[pclamp(vb_pfrac(ms[0], ms[2]))];
  Fk(2,
    for (j = 1; j <= mm; j++) {
      uint64_t ge = 0, gt = 0;
      Fi(nv,
        if ((k ? dd[i] < 0 : dd[i] > 0) && w[i]) {
          if ((u32) ABS(dd[i]) >= j) ge += w[i];
          if ((u32) ABS(dd[i]) > j) gt += w[i];
        });
      r[3 + k * mm + j - 1] =
        (i16) (!gt ? XP_END : ge == gt ? XP_YES
                   : cm_str16[pclamp(vb_pfrac(gt, ge - gt))]);
    });
  fix = !(f & (XF_Z | XF_S));
  if (fix && f & XF_NZ) {
    const i16 * pm = r + 3 + (f & XF_NEG ? mm : 0) - 1;
    int mag;
    for (mag = 1; mag < (int) mm && pm[mag] != XP_END; mag++)
      if (pm[mag] != XP_YES) { fix = 0;  break; }
    val = f & XF_NEG ? -mag : mag;
  }
  if (fix) { f |= XF_FIX;  r[1] = (i16) val; }
  r[0] = (i16) f;
}

static xbook * xb_get(vb_book * b) {
  xbook * p = b->xc;
  if (!p) p = b->xc = xcalloc(1, sizeof *p);
  return p;
}

static xbook * xb_res(vbx * m, vb_book * b) {
  xbook * p = xb_get(b);
  u32 i, j, k, nrec = 0;
  int dd[VB_MAXNV];
  uint64_t w[VB_MAXNV], * ms[25], sum;
  if (p->rec) return p;
  FATAL_UNLESS(!b->odd, "vorbis: residue book of %lu multiplicands",
               (unsigned long) b->nv);
  p->id = m->nbk < XC_NBK - 1 ? m->nbk++ : XC_NBK - 1;
  p->del = vb_bdel(b);  p->rdel = ((uint64_t) 1 << 32) / (uint64_t) p->del;
  p->ld = vbx_lvl(p->del);
  p->nv = b->nv;  p->dim = b->dim;
  Fi(b->nv,
    dd[i] = (int) b->mult[i] - (int) b->off;
    if ((u32) ABS(dd[i]) > p->mm) p->mm = (u32) ABS(dd[i]));
  p->rs = 3 + 2 * p->mm;
  sum = vb_gsum(b->nv, b->dim);
  if (sum && m->tbl + sum * (sizeof (uint64_t) + p->rs * 2) <= TBUDGET) {
    m->tbl += sum * p->rs * 2;
    vb_gfill(ms, p->pw, b, b->nv, b->dim, 0);
    Fk(b->dim, p->roff[k] = nrec;  nrec += p->pw[k]);
    p->rec = xmalloc((sz) nrec * p->rs * sizeof *p->rec);
    Fk(b->dim,
      Fj(p->pw[k],
        Fi(b->nv, w[i] = ms[k + 1][j + i * p->pw[k]]);
        mkrec(p->rec + (sz) (p->roff[k] + j) * p->rs, w, dd, b->nv, p->mm)));
    for (k = 0; k <= b->dim; k++) xfree(ms[k]);
  } else {
    p->rec = xmalloc((sz) p->rs * sizeof *p->rec);
    Fi(b->nv, w[i] = 1);
    mkrec(p->rec, w, dd, b->nv, p->mm);
  }
  return p;
}

static void prior_tree(i16 * t, const uint64_t * w, u32 lo, u32 hi, u32 node) {
  while (hi - lo > 1) {
    const u32 mid = (lo + hi + 1) / 2;
    uint64_t a = 0, b = 0;
    u32 i;
    for (i = lo; i < mid; i++) a += w ? w[i] : 1;
    for (; i < hi; i++) b += w ? w[i] : 1;
    t[node] = (i16) (!a ? XP_YES : !b ? XP_END
                     : cm_str16[pclamp(vb_pfrac(b, a))]);
    prior_tree(t, w, lo, mid, 2 * node);
    lo = mid;  node = 2 * node + 1;
  }
}

static const i16 * xb_pri(vb_book * b) {
  xbook * p = xb_get(b);
  uint64_t * w;
  u32 i, n;
  if (p->pri || b->ent > XE_MAX) return p->pri;
  for (n = 2; n < 2 * b->ent; n *= 2) ;
  p->pri = xcalloc(n, sizeof *p->pri);
  w = xmalloc((sz) b->ent * sizeof *w);
  Fi(b->ent, w[i] = vb_mass(b->len[i]));
  prior_tree(p->pri, w, 0, b->ent, 1);
  xfree(w);
  return p->pri;
}

void vbx_book_free(void * q) {
  xbook * p = q;
  if (!p) return;
  xfree(p->rec);  xfree(p->pri);  xfree(p);
}

static xres * xr_get(vbx * m, vb_res * r, vb_book * cb) {
  xres * p = r->xc;
  u32 pv = cb->dim;
  uint64_t sum;
  if (p) return p;
  p = xcalloc(1, sizeof *p);
  p->ncl = r->ncl;  p->pv = pv;
  for (p->nn = 2; p->nn < 2 * r->ncl; p->nn *= 2) ;
  sum = vb_gsum(r->ncl, pv);
  if (sum && m->tbl + sum * sizeof (uint64_t) <= TBUDGET) {
    m->tbl += sum * sizeof (uint64_t);
    vb_gfill(p->m, p->pw, cb, r->ncl, pv, 1);
  }
  r->xc = p;
  return p;
}

void vbx_res_free(void * q) {
  xres * p = q;
  u32 k;
  if (!p) return;
  Fk(25, xfree(p->m[k]);  xfree(p->pr[k]));
  xfree(p);
}

static const u32 XQ_K[XL_ONC] = {
  0x9E3779B1u, 0xD6E8FEB9u, 0xA9C5D3B5u, 0xC2B2AE35u, 0x85EBCA77u, 0xB5297A4Du,
  0x68E31DA5u, 0x1B56C4E9u
};

static void ask(vbx * m, u32 bs, const u32 * c) {
  const u32 b = vbx_mx(bs);
  int i;
  Fi(XL_ONC, m->qa.h[i] = (b + c[i]) * XQ_K[i]);
  Fi(XL_ONV, m->qa.v[i] = -1);
  m->qa.pr = NULL;  m->qa.node = 0;
}

static void sels(vbx * m, int tag, u32 a, u32 b) {
  m->qa.r0 = (a & 31) * 32;  m->qa.r1 = (u32) tag * 64 + (b & 3);
  m->qa.ra = (u32) tag * 16;
}

static int flag(vbx * m, int bit, int tag) {
  sels(m, tag, (u32) tag, 0);
  return m->lk->flag(m, bit, 1, &m->qa);
}

static void xh_ctx(vbx * m, u32 k, u32 tag) {
  const u32 l1 = m->hl[k & 63][0], l2 = m->hl[k & 63][1];
  u32 c[XL_ONC];
  c[0] = 0;  c[1] = l1;  c[2] = vbx_h2(l1, l2);
  c[3] = m->hh[0];  c[4] = m->hh[1];  c[5] = m->hh[2];  c[6] = m->hh[3];
  c[7] = blr_ilog(l1) << 8 | blr_ilog(l2);
  ask(m, tag + k * 16, c);
  m->qa.ra = XH_S1 + (k & 127);  m->qa.r0 = XH_S2 + MIN(l1, 16);
  m->qa.r1 = XH_S3 + (m->hh[0] & 255);
}

static void xh_push(vbx * m, u32 k, u32 f) {
  m->hl[k & 63][1] = m->hl[k & 63][0];  m->hl[k & 63][0] = f;
  f = vbx_h2(k, f);
  m->hh[3] = vbx_h2(m->hh[2], f);  m->hh[2] = vbx_h2(m->hh[1], f);
  m->hh[1] = vbx_h2(m->hh[0], f);  m->hh[0] = f;
}

static int xh_bit(vbx * m, int bit, u32 node) {
  return m->lk->flag(m, bit, node, &m->qa);
}

u32 vbx_field(vbx * m, int k, u32 r) {
  const i32 s = (i32) r;
  const u32 a = s < 0 ? 0u - (u32) s : (u32) s;
  u32 nb, i, v = 0;
  xh_ctx(m, (u32) k, XH_FIELD);
  if (xh_bit(m, r != 0, 1)) {
    const int neg = xh_bit(m, s < 0, 2);
    nb = blr_ilog(a);
    for (i = 1; i < 32; i++)
      if (!xh_bit(m, nb > i, 2 + i)) break;
    nb = i;  v = 1;
    for (i = nb - 1; i > 0; i--)
      v = v * 2 + (u32) xh_bit(m, (int) (a >> (i - 1) & 1),
                               XH_MANT + ((nb * 32 + i) << 4 |
                                          (nb - i <= 3 ? v & 7 : 8)));
    if (neg) v = 0u - v;
  }
  xh_push(m, (u32) k, v);
  return v;
}

u32 vbx_tbits(vbx * m, int slot, int dep, u32 v) {
  u32 idx = 1;
  int i;
  xh_ctx(m, XH_SLOT + (u32) slot, XH_TREE);
  for (i = dep - 1; i >= 0; i--)
    idx = idx * 2 + (u32) xh_bit(m, (int) (v >> i & 1), idx);
  idx -= (u32) 1 << dep;
  xh_push(m, XH_SLOT + (u32) slot, idx);
  return idx;
}

void vbx_lens(xlens * q, u32 ent, u32 nv, const u8 * len,
              const u8 * ref) {
  memset(q, 0, sizeof *q);
  q->ent = ent;  q->nv = nv;  q->len = len;  q->ref = ref;  q->rem = XB_ALL;
}

u32 vbx_len(vbx * m, xlens * q, u32 i, int sparse, u32 v) {
  const u8 * len = q->len + i;
  const u32 nv = q->nv, a = i ? len[-1] : 0, a2 = i > 1 ? len[-2] : 0,
            a3 = i > 2 ? len[-3] : 0, rf = q->ref ? q->ref[i] + 1u : 0,
            b = i >= nv ? *(len - nv) : 0, c = i > nv ? *(len - nv - 1) : 0,
            cls = blr_ilog(q->ent) | (u32) sparse << 5;
  u32 t = i, pw = 1, mg = 0, fs = 0, fn = 0, f, e, av, pl, cx[XL_ONC];
  uint64_t w;
  int k, l;
  for (k = 0; t && k < XB_DIG; k++) {
    const u32 d = t % nv;
    if (d && !(d & 1) && *(len - pw)) { fs += *(len - pw);  fn++; }
    mg += (d + 1) / 2;  t /= nv;
    if (t) pw *= nv;
  }
  mg = MIN(mg, XB_MAG - 1);
  f = fn ? (2 * fs + fn) / (2 * fn) : 0;
  av = q->mn[mg] ? (2 * q->ms[mg] + q->mn[mg]) / (2 * q->mn[mg]) : 0;
  pl = a && b && c ? (u32) CLAMP((int) (a + b) - (int) c, 1, 32) : 0;
  l = q->rem ? xl_lv(q->ent - i) + (XB_ONE - 1) * 64 - xl_lv(q->rem)
             : XB_ONE * 64;
  l = CLAMP(l, 0, XB_ONE * 64);  e = (u32) l >> 5;
  if (sparse) {
    const u32 h = (u32) !a | (u32) !a2 << 1 | (u32) !a3 << 2,
              bz = i >= nv ? 1 + !b : 0, cz = i > nv ? 1 + !c : 0;
    cx[0] = h | bz << 3;  cx[1] = e;  cx[2] = rf;  cx[3] = mg | cls << 8;
    cx[4] = a | b << 8;  cx[5] = (u32) !a | bz << 1 | cz << 3;
    cx[6] = a | a2 << 8 | a3 << 16;  cx[7] = 0;
    ask(m, T_HUSE, cx);
    if (!flag(m, v != 0, T_HUSE)) return 0;
  }
  cx[0] = e | a << 8;  cx[1] = a | a2 << 8;  cx[2] = f | e << 8;
  cx[3] = f | av << 8;  cx[4] = pl;  cx[5] = rf | a << 8;
  cx[6] = a | b << 8 | c << 16;  cx[7] = mg | cls << 8;
  ask(m, T_HLEN, cx);
  m->qa.v[0] = (int) a - 1;  m->qa.v[1] = (int) b - 1;
  m->qa.v[2] = (int) f - 1;  m->qa.v[3] = (int) av - 1;
  m->qa.v[4] = MIN((l + 32) / 64, 32) - 1;  m->qa.v[5] = (int) rf - 2;
  sels(m, T_HLEN, (u32) sparse, 0);
  v = m->lk->sym(m, v - 1, 32, &m->qa) + 1;
  w = XB_ALL >> v;  q->rem -= MIN(w, q->rem);
  q->ms[mg] += v;  q->mn[mg]++;
  return v;
}

static int xk_abs(const vbx * m, int slot) {
  return m->nh - 1 - ((m->nh - 1 - slot) & (XK_HMAX - 1));
}

static int xk_find(vbx * m, int both, int K, int * ref, int * sco) {
  xpast w = m->kp[m->bf];
  xhits h;
  const int span = MIN(w.hi - w.lo, m->credit);
  int i;
  w.lo = w.hi - MAX(span, 0);  m->credit -= MAX(span, 0);
  m->lk->find(m, &w, both, m->cand < 0 ? -1 : m->cand & (XK_HMAX - 1), K, &h);
  Fi(h.n, ref[i] = xk_abs(m, h.at[i]);  sco[i] = h.d[i]);
  return h.n;
}

static void xk_rough(const u8 * s, u8 * o) {
  int i, j;
  Fi(8,
    u32 t = 4;
    Fj(XK_SG / 8, t += s[i * (XK_SG / 8) + j]);
    o[i] = (u8) (t >> 3));
}

static const u8 * xk_blob(const vbx * m, int i) {
  return m->ring + (m->hp[i & (XK_HMAX - 1)].off & (m->rsz - 1));
}

void vbx_frame(vbx * m, int bf, u32 n, u32 nch) {
  xfr * F;
  int i, j;
  m->bf = bf;
  F = m->f + m->ci;
  F->valid = 1;
  m->nch = (int) MIN(nch, XC_CH);
  if (m->fast && !m->nh && m->nch == 1) m->rsz = (u32) 1 << (XK_RINGL - 1);
  m->n = F->n = (int) MIN(n, XC_BIN);
  for (; m->chi < m->nch; m->chi++)
    Fj(XC_LW,
      m->cub[0][m->chi][j] = m->cub[1][m->chi][j] = m->cub[2][m->chi][j] = XC_Z0;
      m->rm[m->chi][j] = XK_NONE;  m->pl[m->chi][j] = XC_Z0);
  Fi(XC_CH, m->role[i] = 0;  m->partner[i] = -1;  m->used[i] = 0;
            m->fno[i] = -1);
  Fi(m->nch,
    int hi = m->wr[i], hc = m->cuw[m->cui][i];
    memset(m->acc[i], 0, (sz) hi * sizeof **m->acc);
    memset(m->sc[i], 0, (sz) hi * sizeof **m->sc);
    memset(m->q8[i], 0, (sz) hi);
    Fj(hc, m->cu[i][j] = XC_Z0);
    m->wr[i] = m->cuw[m->cui][i] = m->n + 2 * XC_PAD;
    memset(m->rcl[i], 0, sizeof m->rcl[i]);
    memset(F->flo[i], 0, (sz) m->n);
    F->used[i] = 0);
  m->kn = m->fkn = 0;  m->rfin = NULL;  m->cand = -1;
  { xpast * w = m->kp + bf;
    i = m->rlast + 1;
    m->kind = (int) ((blr_ilog((u32) m->n) * 16 + (u32) m->nch) & 255);
    if (w->kind != m->kind) { w->kind = m->kind;  w->lo = w->hi; }
    while (w->lo < w->hi &&
           xk_abs(m, w->id[w->lo & (XK_HMAX - 1)]) < m->hlo) w->lo++;
    if (m->rlast >= 0 && i < m->nh && i >= m->hlo &&
        m->hp[i & (XK_HMAX - 1)].kind == m->kind &&
        m->hp[i & (XK_HMAX - 1)].nch == m->nch) {
      m->cand = i;  m->rfin = xk_blob(m, i);
    }
    m->fhit = 4;
    memset(m->ksg, 0, sizeof m->ksg);
    memset(m->fin, 0, sizeof m->fin); }
}

void vbx_couple(vbx * m, u32 mag, u32 ang) {
  if (mag >= XC_CH || ang >= XC_CH) return;
  m->role[mag] = 1;  m->partner[mag] = (int) ang;
  m->role[ang] = 2;  m->partner[ang] = (int) mag;
}

static INLINE int point(int x0, int y0, int y1, int x, uint64_t r) {
  int dy = y1 - y0, off;
  if (!r) return y0;
  off = (int) ((uint64_t) (u32) (ABS(dy) * (x - x0)) * r >> 40);
  return dy < 0 ? y0 - off : y0 + off;
}

static u32 zfold(u32 y, u32 py, u32 p) {
  u32 n = 1u << p, d = (y - py) & (n - 1);
  return d < n / 2 ? 2 * d : 2 * (n - d) - 1;
}

static u32 zunfold(u32 v, u32 py, u32 p) {
  u32 n = 1u << p, d = v & 1 ? n - (v + 1) / 2 : v / 2;
  return (py + d) & (n - 1);
}

static int moved(const short * R, const short * fy, const vb_floor * f,
                 u32 pi, int range) {
  u32 lo = f->lo[pi], hi = f->hi[pi];
  int x0 = (int) f->x[lo], x1 = (int) f->x[hi], xx = (int) f->x[pi],
      v = R[pi];
  if (x1 > x0)
    v += ((fy[lo] - R[lo]) * (x1 - xx) + (fy[hi] - R[hi]) * (xx - x0)) /
         (x1 - x0);
  return CLAMP(v, 0, range - 1);
}

static void xk_fhit(vbx * m, int c, u32 x, int v) {
  if (!m->rfin || x >= XK_FIN) return;
  m->fhit = m->rfin[c * XK_FIN + x] == (u8) v ? MIN(m->fhit + 1, 7)
                                              : m->fhit >> 1;
}

void vbx_used(vbx * m, u32 k, u32 fno, int u, int level) {
  xfr * F = m->f + m->ci;
  const int kc = k < XC_CH ? (int) k : XC_CH - 1;
  m->used[kc] = F->used[kc] = (u8) u;  m->fno[kc] = (int) fno;  m->zf = 1;
  memset(F->flo[kc], u ? CLAMP(level, 0, 255) : 0, (sz) F->n);
  memset(m->fy[kc], 0, sizeof m->fy[kc]);
  memset(m->fraw[kc], 0, sizeof m->fraw[kc]);
  memset(m->fcl[kc], 0, sizeof m->fcl[kc]);
}

int vbx_floor(vbx * m, const vb_setup * s, u32 k, u32 fno, const vb_floor * f,
              u32 * y, u32 * classes, int u) {
  xfr * F = m->f + m->ci;
  const int bf = m->bf, kc = k < XC_CH ? (int) k : XC_CH - 1,
            range = (int) f->quant;
  int oc = -1, pok, pook, ook, p2ok, i, kk;
  short * fy = m->fy[kc], * raw = m->fraw[kc];
  const short * P = m->pfy[bf][kc], * PO = m->pfy[1 - bf][kc], * O = NULL;
  u32 cx[XL_ONC], post = 2, p, l1 = 0;
  u8 step2[VB_MAXPOST];
  for (i = kc - 1; i >= 0; i--)
    if (m->fno[i] == (int) fno && m->used[i]) { oc = i;  break; }
  pok = m->pused[bf][kc] && m->pfno[bf][kc] == (int) fno;
  pook = m->pused[1 - bf][kc] && m->pfno[1 - bf][kc] == (int) fno;
  p2ok = m->p2used[bf][kc] && m->p2fno[bf][kc] == (int) fno;
  ook = oc >= 0;
  if (ook) O = m->fy[oc];
  { u32 h = m->uh[kc],
        bs = T_USED | (u32) kc << 8 | (u32) bf << 12 | (u32) ook << 13 |
             (u32) m->pused[bf][kc] << 14;
    Fi(XL_ONC, cx[i] = h & ((1u << MIN(i, 8)) - 1));
    ask(m, bs, cx);
    u = flag(m, u, T_USED);
    m->uh[kc] = h << 1 | (u32) u; }
  m->used[kc] = F->used[kc] = (u8) u;  m->fno[kc] = (int) fno;
  if (!u) return 0;
  FATAL_UNLESS(range >= 2 && range <= 256, "vorbis: floor range %d", range);
  p = blr_ilog(f->quant - 1);
  memset(step2, 0, sizeof step2);
  Fi(2,
    u32 py = pok ? (u32) P[i] + 1 : 0, oy = ook ? (u32) O[i] + 1 : 0,
        pyo = pook ? (u32) PO[i] + 1 : 0,
        ov = ook ? (u32) m->fraw[oc][i] + 1 : 0,
        d0 = i ? (u32) raw[0] + 1 : 0,
        pd = pok ? (u32) m->praw[bf][kc][i] + 1 : 0,
        bs = (u32) (T_Y01 + i) | (u32) bf << 8 | (fno & 15) << 9 |
             (u32) pok << 13, v;
    cx[0] = m->rfin ? m->rfin[kc * XK_FIN + i] | (u32) m->fhit << 8 | 1u << 16 : 0;
    cx[1] = d0;  cx[2] = ov | d0 << 9;  cx[3] = py >> 2 | ov << 8;  cx[4] = pyo;
    cx[5] = (u32) kc;  cx[6] = pd;  cx[7] = oy | py << 9;
    ask(m, bs, cx);
    if (pok) {
      if (ook) {
        m->qa.v[0] = (int) ov - 1;
        m->qa.v[4] = (int) zfold((u32) O[i], (u32) P[i], p);
      }
      if (i) m->qa.v[1] = (int) d0 - 1;
      m->qa.v[2] = (int) pd - 1;
      if (m->rfin)
        m->qa.v[3] = (int) zfold(MIN(m->rfin[kc * XK_FIN + i], (1u << p) - 1),
                                 (u32) P[i], p);
      if (pook) m->qa.v[5] = (int) zfold((u32) PO[i], (u32) P[i], p);
      else if (p2ok)
        m->qa.v[5] = (int) zfold((u32) CLAMP(2 * P[i] - m->p2fy[bf][kc][i], 0,
                                             (1 << p) - 1), (u32) P[i], p);
    } else {
      if (ook) m->qa.v[0] = (int) oy - 1;
      if (pook) m->qa.v[1] = (int) pyo - 1;
      if (i) m->qa.v[2] = fy[0];
    }
    v = m->e ? (pok ? zfold(y[i], (u32) P[i], p) : y[i]) : 0;
    FATAL_IF_HOT(v >> p)("vorbis: floor end point out of range");
    sels(m, T_Y01 + i, (u32) pok, 0);
    v = m->lk->sym(m, v, 1u << p, &m->qa);
    y[i] = pok ? zunfold(v, (u32) P[i], p) : v;
    fy[i] = (short) MIN(y[i], (u32) range - 1);  raw[i] = (short) v;
    xk_fhit(m, kc, (u32) i, fy[i]);
    step2[i] = 1);
  Fi((int) f->parts,
    u32 c = f->pcls[i], cd = f->cdim[c], cs = f->csub[c], cv = 0, cvv;
    if (cs) {
      vb_book * cbk = s->bk + f->cbook[c];
      u32 bs = T_FCLS | (u32) f->cbook[c] << 8 | (u32) bf << 20,
          pv = pok ? m->pfcl[bf][kc][i] : 0,
          pv2 = pok ? m->p2fcl[bf][kc][i] : 0,
          ot = ook ? m->fcl[oc][i] : 0,
          fp0 = (u32) fy[post > 2 ? post - 1 : 1];
      cx[0] = (u32) i;  cx[1] = pv;  cx[2] = ot;  cx[3] = pv | ot << 16;
      cx[4] = pv | l1 << 16;  cx[5] = pv | pv2 << 16;
      cx[6] = fp0 >> 2 | (u32) i << 8;
      cx[7] = m->rfin && post < XK_FIN
            ? m->rfin[kc * XK_FIN + post] | (u32) m->fhit << 8 | (u32) i << 16 : l1;
      ask(m, bs, cx);
      sels(m, T_FCLS, pv != 0, 0);  m->qa.pr = xb_pri(cbk);
      cv = m->lk->sym(m, m->e ? classes[i] : 0, cbk->ent, &m->qa);
      l1 = cv + 1;
    }
    classes[i] = cv;  m->fcl[kc][i] = (u16) MIN(cv + 1, 65535);
    cvv = cv;
    for (kk = 0; kk < (int) cd; kk++) {
      u32 pi = post + (u32) kk, lo = f->lo[pi], hi = f->hi[pi], val = 0;
      i32 bn = f->csb[c][cvv & ((1u << cs) - 1)];
      int pr = point((int) f->x[lo], fy[lo], fy[hi], (int) f->x[pi],
                     f->rdx[pi]), t;
      cvv >>= cs;
      if (bn >= 0) {
        vb_book * vb = s->bk + bn;
        u32 bs = T_FVAL | (u32) bn << 8, r1 = (u32) raw[pi - 1],
            fp = pok ? (u32) vb_fold(pr, P[pi], range) + 1 : 0,
            fo = pook ? (u32) vb_fold(pr, PO[pi], range) + 1 : 0,
            fc = ook ? (u32) vb_fold(pr, O[pi], range) + 1 : 0,
            et = pok ? (u32) vb_fold(pr, moved(P, fy, f, pi, range), range) + 1
                     : 0,
            eo = ook ? (u32) vb_fold(pr, moved(O, fy, f, pi, range), range) + 1
                     : 0;
        cx[0] = pi;  cx[1] = et;  cx[2] = eo;  cx[3] = fo | pi << 16;
        cx[4] = fp | r1 << 16;  cx[5] = (u32) raw[lo] | (u32) raw[hi] << 8;
        cx[6] = (u32) pr;  cx[7] = fo | fp << 11;
        if (m->rfin && pi < XK_FIN) {
          const u32 rv = (u32) vb_fold(pr, MIN(m->rfin[kc * XK_FIN + pi], range - 1),
                                       range);
          cx[6] = rv | (u32) (m->fhit + 1) << 10;
          ask(m, bs, cx);  m->qa.v[3] = (int) rv;
        } else ask(m, bs, cx);
        m->qa.v[0] = (int) et - 1;  m->qa.v[1] = (int) eo - 1;
        m->qa.v[2] = (int) fp - 1;  m->qa.v[4] = (int) fc - 1;
        sels(m, T_FVAL, (u32) bn, (u32) (fp > 1) + 2 * (u32) (fc > 1));
        m->qa.pr = xb_pri(vb);
        val = m->lk->sym(m, m->e ? y[pi] : 0, vb->ent, &m->qa);
      }
      y[pi] = val;  raw[pi] = (short) MIN(val, 32767);
      t = val ? vb_unfold(pr, (int) MIN(val, 32767), range) : pr;
      fy[pi] = (short) CLAMP(t, 0, range - 1);
      xk_fhit(m, kc, pi, fy[pi]);
      if (val) step2[lo] = step2[hi] = step2[pi] = 1;
    }
    post += cd);
  { int lx = 0, ly = fy[0] * (int) f->mult, xx, n = F->n;
    for (i = 1; i < (int) f->posts; i++) {
      u32 pi = f->srt[i];
      int hx, hy;
      if (!step2[pi]) continue;
      hx = (int) f->x[pi];  hy = fy[pi] * (int) f->mult;
      if (hx > lx) {
        int dy = hy - ly, ady = ABS(dy), adx = hx - lx,
            qs = ady / adx, rs = ady % adx, q = 0, r = 0;
        for (xx = lx; xx < hx && xx < n; xx++) {
          int t = dy < 0 ? ly - q : ly + q;
          F->flo[kc][xx] = (u8) CLAMP(t, 0, 255);
          q += qs;  r += rs;
          if (r >= adx) { r -= adx;  q++; }
        }
      }
      lx = hx;  ly = hy;
    }
    for (xx = lx; xx < n; xx++) F->flo[kc][xx] = (u8) CLAMP(ly, 0, 255); }
  { const int w = m->nch > 1 ? XK_SG / 2 : XK_SG;
    Fi((int) MIN(f->posts, XK_FIN), m->fin[kc][i] = (u8) fy[i]);
    if (kc < 2) Fi((int) MIN(f->posts, (u32) w), m->ksg[kc * w + i] = (u8) fy[i]); }
  return 1;
}

static vba_lsq * xl_row(vbx * m, int c) {
  if (!m->ls[m->bf][c])
    m->ls[m->bf][c] = xcalloc((sz) m->lsn / XC_LSL, sizeof (vba_lsq));
  return m->ls[m->bf][c];
}

static i32 * xl_blk(vbx * m, int c, int j) {
  return m->rg + ((sz) c * (m->lsn / XC_LSL) + (sz) (j / XC_LSL)) * XC_NR *
                 XC_LSL;
}

static int64_t xl_rg(const xfr * X, int c, int j, int fl) {
  return X->valid && j >= 0 && j < X->pn
       ? vb_rat(X->lr[c][j], (int) X->flo[c][j] - fl) : 0;
}

static void xl_regs(const vbx * m, int c, int j, int fl, i32 * r) {
  static const int OFF[5] = { 0, -1, 1, -2, 2 };
  const xfr * P = m->f + m->pi[m->bf], * P2 = m->f + m->p2[m->bf],
            * P3 = m->f + m->p3[m->bf];
  const int o = m->nch == 2 ? c ^ 1 : -1;
  int64_t v[XC_NR];
  int i, k;
  Fi(5,
    v[2 * i] = xl_rg(P, c, j + OFF[i], fl);
    v[2 * i + 1] = xl_rg(P2, c, j + OFF[i], fl));
  v[10] = xl_rg(P3, c, j, fl);
  v[11] = o >= 0 ? xl_rg(P, o, j, fl) : 0;
  Fk(XC_NR, r[k * XC_LSL] = (i32) vb_clip24(v[k]));
}

static void xl_pred(const vba_lsq * s, const i32 * r, i32 * out) {
  int i, j;
  Fj(XC_LSL,
    int64_t o = 0, mx = 0, tr = 0;
    Fi(XC_NR,
      const int64_t v = r[i * XC_LSL + j];
      tr += s->a[i * (i + 3) / 2][j];
      o += v * s->w[i][j];  mx = MAX(mx, ABS(v)));
    o >>= 14;
    out[j] = tr > 0 ? (i32) CLAMP(o, -3 * mx, 3 * mx) : 0);
}

static int xl_lim(const vbx * m, int n) {
  const int w = m->lsw[m->bf];
  if (m->opt & XO_LSA)
    return m->lsa && w >= XT_WARM ? MIN(n, m->lsn) : 0;
  return MIN(n, w < XC_LSWARM ? MIN(m->lsn, XC_LSLO) : m->lsn);
}

static INLINE int64_t scl(const xfr * X, const xfr * F, int c, int j) {
  return vb_rat(X->lr[c][j], (int) X->flo[c][j] - (int) F->flo[c][j]);
}

void vbx_ready(vbx * m) {
  xfr * F = m->f + m->ci;
  const xfr * P = m->f + m->pi[m->bf], * P2 = m->f + m->p2[m->bf];
  const int n = F->n, lim = m->full ? n : MIN(n, XC_LSLO),
            ln = m->full ? xl_lim(m, n) : 0, dense = !(m->opt & XO_LSA),
            sw = dense && m->tq < XT_ON * 16 ? 2 : 1;
  int i, j, k;
  Fi(XC_CH,
    m->oc[i] = m->role[i] ? m->partner[i] : i > 0 ? i - 1
             : m->nch > 1 ? 1 : -1);
  F->pn = lim;
  m->have = P->valid && P2->valid && P->n == n && P2->n == n && P->pn >= lim &&
            P2->pn >= lim;
  m->pcok = m->have && m->full;
  m->any = 0;
  Fi(m->nch, m->any |= m->used[i]);
  if (m->any) {
    int rf[XK_FKR], so[XK_FKR];
    xk_rough(m->ksg, m->kcs);
    m->fkn = xk_find(m, 0, XK_FKR, rf, so);
    if (m->fkn) m->cand = rf[0];
    Fi(m->fkn,
      m->fnp[i] = m->hp[rf[i] & (XK_HMAX - 1)].np;
      m->fkc[i] = xk_blob(m, rf[i]) + m->nch * XK_FIN);
    Fi(m->nch, m->chit[i] = 4);
  }
  if (!m->have) {
    if (!m->full) return;
    Fi(m->nch,
      Fj(n, m->pl[i][j + XC_PAD] = XC_Z0);
      memset(m->ps[i] + XC_PAD, 0, (sz) n * sizeof **m->ps));
    return;
  }
  Fi(m->nch,
    vba_lsq * s = ln ? xl_row(m, i) : NULL;
    const int64_t * tn = m->tn[m->bf][i], * td = m->td[m->bf][i];
    Fj(ln,
      i32 * b = xl_blk(m, i, j);
      const int t = j % XC_LSL, j0 = j - t;
      xl_regs(m, i, j, F->flo[i][j], b + t);
      if (t != XC_LSL - 1) continue;
      if (F->used[i] && (dense || !((m->lsk[m->bf] + j / XC_LSL) & 1)))
        vba_lspred(s + j / XC_LSL, (const i32 (*)[XC_LSL]) b, m->pc[i] + j0,
                   sw);
      else if (F->used[i]) xl_pred(s + j / XC_LSL, b, m->pc[i] + j0);
      else memset(m->pc[i] + j0, 0, XC_LSL * sizeof **m->pc);
      Fk(XC_LSL,
        const int64_t te = s[j / XC_LSL].te[k], tx = s[j / XC_LSL].tx[k];
        const int l = xl_lv((uint64_t) te * 3 >> 5) / 2 - XC_GL0;
        m->gg[i][j0 + k] = (u8) (tx <= 0 ? 8 : te >= tx ? 0 : te < tx / 64 ? 7
                         : te < tx / 16 ? 6 : te < tx / 8 ? 5 : te < tx / 4 ? 4
                         : te < tx / 2 ? 3 : 2);
        m->gl[i][j0 + k] = (i16) CLAMP(l, 0, XC_GLN - 1)));
    if (m->full) {
      memcpy(m->gl[i] + ln, m->el[m->bf][i] + ln, (sz) (n - ln) * sizeof **m->gl);
      memset(m->gg[i] + ln, XC_NOGG, (sz) (n - ln));
    }
    if (!F->used[i]) {
      memset(m->pc[i] + ln, 0, (sz) (lim - ln) * sizeof **m->pc);
      continue;
    }
    for (j = ln; j < lim; j++) {
      const int64_t sn = tn[j], sd = td[j];
      int64_t a = sd > 0 ? sn / ((sd >> 14) + 1) : 0, v;
      a = CLAMP(a, -32768, 32768);
      v = sd > 0 ? (a * scl(P, F, i, j) >> 14) - scl(P2, F, i, j) : 0;
      m->pc[i][j] = (i32) CLAMP(v, -(1 << 28), 1 << 28);
    });
  Fi(m->nch, memcpy(m->pu[i], m->pc[i], (sz) lim * sizeof **m->pc));
  if (!m->full) return;
  Fi(m->nch,
    int a = m->partner[i];
    if (m->role[i] != 1) continue;
    Fj(n,
      i32 l = m->pc[i][j], r = m->pc[a][j];
      m->pc[i][j] = ABS(l) > ABS(r) ? l : r;
      m->pc[a][j] = ABS(l) > ABS(r) ? (l > 0 ? l - r : r - l)
                                    : (r > 0 ? l - r : r - l)));
  Fi(m->nch,
    Fj(n,
      int x = vbx_lvl(m->pc[i][j]);
      m->pl[i][j + XC_PAD] = (i16) (x + XC_Z0);
      m->ps[i][j + XC_PAD] = (i16) (m->pc[i][j] < 0 ? -x : x)));
}

static u32 magq(u32 v) {
  u32 l, r;
  if (v <= 3) return v ? (v & 1) + 1 : 0;
  l = blr_ilog(v) - 2;
  r = 2 * l + (v >> l & 1) + 1;
  return MIN(r, 31);
}

static u32 xclass(vbx * m, xres * R, const xsub * q, int c, int oc, u32 part,
                  u32 k, u32 pre, u32 val) {
  const xfr * F = m->f + m->ci;
  const vb_res * r = q->r;
  const int bf = m->bf;
  const u8 * C = m->rcl[c] + XC_PPAD, * P = m->prcl[bf][c] + XC_PPAD;
  const int pp = (int) MIN(part, XC_NPART - 1);
  u32 ppv = P[pp], pc1 = C[pp - 1],
      pc2 = C[pp - 2], pn = P[pp - 1] + 64u * P[pp + 1],
      ocl = oc >= 0 ? m->rcl[oc][XC_PPAD + pp] : 0, pe = magq(m->pe[bf][c][pp]),
      ncl = R->ncl, lo, lvl = 0, qm = 0, row, cx[XL_ONC],
      rc = 0,
      bs = 0x7000000 | r->cbook | (u32) bf << 8 | (u32) (q->il != 0) << 9,
      j0 = r->beg + part * r->psz, j1 = j0 + r->psz, b;
  if (q->il) { j0 /= q->il;  j1 /= q->il; }
  if (j1 > (u32) F->n) j1 = (u32) F->n;
  if (j0 < j1) lvl = F->flo[c][(j0 + j1) / 2];
  if (m->pcok) {
    uint64_t e = 0;
    u32 t, nt = q->il ? MIN(q->il, XC_CH) : 1;
    for (t = 0; t < nt; t++) {
      const i32 * a = m->pc[q->il ? q->ch[t] : c];
      for (b = j0; b < j1; b++) e += (uint64_t) ABS(a[b]) >> 8;
    }
    qm = magq((u32) MIN(e, 0x7FFFFFFF)) + 1;
  }
  cx[0] = ppv;  cx[1] = pc1 | pc2 << 8;  cx[2] = ppv | pn << 8;
  cx[3] = pe | ppv << 8;  cx[4] = pe | lvl >> 3 << 8;  cx[5] = (u32) pp | ocl << 16;
  cx[6] = k | pre << 4;  cx[7] = (qm ? qm | 1u << 30 : pe) | pc1 << 8;
  if (m->fkn) {
    u32 t2 = 0;
    int i;
    rc = part < (u32) m->fnp[0] ? m->fkc[0][c * m->fnp[0] + (int) part] : 0;
    Fi(m->fkn,
      t2 += part < (u32) m->fnp[i] ? m->fkc[i][c * m->fnp[i] + (int) part] : 0);
    cx[0] = ppv | rc << 8 | (u32) m->chit[c] << 16;
    cx[2] = t2 * 2 / (u32) m->fkn | pc1 << 8 | 1u << 31;
  }
  ask(m, bs, cx);
  row = R->m[0] ? k : 0;
  if (!R->pr[row])
    R->pr[row] = xcalloc((sz) (R->m[0] ? R->pw[row] : 1) * R->nn, sizeof (i16));
  { i16 * t = R->pr[row] + (sz) (R->m[0] ? pre : 0) * R->nn;
    if (!*t) {
      prior_tree(t, R->m[0] ? R->m[k + 1] + (sz) pre * ncl : NULL, 0, ncl, 1);
      *t = 1;
    }
    m->qa.pr = t; }
  m->qa.node = 1;
  m->qa.r0 = ppv * 16;  m->qa.r1 = 512 + (r->cbook & 15) * 16;
  m->qa.ra = MIN(S_CLASS + 16 * (pe >> 2), S_CLMAX - 15);
  m->qa.v[0] = (int) ppv - 1;  m->qa.v[1] = (int) pc1 - 1;
  m->qa.v[2] = (int) rc - 1;  m->qa.v[3] = (int) ocl - 1;
  lo = m->lk->sym(m, val, ncl, &m->qa);
  if (part < XC_NPART) m->rcl[c][XC_PPAD + part] = (u8) (lo + 1);
  if (m->fkn)
    m->chit[c] = rc == lo + 1 && part < (u32) m->fnp[0] ? MIN(m->chit[c] + 1, 7)
                                                        : m->chit[c] >> 1;
  return lo;
}

void vbx_classes(vbx * m, xsub * q) {
  xres * R = xr_get(m, q->r, q->cb);
  u32 pc, j, k;
  for (pc = 0; pc < q->np; pc += q->pv)
    Fj(q->vch,
      u32 pre = 0, * cl = q->cl + j * q->w + pc;
      Fk(q->pv,
        cl[k] = xclass(m, R, q, q->ch[q->il ? 0 : j],
                       !q->il && j ? q->ch[j - 1] : -1, pc + k, k, pre,
                       m->e ? cl[k] : 0);
        pre = pre * R->ncl + cl[k]));
}

static void xk_load(vbx * m) {
  const int w = m->kn ? m->kbn[m->kcur] : 0;
  int i;
  Fi(m->nch,
    if (w) memcpy(m->kx[i] + XC_PAD, m->kb[m->kcur] + i * w, (sz) w);
    if (m->kxn > w) memset(m->kx[i] + XC_PAD + w, 0, (sz) (m->kxn - w)));
  m->kxn = w;
}

void vbx_near(vbx * m, const xsub * subs, u32 ns) {
  const int n = m->n, w = ns && (subs[0].il || m->nch < 2) ? XK_SG : XK_SG / 2;
  int sco[XK_KR], i, j, k, c, mx = 0;
  u16 t[XC_BIN];
  if (m->any) {
    Fi(XK_SG / w,
      Fj(w, m->ksg[XK_SG + i * w + j] = (u8) (m->rcl[i][XC_PPAD + j] * XK_CLS)));
    xk_rough(m->ksg + XK_SG, m->kcs + 8);
    m->kn = xk_find(m, 1, XK_KR, m->kref, sco);
  }
  if (!m->kn) {
    if (m->rmw) Fi(m->nch, Fj(XC_LW, m->rm[i][j] = XK_NONE));
    m->rmw = 0;
    xk_load(m);
    return;
  }
  m->rmw = 1;
  m->kcur = 0;
  m->hr = sco[0] >= XK_HFAR ? XK_HR_LO
        : sco[0] < XK_HNEAR ? XK_HR_HI : XK_HR_MID;
  Fk(m->kn,
    const xkept * h = m->hp + (m->kref[k] & (XK_HMAX - 1));
    m->kb[k] = (const i8 *) xk_blob(m, m->kref[k]) + m->nch * (XK_FIN + h->np);
    m->kbn[k] = MIN((int) h->n, n);  m->kh[k] = 0;
    mx = MAX(mx, m->kbn[k]));
  Fi(m->nch,
    i16 * rm = m->rm[i] + XC_PAD;
    memset(t, 0, (sz) mx * sizeof *t);
    Fk(m->kn,
      const i8 * b = m->kb[k] + i * m->kbn[k];
      Fj(m->kbn[k], t[j] = (u16) (t[j] + ABS(b[j]))));
    Fj(mx,
      c = (int) ((u32) t[j] * XK_MEAN / (u32) m->kn);
      rm[j] = (i16) (t[j] ? vbx_lg[MIN(c, XC_LGMAX)] + XK_NONE : XK_NONE));
    for (j = mx; j < n + XC_PAD; j++) rm[j] = XK_NONE);
  xk_load(m);
}

static void xk_vote(vbx * m, const xsub * q, u32 pc) {
  const vb_res * r = q->r;
  u32 b0 = r->beg + pc * r->psz, b1 = b0 + r->psz, t,
      nt = q->il ? MIN(q->il, XC_CH) : q->vch;
  int k, best = 0;
  if (q->il) { b0 /= q->il;  b1 /= q->il; }
  Fk(m->kn,
    const int e = MIN((int) b1, m->kbn[k]);
    int g = 0;
    if ((int) b0 < e)
      for (t = 0; t < nt; t++) {
        const int ch = q->ch[t];
        g += m->lk->like(m->q8[ch] + XC_PAD + b0, m->kb[k] + ch * m->kbn[k] + b0,
                     e - (int) b0);
      }
    m->kh[k] += g * 16 - m->kh[k] / 8;
    if (m->kh[k] > m->kh[best]) best = k);
  if (best != m->kcur && m->kh[best] > m->kh[m->kcur] + XK_SWAP) {
    m->kcur = best;  m->hr = MAX(m->hr, XK_HR_MID);
    xk_load(m);
  }
}

static void xk_keep(vbx * m) {
  const int h = m->nh & (XK_HMAX - 1), nch = m->nch;
  int n = (m->n + XK_BLK - 1) & ~(XK_BLK - 1), np = 0, i, j, c;
  u32 len;
  u8 * b;
  n = MIN(n, XC_BIN);
  for (; n > 0; n -= XK_BLK) {
    int any = 0;
    Fi(nch, for (j = n - XK_BLK; j < n; j++) any |= m->q8[i][XC_PAD + j]);
    if (any) break;
  }
  Fi(nch,
    int e = XC_NPART;
    while (e > 0 && !m->rcl[i][XC_PPAD + e - 1]) e--;
    np = MAX(np, e));
  len = (u32) nch * (u32) (XK_FIN + np + n);
  if ((m->head & (m->rsz - 1)) + len > m->rsz)
    m->head = (m->head | (m->rsz - 1)) + 1;
  m->hp[h].off = m->head;  m->hp[h].n = (u16) n;  m->hp[h].np = (u16) np;
  m->hp[h].kind = (u8) m->kind;  m->hp[h].nch = (u8) nch;
  b = m->ring + (m->head & (m->rsz - 1));
  m->head += len;
  memcpy(m->sig + (sz) h * 2 * XK_SG, m->ksg, 2 * XK_SG);
  xk_rough(m->ksg, m->kcs);  xk_rough(m->ksg + XK_SG, m->kcs + 8);
  { xpast * w = m->kp + m->bf;
    const sz k = (sz) (w->hi & (XK_HMAX - 1));
    memcpy(w->fc + 8 * k, m->kcs, 8);  memcpy(w->cc + 8 * k, m->kcs + 8, 8);
    w->id[k] = (u16) h;  w->hi++;
    if (w->hi - w->lo > XK_HMAX) w->lo = w->hi - XK_HMAX;
    if (w->hi >= XK_REBASE) {
      const int d = w->lo & ~(XK_HMAX - 1);
      w->hi -= d;  w->lo -= d;
    } }
  for (c = 0; c < nch; c++, b += XK_FIN) memcpy(b, m->fin[c], XK_FIN);
  for (c = 0; c < nch; c++, b += np) memcpy(b, m->rcl[c] + XC_PPAD, (sz) np);
  for (c = 0; c < nch; c++, b += n) memcpy(b, m->q8[c] + XC_PAD, (sz) n);
  m->rlast = m->kn ? m->kref[m->kcur] : m->any ? -1 : m->cand;
  m->nh++;
  m->hlo = MAX(m->hlo, m->nh - XK_HMAX + 1);
  while (m->hlo < m->nh &&
         m->head - m->hp[m->hlo & (XK_HMAX - 1)].off > m->rsz) m->hlo++;
  if (m->nh >= XK_REBASE) {
    const int d = m->hlo & ~(XK_HMAX - 1);
    m->nh -= d;  m->hlo -= d;
    m->rlast = m->rlast >= d ? m->rlast - d : -1;
  }
}

void vbx_note(vbx * m, const vb_book * b, u32 ch, u32 c, i32 d) {
  const int cc = (int) MIN(ch, XC_CH - 1), j = (int) MIN(c, XC_BIN - 1) + XC_PAD;
  int64_t r = m->acc[cc][j] + (int64_t) d * vb_bdel(b);
  int x;
  if (!d) return;
  r = CLAMP(r, -0x3FFFFFFF, 0x3FFFFFFF);
  m->acc[cc][j] = (i32) r;
  x = vbx_lvl(r);
  m->cu[cc][j] = (i16) (x + XC_Z0);  m->sc[cc][j] = (i16) (r < 0 ? -x : x);
  r /= XK_ONE;
  m->q8[cc][j] = (i8) CLAMP(r, -127, 127);
}

void vbx_values(vbx * m, const vb_setup * s, xsub * subs, u32 ns, u32 * sym) {
  u32 i, j, pc, ps, nsym = 0;
  Fi(ns,
    xsub * q = subs + i;
    const vb_res * r = q->r;
    xpart g;
    signed char xr[XC_CH], pos[XC_CH];
    const u32 nq = q->il ? MIN(q->il, XC_CH) : MIN(q->vch, XC_CH);
    memset(xr, -1, sizeof xr);  memset(pos, -1, sizeof pos);
    Fj(nq, if (q->ch[j] < XC_CH) pos[q->ch[j]] = (signed char) j);
    Fj(XC_CH,
      const int x = m->xref[j];
      if (pos[j] >= 0 && x >= 0 && pos[x] >= 0 && pos[x] < pos[j])
        xr[j] = (signed char) x);
    g.xr = xr;
    g.bf = m->bf;  g.nch = q->il ? (int) q->il : 1;  g.psz = (int) r->psz;
    Fj(XC_CH, m->sr[j].sh = m->sr[j].ag = 0;  m->sr[j].nz = 1);
    for (pc = 0; pc < q->np; pc++) {
      Fj(nq, const int c = q->ch[j];
          m->sn[c].sh = m->sn[c].ag = 0;  m->sn[c].nz = m->sr[c].nz);
      for (ps = 0; ps < r->npass; ps++)
        Fj(q->vch,
          const u32 * cl = q->cl + j * q->w;
          i32 bn = r->book[cl[pc]][ps];
          vb_book * bk;
          xbook * B;
          u32 n, st = 1;
          if (bn < 0) continue;
          bk = s->bk + bn;
          if (r->type) n = (r->psz + bk->dim - 1) / bk->dim;
          else st = n = r->psz / bk->dim;
          g.chs = q->il ? q->ch : q->ch + j;
          nsym += n;
          if (bk->odd) {
            m->tree(m->tz, r, bk, ps, r->beg + pc * r->psz, q->il, g.chs,
                    sym + q->off[(ps * q->vch + j) * q->np + pc], n);
            continue;
          }
          B = xb_res(m, bk);
          g.book = (int) B->id;  g.pass = (int) ps;
          g.posp = g.nzp = g.mxp = 0;
          m->lk->part(m, bk, &g, sym + q->off[(ps * q->vch + j) * q->np + pc], n,
                     r->beg + pc * r->psz, st, r->type ? bk->dim : 1));
        Fj(nq, m->sr[q->ch[j]] = m->sn[q->ch[j]]);
        if (m->kn > 1) xk_vote(m, q, pc);
      }
    Fj(q->vch,
      const int c = q->ch[q->il ? 0 : j];
      u32 nt = q->il ? MIN(q->il, XC_CH) : 1, t;
      memcpy(m->prcl[m->bf][c], m->rcl[c], sizeof m->rcl[c]);
      for (pc = 0; pc < q->np && pc < XC_NPART; pc++) {
        u32 j0 = r->beg + pc * r->psz, j1 = j0 + r->psz;
        uint64_t e = 0;
        if (q->il) { j0 /= q->il;  j1 /= q->il; }
        if (j1 > (u32) m->n) j1 = (u32) m->n;
        for (t = 0; t < nt; t++) {
          const i32 * a = m->acc[q->il ? q->ch[t] : c] + XC_PAD;
          if (j0 < j1) e += m->lk->mass(a + j0, (int) (j1 - j0));
        }
        m->pe[m->bf][c][pc] = (u32) MIN(e, 0x7FFFFFFF);
      }));
  m->credit = (int) MIN((uint64_t) m->credit + XK_CRPK +
                        (uint64_t) XK_CRSYM * nsym, XK_CRMAX);
}

static void xl_tone(vbx * m, const xfr * F) {
  const int n = MIN(F->n, XC_LSLO);
  int64_t a = 0, e = 0, c = 0;
  int i, j;
  Fi(m->nch,
    const i32 * x = F->lr[i], * p = m->pu[i];
    if (!m->used[i]) continue;
    Fj(n,
      a += ABS((int64_t) x[j]);  e += ABS((int64_t) x[j] - p[j]);
      c += p[j] < 0 ? -(int64_t) x[j] : p[j] ? x[j] : 0));
  a >>= 8;
  if (!a) return;
  e /= a;
  m->tq += (int) MIN(e, 4 * XT_ONE) - m->tq / 16;
  m->ga += a - m->ga / XG_LEN;  m->gc += (c >> 8) - m->gc / XG_LEN;
  if (m->fast)
    m->full = m->zf || m->gc * 100 > m->ga * (m->full ? XG_OFF : XG_ON);
  if (m->full) xl_wide(m);
  if (!(m->opt & XO_LSA)) return;
  if (!m->lsa && m->tq < XT_ON * 16) {
    m->lsa = 1;
    m->lsw[0] = m->lsw[1] = 0;
  } else if (m->lsa && m->tq > XT_OFF * 16) m->lsa = 0;
}

void vbx_frame_end(vbx * m) {
  xfr * F = m->f + m->ci, * P = m->f + m->pi[m->bf],
      * P2 = m->f + m->p2[m->bf];
  const int bf = m->bf, n = F->n, old = m->p3[bf],
            np = F->pn, la = m->lsa && m->full ? MIN(n, m->lsn) : 0,
            ln = m->full ? xl_lim(m, n) : 0, pv = P->valid && P2->valid &&
              P->n == n && P2->n == n && P->pn >= np && P2->pn >= np;
  int i, j;
  Fi(m->nch,
    if (m->role[i] != 2)
      Fj(np,
        i32 lv = m->acc[i][j + XC_PAD], rv = 0;
        if (m->role[i] == 1) {
          int a = m->partner[i];
          vb_uncouple(lv, m->acc[a][j + XC_PAD], &lv, &rv);
          F->lr[a][j] = F->used[a] ? rv : 0;
        }
        F->lr[i][j] = F->used[i] ? lv : 0));
  if (la && pv) {
    Fi(m->nch,
      vba_lsq * s = xl_row(m, i);
      for (j = 0; j < la; j += XC_LSL, s++) {
        i32 x0[XC_LSL], e[XC_LSL], * b = xl_blk(m, i, j);
        int k;
        Fk(XC_LSL,
          if (j >= ln || !m->pcok)
            xl_regs(m, i, j + k, F->flo[i][j + k], b + k);
          x0[k] = (i32) vb_clip24(F->lr[i][j + k]);
          e[k] = x0[k] - (m->pcok ? m->pu[i][j + k] : 0));
        vba_lsacc(s->a, s->b, s->te, s->tx, (const i32 (*)[XC_LSL]) b, x0, e);
      });
    if (m->lsw[bf] < XC_LSWARM) m->lsw[bf]++;
    m->lsk[bf]++;
  }
  if (m->pcok)
    Fi(m->nch,
      i16 * el = m->el[bf][i];
      if (!m->used[i]) continue;
      for (j = ln; j < n; j++) {
        const int l = vbx_lvl((int64_t) m->acc[i][j + XC_PAD] - m->pc[i][j]);
        el[j] = (i16) (el[j] < 0 ? l : el[j] + ((l - el[j]) >> XC_ELS));
      });
  if (pv)
    Fi(m->nch,
      int64_t * tn = m->tn[bf][i], * td = m->td[bf][i];
      for (j = ln; j < np; j++) {
        const int64_t x0 = vb_clip24(F->lr[i][j]),
                      x1 = vb_clip24(scl(P, F, i, j)),
                      x2 = vb_clip24(scl(P2, F, i, j));
        tn[j] += (x0 + x2) * x1 - (tn[j] >> XC_TTS);
        td[j] += x1 * x1 - (td[j] >> XC_TTS);
      });
  if (m->full) Fi(m->nch,
    memcpy(m->s2[bf][i], m->s1[bf][i], (sz) (n + 2 * XC_PAD) * sizeof **m->cu);
    memcpy(m->s1[bf][i], m->sc[i], (sz) (n + 2 * XC_PAD) * sizeof **m->cu));
  if (m->have) xl_tone(m, F);
  Fi(m->nch, m->lk->past(m->sc[i] + XC_PAD, F->flo[i], m->fa[bf][i] + XC_PAD,
                         m->fx[bf][i] + XC_PAD, n));
  { i16 (*t)[XC_LW] = m->pq[bf];
    const int k = m->pqi[bf];
    m->pq[bf] = m->cu;  m->pqi[bf] = m->cui;  m->cu = t;  m->cui = k; }
  if (m->nch > 2 || (m->nch == 2 && !m->role[0] && !m->role[1]))
    Fi(m->nch,
      int best = -1, bs = XX_MIN;
      Fj(i,
        const i8 * a = m->q8[i] + XC_PAD, * b = m->q8[j] + XC_PAD;
        int k, eq = 0, tot = 0;
        Fk(n, tot += (a[k] | b[k]) != 0;  eq += a[k] == b[k] && a[k]);
        if (tot >= XX_TOT)
          m->xs[i][j] = (u8) (m->xs[i][j] + (255 * eq / tot - m->xs[i][j]) / 2);
        if (m->xs[i][j] > bs) { bs = m->xs[i][j];  best = j; });
      m->xref[i] = (signed char) best);
  Fi(XC_CH,
    m->p2used[bf][i] = m->pused[bf][i];  m->p2fno[bf][i] = m->pfno[bf][i];
    m->pused[bf][i] = m->used[i];  m->pfno[bf][i] = m->fno[i];
    if (!m->used[i]) continue;
    memcpy(m->p2fy[bf][i], m->pfy[bf][i], sizeof m->fy[i]);
    memcpy(m->pfy[bf][i], m->fy[i], sizeof m->fy[i]);
    Fj(VB_MAXPART,
      m->p2fcl[bf][i][j] = m->pfcl[bf][i][j];
      m->pfcl[bf][i][j] = m->fcl[i][j]);
    memcpy(m->praw[bf][i], m->fraw[i], sizeof m->fraw[i]));
  m->p3[bf] = m->p2[bf];  m->p2[bf] = m->pi[bf];  m->pi[bf] = m->ci;
  m->ci = old;
  xk_keep(m);
}

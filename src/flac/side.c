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

/*  A FLAC frame through the coder: its header against the last frame's,
    each subframe's predictor against the same channel's last one, then the
    samples, then the partitions of the residual against what an encoder
    would choose for the residual the samples now give.  */

#include "flac/side.h"

typedef int64_t i64;

typedef struct { u32 z[2], s[2], b[32], m[32][2]; } gctx;

struct fl_side {
  fl_mdl * m;
  int si_bps;
  u32 strat[2], bsc[16][16], src[16][16], chc[16][16], ssc[8][8];
  u32 bsv[2], srxv[2], numok[2], crc8[2], crc16[2];
  u32 typ[FL_MAXCH][4][4], ofix[6][8], olpc[33][32], wst[FL_MAXCH][32][32],
      csame[FL_MAXCH], prec[17][16], shf[17][32], tz[26][26][32],
      meth[2], po[16][16], rk[2][32][3][32], escw[2];
  gctx cv, cf[2][8];
  uint64_t sums[1 << FL_MAXPO];
  fl_frame pf;
  int have, pt[FL_MAXCH];
  i32 pcv[FL_MAXCH];
};

fl_side * fl_side_new(int cfg, int nch, int si_bps) {
  fl_side * S = xcalloc(1, sizeof *S);
  int nsh = 0;
  if (si_bps > 16) nsh = (si_bps - 16) / 2;
  { fl_cfg c = *fl_cfg_of(cfg);
#ifdef FL_TUNE
    const char * e = getenv("BLR_FLCFG");
    if (e) {
      int v[14], i;
      if (sscanf(e, "%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d", v, v + 1, v + 2,
                 v + 3, v + 4, v + 5, v + 6, v + 7, v + 8, v + 9, v + 10,
                 v + 11, v + 12, v + 13) == 14) {
        c.o2 = (u8) v[13];
        c.on = (u8) v[0];  c.om = (u8) v[1];  c.kk = (u8) v[2];  c.fs = (u8) v[3];
        Fi(3, c.nn[i] = (u16) v[4 + i];  c.ns[i] = (u8) v[7 + i]);
        c.gn = (u8) v[10];  c.gk = (u8) v[11];  c.sse = (u8) v[12];
      }
    }
#endif
    S->m = fl_mdl_new(&c, CLAMP(nch, 1, FL_MAXCH), nsh); }
  S->si_bps = si_bps;
  return S;
}

void fl_side_free(fl_side * S) {
  if (!S) return;
  fl_mdl_free(S->m);
  xfree(S);
}

static i32 gnum(fl_rc * c, gctx * g, int cx, i32 v) {
  u32 a = (u32) (v < 0 ? 0 - (u32) v : (u32) v);
  int b, neg;
  if (!fl_bit(c, &g->z[cx], v != 0)) return 0;
  neg = fl_bit(c, &g->s[cx], v < 0);
  b = (int) fl_sym(c, g->b, 5, blr_ilog(a) - 1);
  if (b > 0) {
    u32 r = 1;
    int top = fl_bit(c, &g->m[b][0], (int) (a >> (b - 1) & 1));
    r = r * 2 + (u32) top;
    if (b > 1) r = r << (b - 1) | (u32) fl_raw(c, a & ((1u << (b - 1)) - 1),
                                                b - 1);
    a = r;
  } else a = 1;
  return neg ? (i32) (0 - a) : (i32) a;
}

/*  What FLAC's predictor for subframe s says of sample n, in the
    subframe's units: 0 nothing, 1 a guess, 2 exactly.  */
static INLINE int sub_hint(const fl_sub * s, const i32 * sig, u32 n, i64 * p) {
  int w = s->wasted, j, o = s->order;
  i64 a = 0;
  if (s->type == FT_CONST) { *p = (i64) s->cval * ((i64) 1 << w);  return 2; }
  if (s->type == FT_VERB || (u32) o > n || !o) return 0;
  sig += n;
  if (s->type == FT_LPC) {
    Fj(o, a += (i64) s->coef[j] * (sig[-1 - j] >> w));
    a >>= s->shift;
  } else switch (o) {
    case 1: a = sig[-1] >> w;  break;
    case 2: a = 2 * (i64) (sig[-1] >> w) - (sig[-2] >> w);  break;
    case 3: a = 3 * ((i64) (sig[-1] >> w) - (sig[-2] >> w)) + (sig[-3] >> w);
      break;
    default: a = 4 * ((i64) (sig[-1] >> w) + (sig[-3] >> w))
                 - 6 * (i64) (sig[-2] >> w) - (sig[-4] >> w);
  }
  *p = a * ((i64) 1 << w);
  return 1;
}

static INLINE fl_hint map_hint(const fl_frame * f, fl_blk * k, int c, u32 n) {
  fl_hint h;
  i64 a = 0, b = 0;
  int ha, hb;
  h.on = 0;  h.v = 0;
  if (f->chc < 8) {
    h.on = sub_hint(f->sub + c, k->sig[c], n, &a);  h.v = a;
    return h;
  }
  ha = sub_hint(f->sub, k->sig[0], n, &a);
  hb = sub_hint(f->sub + 1, k->sig[1], n, &b);
  switch (f->chc) {
  case FC_LS:
    if (!c) { h.on = ha;  h.v = a; }
    else if (hb) { h.on = hb;  h.v = k->x[0][n] - b; }
    break;
  case FC_RS:
    if (c) { h.on = hb;  h.v = b; }
    else if (ha && hb) { h.on = MIN(ha, hb);  h.v = a + b; }
    break;
  default:
    if (c) { if (hb) { h.on = hb;  h.v = k->x[0][n] - b; } }
    else if (ha && hb) {
      i64 m2 = a * 2 + (b & 1);
      h.on = MIN(ha, hb);  h.v = (m2 + b) >> 1;
    }
  }
  if (h.on && (h.v < INT32_MIN || h.v > INT32_MAX)) h.on = 0;
  return h;
}

static int tz_of(const i32 * x, u32 bs, int bps) {
  u32 o = 0, i;
  int t = 0;
  Fi(bs, o |= (u32) x[i]);
  while (t < bps - 1 && !(o >> t & 1)) t++;
  return t;
}

static int tz_floor(const fl_frame * f, int c) {
  int w0 = f->sub[0].wasted, w1 = f->nch > 1 ? f->sub[1].wasted : 0;
  if (f->chc < 8) return f->sub[c].wasted;
  switch (f->chc) {
  case FC_LS: return c ? MIN(w0, w1) : w0;
  case FC_RS: return c ? w1 : MIN(w0, w1);
  }
  return w1 ? MIN(w0, w1 - 1) : 0;
}

/*  An encoder's choice of Rice parameter for n residuals summing to sum,
    and its estimate of their bits (libFLAC's rule).  */
static int k_est(u32 n, uint64_t sum, int lim) {
  int k = 0;
  uint64_t t = n;
  if (!n) return 0;
  while (t < sum && k < 40) { k++;  t <<= 1; }
  return MIN(k, lim - 1);
}

static uint64_t k_bits(u32 n, uint64_t sum, int k) {
  uint64_t b = 4 + (uint64_t) (1 + k) * n
             + (k ? sum >> (k - 1) : sum << 1);
  return b > n / 2 ? b - n / 2 : 0;
}

static int k_opt(const i32 * e, u32 n, int k0, int lim) {
  int k, best = k0;
  uint64_t bb = ~(uint64_t) 0;
  for (k = MAX(0, k0 - 2); k <= MIN(k0 + 2, lim - 1); k++) {
    uint64_t c = (uint64_t) n * (u32) (k + 1);
    u32 i;
    Fi(n, c += ((u32) e[i] << 1 ^ (u32) (e[i] >> 31)) >> k);
    if (c < bb) { bb = c;  best = k; }
  }
  return best;
}

static int esc_width(const i32 * e, u32 n) {
  u32 i;
  int w = 0;
  Fi(n, { i32 v = e[i];
          u32 a = v < 0 ? ~(u32) v : (u32) v;
          if (v) w = MAX(w, (int) blr_ilog(a) + 1); });
  return w;
}

static void code_rice(fl_side * S, fl_rc * rc, fl_blk * k, int c) {
  fl_sub * s = k->f.sub + c;
  u32 bs = k->f.bs, o = s->order, i, np, p;
  const i32 * e = k->res[c];
  static const int LIM[2] = { 15, 31 };
  uint64_t * sums = S->sums, best = ~(uint64_t) 0;
  int pmax = 0, pp = 0, q, kmax = 0, dec = rc->d != NULL;
  while (pmax < FL_MAXPO && !(bs & ((2u << pmax) - 1)) &&
         (bs >> (pmax + 1)) > o)
    pmax++;
  np = 1u << pmax;
  for (p = 0, i = o; p < np; p++) {
    u32 n = (bs >> pmax) - (p ? 0 : o);
    uint64_t t = 0;
    while (n--) { i32 v = e[i++];  t += (u32) (v < 0 ? -(i64) v : v); }
    sums[p] = t;
  }
  for (q = pmax; q >= 0; q--) {
    uint64_t bits = 0;
    u32 m = 1u << q;
    for (p = 0; p < m; p++) {
      u32 n = (bs >> q) - (p ? 0 : o);
      int kk = k_est(n, sums[p], 15);
      kmax = MAX(kmax, k_est(n, sums[p], 31));
      bits += k_bits(n, sums[p], kk);
    }
    if (bits < best) { best = bits;  pp = q; }
    if (q) for (p = 0; p < m / 2; p++) sums[p] = sums[2 * p] + sums[2 * p + 1];
  }
  s->method = (u8) fl_bit(rc, &S->meth[kmax >= 15], s->method);
  s->porder = (u8) fl_sym(rc, S->po[pp], 4, s->porder);
  if (dec) {
    FATAL_UNLESS(!(bs & ((1u << s->porder) - 1)) && (bs >> s->porder) >= o,
                 "corrupt FLAC partition order");
  }
  np = 1u << s->porder;
  for (p = 0, i = o; p < np; p++) {
    u32 n = (bs >> s->porder) - (p ? 0 : o), j;
    uint64_t t = 0;
    int lim = LIM[s->method], ke, ko, kc;
    Fj(n, { i32 v = e[i + j];  t += (u32) (v < 0 ? -(i64) v : v); });
    ke = k_est(n, t, lim);
    ko = k_opt(e + i, n, ke, lim);
    kc = ko < ke ? 0 : ko == ke ? 1 : 2;
    k->rice[c][p] = (u8) fl_sym(rc, S->rk[s->method][ke][kc],
                                s->method ? 5 : 4, k->rice[c][p]);
    if (k->rice[c][p] == lim) {
      int w = esc_width(e + i, n), eq = k->esc[c][p] == w;
      if (fl_bit(rc, &S->escw[0], eq)) k->esc[c][p] = (u8) w;
      else k->esc[c][p] = (u8) fl_raw(rc, k->esc[c][p], 5);
    }
    i += n;
  }
}

static void code_sub(fl_side * S, fl_rc * rc, fl_frame * f, int c) {
  fl_sub * s = f->sub + c, * ps = S->pf.sub + c;
  int hv = S->have && c < S->pf.nch;
  int cc = MIN(c, FL_MAXCH - 1), j, pt = hv ? ps->type : 0;
  s->bps = fl_sub_bps(f, c);
  s->type = (u8) fl_sym(rc, S->typ[cc][pt], 2, s->type);
  s->wasted = (u8) fl_sym(rc, S->wst[cc][hv ? ps->wasted : 0], 5,
                          s->wasted);
  if (rc->d)
    FATAL_UNLESS(s->wasted < s->bps, "corrupt FLAC wasted bits");
  s->bps -= s->wasted;
  if (s->type == FT_CONST) {
    if (!fl_bit(rc, &S->csame[cc], s->cval == S->pcv[cc]))
      s->cval = gnum(rc, &S->cv, 0, s->cval);
    else s->cval = S->pcv[cc];
    S->pcv[cc] = s->cval;
    if (rc->d) {
      i32 lo = -(i32) (1u << (s->bps - 1)), hi = (i32) (1u << (s->bps - 1)) - 1;
      FATAL_UNLESS(s->cval >= lo && s->cval <= hi, "corrupt FLAC constant");
    }
    return;
  }
  if (s->type == FT_VERB) return;
  if (s->type == FT_FIXED) {
    s->order = (u8) fl_sym(rc, S->ofix[hv && pt == FT_FIXED ? ps->order
                                                                : 5], 3,
                           s->order);
    if (rc->d) FATAL_UNLESS(s->order <= 4 && s->order <= f->bs,
                            "corrupt FLAC fixed order");
    return;
  }
  s->order = (u8) (1 + fl_sym(rc, S->olpc[hv && pt == FT_LPC ? ps->order
                                                                 : 0], 5,
                              s->order - 1u));
  s->prec = (u8) (1 + fl_sym(rc, S->prec[hv && pt == FT_LPC ? ps->prec
                                                                : 16], 4,
                             s->prec - 1u));
  if (rc->d) FATAL_UNLESS(s->prec <= 15 && s->order <= f->bs,
                          "corrupt FLAC precision or order");
  s->shift = (int) fl_sym(rc, S->shf[hv && pt == FT_LPC ? ps->shift : 16],
                          5, (u32) s->shift);
  if (rc->d) FATAL_UNLESS(s->shift <= 15, "corrupt FLAC shift");
  FL_SITE(P_LCOEF);
  Fj(s->order,
    i64 pr = 0;
    i32 lo = -(i32) (1u << (s->prec - 1)), hi = (i32) (1u << (s->prec - 1)) - 1;
    int have = hv && pt == FT_LPC && j < ps->order;
    if (have) {
      int d = s->shift - ps->shift;
      pr = ps->coef[j];
      pr = d >= 0 ? pr * ((i64) 1 << d) : pr >> -d;
      pr = CLAMP(pr, lo, hi);
    }
    s->coef[j] = (i32) pr + gnum(rc, &S->cf[have][MIN(j, 7)], 0,
                                 s->coef[j] - (i32) pr);
    if (rc->d)
      FATAL_UNLESS(s->coef[j] >= lo && s->coef[j] <= hi,
                   "corrupt FLAC coefficient"));
}

static void code_head(fl_side * S, fl_rc * rc, fl_frame * f) {
  const fl_frame * p = &S->pf;
  uint64_t pn = !S->have ? 0 : p->strat ? p->num + p->bs : p->num + 1;
  int ph = S->have;
  f->strat = (u8) fl_bit(rc, &S->strat[ph ? p->strat : 0], f->strat);
  f->bsc = (u8) fl_sym(rc, S->bsc[ph ? p->bsc : 0], 4, f->bsc);
  if (f->bsc == 6 || f->bsc == 7) {
    if (fl_bit(rc, &S->bsv[f->bsc - 6], ph && f->bs == p->bs)) f->bs = p->bs;
    else f->bs = 1 + (u32) fl_raw(rc, f->bs - 1, f->bsc == 6 ? 8 : 16);
  } else f->bs = fl_bs_of(f->bsc);
  f->src = (u8) fl_sym(rc, S->src[ph ? p->src : 0], 4, f->src);
  if (f->src >= 12) {
    if (fl_bit(rc, &S->srxv[f->src == 12], ph && f->srx == p->srx))
      f->srx = p->srx;
    else f->srx = (u32) fl_raw(rc, f->srx, f->src == 12 ? 8 : 16);
  } else f->srx = 0;
  f->chc = (u8) fl_sym(rc, S->chc[ph ? p->chc : 0], 4, f->chc);
  f->ssc = (u8) fl_sym(rc, S->ssc[ph ? p->ssc : 0], 3, f->ssc);
  if (fl_bit(rc, &S->numok[f->strat], f->num == pn)) f->num = pn;
  else f->num = fl_raw(rc, f->num, 36);
  if (rc->d) {
    f->nch = fl_nch(f->chc);
    f->bps = fl_bps_of(f->ssc, S->si_bps);
    FATAL_UNLESS(f->bsc && f->src != 15 && f->nch && f->ssc != 3 &&
                 f->bps >= 4 && f->bps <= FL_MAXBPS && f->bs <= FL_MAXBS,
                 "corrupt FLAC frame header");
  }
}

void fl_side_frame(fl_side * S, fl_rc * rc, fl_blk * k) {
  fl_frame * f = &k->f;
  int c, t[FL_MAXCH], dec = rc->d != NULL;
  u32 n;
  FL_SITE(P_LHEAD);
  code_head(S, rc, f);
  FL_SITE(P_LSUB);
  for (c = 0; c < f->nch; c++) code_sub(S, rc, f, c);
  FL_SITE(P_LSUB);
  for (c = 0; c < f->nch; c++) {
    int fl = MIN(tz_floor(f, c), 25), cc = MIN(c, FL_MAXCH - 1),
        pt = MIN(S->pt[cc], 25);
    if (!dec) t[c] = tz_of(k->x[c], f->bs, f->bps);
    t[c] = (int) fl_sym(rc, S->tz[fl][pt], 5, (u32) t[c]);
    if (dec) FATAL_UNLESS(t[c] < f->bps, "corrupt FLAC sample shift");
    S->pt[cc] = t[c];
  }
  for (n = 0; n < f->bs; n++) {
    for (c = 0; c < f->nch; c++) {
      fl_hint h = map_hint(f, k, c, n);
      i32 x = fl_mdl_sample(S->m, rc, c, t[c], h, dec ? 0 : k->x[c][n],
                            f->bps);
      FATAL_UNLESS(dec || x == k->x[c][n], "internal: FLAC sample mismatch");
      k->x[c][n] = x;
    }
    if (dec) {
      if (f->chc < 8) for (c = 0; c < f->nch; c++) k->sig[c][n] = k->x[c][n];
      else {
        i32 l = k->x[0][n], r = k->x[1][n];
        switch (f->chc) {
        case FC_LS: k->sig[0][n] = l;  k->sig[1][n] = l - r;  break;
        case FC_RS: k->sig[0][n] = l - r;  k->sig[1][n] = r;  break;
        default: k->sig[0][n] = (i32) (((i64) l + r) >> 1);
                 k->sig[1][n] = l - r;
        }
      }
    }
  }
  for (c = 0; c < f->nch; c++) {
    fl_sub * s = f->sub + c;
    if (s->type < FT_FIXED) continue;
    if (dec)
      FATAL_UNLESS(fl_residual(s, k->sig[c], f->bs, k->res[c]),
                   "corrupt FLAC residual");
    FL_SITE(P_LRICE);
    code_rice(S, rc, k, c);
  }
  FL_SITE(P_LHEAD);
  if (!fl_bit(rc, &S->crc8[0], !f->bad8)) {
    f->bad8 = 1;  f->crc8 = (u8) fl_raw(rc, f->crc8, 8);
  } else f->bad8 = 0;
  if (!fl_bit(rc, &S->crc16[0], !f->bad16)) {
    f->bad16 = 1;  f->crc16 = (u16) fl_raw(rc, f->crc16, 16);
  } else f->bad16 = 0;
  S->pf = *f;  S->have = 1;
}

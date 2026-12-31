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

#include "flac/side.h"

typedef int64_t i64;

typedef struct { u32 z[2], s[2], b[32], m[32][2]; } gctx;

struct fl_side {
  fl_mdl * m;
  const fl_cfg * c;
  int si_bps, mn, mb;
  u32 strat[2], bsc[16][16], src[16][16], chc[16][16], ssc[8][8];
  u32 bsv[2], srxv[2], numok[2], crc8[2], crc16[2];
  u32 typ[FL_MAXCH][4][4], ofix[6][8], olpc[33][32], wst[FL_MAXCH][32][32],
      csame[FL_MAXCH], prec[17][16], shf[17][32], tz[26][26][32],
      meth[2], po[16][16], rk[2][32][3][32], escw[2];
  gctx cv, cf[2][8];
  uint64_t sums[1 << FL_MAXPO];
  fl_frame pf;
  int have, pt[FL_MAXCH], ptw[FL_MAXCH];
  u32 tw[FL_MAXCH][8][8];
  i32 pcv[FL_MAXCH];
};

fl_side * fl_side_new(int cfg, int nch, int si_bps) {
  fl_side * S = xcalloc(1, sizeof *S);
  S->c = fl_cfg_of(cfg);
  S->mn = CLAMP(nch, 1, FL_MAXCH);
  S->mb = CLAMP(si_bps, 4, FL_MAXBPS);
  S->m = fl_mdl_new(S->c, S->mn, S->mb);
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
  if (c->d) FATAL_UNLESS(a - (u32) neg <= INT32_MAX, "corrupt FLAC number");
  return neg ? -(i32) (a - 1) - 1 : (i32) a;
}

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

static INLINE void pair_hint(const fl_frame * f, const fl_blk * k, u32 n,
                             fl_hint * h, i64 * pr) {
  i64 a = 0, b = 0;
  int ha = sub_hint(f->sub, k->sig[0], n, &a),
      hb = sub_hint(f->sub + 1, k->sig[1], n, &b);
  pr[0] = a;  pr[1] = b;
  h[0].on = MIN(ha, hb);
  switch (f->chc) {
  case FC_LS: h[0].on = ha;  h[0].v = a;  h[1].on = hb;  h[1].v = b;  break;
  case FC_RS: h[0].v = a + b;  h[1].on = ha;  h[1].v = a;  break;
  default: h[0].v = (a * 2 + (b & 1) + b) >> 1;  h[1].on = hb;  h[1].v = b;
  }
}

static INLINE void put_res(const fl_blk * k, int c, u32 n, i64 p) {
  int w = k->f.sub[c].wasted;
  i64 e = (k->sig[c][n] >> w) - (p >> w);
  if (UNLIKELY(e < -(i64) INT32_MAX || e > INT32_MAX))
    FATAL("corrupt FLAC residual");
  k->res[c][n] = (i32) e;
}

static int left_floor(const fl_frame * f) {
  int w0 = f->sub[0].wasted, w1 = f->sub[1].wasted;
  return f->chc == FC_LS ? w0 : f->chc == FC_RS ? MIN(w0, w1)
       : w1 ? MIN(w0, w1 - 1) : 0;
}

static void left_right(const fl_frame * f, i32 a, i32 b, i32 * l, i32 * r) {
  switch (f->chc) {
  case FC_LS: *l = a;  *r = a - b;  break;
  case FC_RS: *l = a + b;  *r = b;  break;
  default: *l = (i32) (((i64) a * 2 + (b & 1) + b) >> 1);  *r = *l - b;
  }
}

static int twin_of(const fl_blk * k, int c) {
  int j;
  Fj(c, if (!memcmp(k->sig[j], k->sig[c], k->f.bs * sizeof (i32))) return j + 1);
  return 0;
}

static int tz_of(const i32 * x, u32 bs, int bps) {
  u32 o = 0, i;
  int t = 0;
  Fi(bs, o |= (u32) x[i]);
  while (t < bps - 1 && !(o >> t & 1)) t++;
  return t;
}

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
    s->coef[j] = (i32) ((u32) pr + (u32) gnum(rc, &S->cf[have][MIN(j, 7)], 0,
                                              s->coef[j] - (i32) pr));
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
  int c, g, j, ng, nc, c0, st, sd, t[FL_MAXCH], bps[FL_MAXCH], tw[FL_MAXCH], kn[FL_MAXCH],
      skip[FL_MAXCH], gn[FL_MAXCH], gc[FL_MAXCH], rd[FL_MAXCH],
      dec = rc->d != NULL;
  u32 n, i;
  fl_group_fn * fn;
  FL_SITE(P_LHEAD);
  code_head(S, rc, f);
  if (f->nch != S->mn || f->bps != S->mb) {
    fl_mdl_free(S->m);
    S->mn = f->nch;  S->mb = f->bps;
    S->m = fl_mdl_new(S->c, S->mn, S->mb);
  }
  FL_SITE(P_LSUB);
  for (c = 0; c < f->nch; c++) code_sub(S, rc, f, c);
  FL_SITE(P_LSUB);
  st = f->chc >= 8;
  sd = f->chc != FC_RS;
  for (c = 0; c < f->nch; c++) {
    int cc = MIN(c, FL_MAXCH - 1);
    tw[c] = 0;
    if (st || !c) continue;
    if (!dec) tw[c] = twin_of(k, c);
    tw[c] = (int) fl_sym(rc, S->tw[cc][S->ptw[cc]], 3, (u32) tw[c]);
    if (dec) FATAL_UNLESS(tw[c] <= c && (!tw[c] || !tw[tw[c] - 1]),
                          "corrupt FLAC twin channel");
    S->ptw[cc] = tw[c];
  }
  for (c = 0; c < f->nch; c++) {
    const fl_sub * s = f->sub + (st && c ? sd : c);
    int fl = MIN(st && !c ? left_floor(f) : s->wasted, 25),
        cc = MIN(c, FL_MAXCH - 1), pt = MIN(S->pt[cc], 25);
    bps[c] = f->bps + (st && c);
    kn[c] = st ? f->sub[0].type == FT_CONST && f->sub[1].type == FT_CONST
               : tw[c] || s->type == FT_CONST;
    t[c] = 0;
    if (kn[c]) continue;
    if (!dec) t[c] = tz_of(!st ? k->sig[c] : c ? k->sig[sd] : k->x[0], f->bs,
                           bps[c]);
    t[c] = (int) fl_sym(rc, S->tz[fl][pt], 5, (u32) t[c]);
    if (dec) FATAL_UNLESS(t[c] < bps[c], "corrupt FLAC sample shift");
    S->pt[cc] = t[c];
  }
  ng = fl_mdl_groups(S->m);
  fn = fl_mdl_fn(S->m);
  for (g = 0; g < ng; g++) {
    nc = gn[g] = fl_mdl_span(S->m, g, &c0);
    gc[g] = c0;
    skip[g] = kn[c0] && (nc == 1 || kn[c0 + 1]);
    for (c = c0; c < c0 + nc; c++)
      rd[c] = dec && !skip[g] && !tw[c] && f->sub[c].type >= FT_FIXED &&
              f->sub[c].order;
    if (!skip[g] || !dec) continue;
    for (c = c0; c < c0 + nc; c++) {
      const fl_sub * s = f->sub + c;
      i32 cv = (i32) ((u32) s->cval << s->wasted);
      if (s->type == FT_CONST && !tw[c]) Fi(f->bs, k->sig[c][i] = cv);
    }
  }
  for (n = 0; n < f->bs; n++)
    for (g = 0; g < ng; g++) {
      fl_hint h[2];
      i64 pr[2];
      i32 v[2];
      if (skip[g]) continue;
      nc = gn[g];  c0 = gc[g];
      if (st) {
        v[0] = dec ? 0 : k->x[0][n];  v[1] = dec ? 0 : k->sig[sd][n];
        pair_hint(f, k, n, h, pr);
        fn(S->m, rc, g, 1, t, h, v, bps);
        if (UNLIKELY(!dec && (v[0] != k->x[0][n] || v[1] != k->sig[sd][n])))
          FATAL("internal: FLAC sample mismatch");
        if (dec) {
          i32 l = v[0], r = l - v[1];
          k->sig[sd][n] = v[1];
          k->sig[!sd][n] = f->chc == FC_LS ? l : f->chc == FC_RS ? r
                         : (i32) (((i64) l + r) >> 1);
          for (j = 0; j < 2; j++)
            if (rd[j] && n >= f->sub[j].order) put_res(k, j, n, pr[j]);
        }
        continue;
      }
      Fj(nc,
        int src = tw[c0 + j] - 1;
        h[j].v = 0;
        if (src >= c0) h[j].on = 2 | FL_HREL;
        else if (src >= 0) { h[j].on = 2;  h[j].v = k->sig[src][n]; }
        else h[j].on = sub_hint(f->sub + c0 + j, k->sig[c0 + j], n, &h[j].v);
        v[j] = dec ? 0 : k->sig[c0 + j][n]);
      fn(S->m, rc, g, 0, t + c0, h, v, bps + c0);
      Fj(nc,
        if (UNLIKELY(!dec && v[j] != k->sig[c0 + j][n]))
          FATAL("internal: FLAC sample mismatch");
        k->sig[c0 + j][n] = v[j];
        if (rd[c0 + j] && n >= f->sub[c0 + j].order)
          put_res(k, c0 + j, n, h[j].v));
    }
  for (g = 0; g < ng; g++) {
    i32 l, r;
    if (!skip[g]) continue;
    nc = gn[g];  c0 = gc[g];
    if (dec) Fj(nc, if (tw[c0 + j])
      memcpy(k->sig[c0 + j], k->sig[tw[c0 + j] - 1], f->bs * sizeof (i32)));
    if (st) {
      left_right(f, k->sig[0][0], k->sig[1][0], &l, &r);
      fl_mdl_skip(S->m, g, &l, &r, f->bs, 0);
    } else fl_mdl_skip(S->m, g, k->sig[c0], k->sig[c0 + nc - 1], f->bs, 1);
  }
  for (c = 0; c < f->nch; c++) {
    fl_sub * s = f->sub + c;
    if (s->type < FT_FIXED) continue;
    if (dec && !rd[c])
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

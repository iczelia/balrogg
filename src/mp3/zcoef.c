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

#define NLINES    576
#define BV_MAX    288
#define MAG_MAX   8206

#define SSE_OFFSET     0x2000
#define SSE_INIT_COUNT 50

typedef struct { sse_node * lo;  u32 frac;  i32 code, upd; } sse_at;

static INLINE sse_at sse_get(const ctr * pc, sse_node * s, int intervals) {
  u32 pos = (u32) pc->p * (u32) intervals, frac = pos & 0x7fff;
  sse_node * lo = &s[(i32) pos >> 15];
  i32 p = ((i32) ((u32) lo[1].prob * frac + (0x8000 - frac) * (u32) lo->prob)
           >> 15) - SSE_OFFSET;
  sse_at a;
  a.lo = lo;  a.frac = frac;
  if (p <= 0)           { a.code = 1;  a.upd = 0; }
  else if (p >= 0x8000) { a.code = 0x7fff;  a.upd = 0x8000; }
  else                  a.code = a.upd = p;
  return a;
}

static INLINE void sse_put(sse_at a, int bit, rate_tab sse_rates) {
  sse_node * lo = a.lo, * hi = lo + 1;
  u32 n = lo->count, rate = sse_rates[n];
  lo->count = (u16) MIN(n + 1, (u32) sse_rates[0]);
  i32 target = (i32) ((u32) a.upd * (0x8000u - rate)) >> 15;
  if (bit == 0) target += (i32) rate;
  i32 d = (i32) lo->prob - (i32) hi->prob;
  i32 dlo = (i32) (a.frac * (u32) d + 0x7fff) >> 15;
  lo->prob = (u16) (target + dlo + SSE_OFFSET);
  hi->prob = (u16) (target - (d - dlo) + SSE_OFFSET);
}

static INLINE int sse_code_bit(rcoder * rc, ctr * pc, sse_node * s,
                               int intervals, int bit, rate_tab rates,
                               u32 bias, rate_tab sse_rates) {
  sse_at a = sse_get(pc, s, intervals);
  bit = rc_bit(rc, (u32) a.code, bit);
  sse_put(a, bit, sse_rates);
  counter_update(pc, bit, rates, bias);
  return bit;
}

static INLINE int sse_code_mix(rcoder * rc, ctr * pc, sse_node * s,
                               int intervals, int bit, rate_tab rates,
                               u32 bias, rate_tab sse_rates, ctr * c2,
                               rate_tab rates2, mix2 * x) {
  sse_at a = sse_get(pc, s, intervals);
  bit = mix_code(rc, (u32) a.code, c2, x, bit);
  sse_put(a, bit, sse_rates);
  counter_update(pc, bit, rates, bias);
  counter_update(c2, bit, rates2, ZC_BIAS2);
  return bit;
}

static void sse_init(sse_node * s, sz count, int intervals) {
  sz i;
  Fi(count,
    s[i].count = SSE_INIT_COUNT;
    s[i].prob = (u16) (SSE_OFFSET +
                       (int) (i % (sz) (intervals + 1)) * 0x8000 / intervals));
}

#define SSE_INIT(arr, intervals)                                               \
  sse_init((sse_node *) (arr), sizeof(arr) / sizeof(sse_node), intervals)

#define COUNTERS_INIT_ROWS(arr, rows, shift)                                   \
  counters_init((ctr *) (arr), ((((sz) (rows) - 1) >> (shift)) + 1) *          \
                               (sizeof(arr) / sizeof(ctr) / (rows)))

typedef struct {
  const i16 * st;
  int cls;
  i32 nz, nz1;
} line_state;

static INLINE i32 sgn3(i32 v) { return v == 0 ? 0 : v > 0 ? 1 : 2; }

static void granule_steps(const mp3_frame * f, int gr, int ch, i16 * st) {
  static const u8 PRETAB[22] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                1, 1, 1, 1, 2, 2, 3, 3, 3, 2, 0};
  const granule * g = &f->gr[gr][ch];
  const u16 * sf = f->scalefac[gr][ch];
  const u16 * bound = long_band_bounds(f->header);
  int mpeg1 = (int) hdr_mpeg1(f->header), mult = 2 * (1 + g->scalefac_scale);
  int is = (hdr_mode_ext(f->header) & HDR_MODE_EXT_IS) && ch == 1;
  int pre = mpeg1 ? g->preflag : g->scalefac_compress >= 500 && !is;
  const u8 * width = mp3_short_width[mp3_short_row[hdr_rate_index(f->header)]];
  i32 k = 0, nlong = 22;
  int i;

  if (g->block_type == BLOCK_SHORT)
    nlong = g->mixed_block ? (mpeg1 ? 8 : 6) : 0;
  for (int b = 0; b < nlong && k < NLINES; b++)
    for (i32 v = g->global_gain -
                 mult * ((b < 21 ? sf[b] : 0) + (pre ? PRETAB[b] : 0));
         k < bound[b + 1] && k < NLINES; k++)
      st[k] = (i16) v;
  for (int b = nlong ? 3 : 0; b < 13 && k < NLINES; b++)
    Fi(3,
      i32 e = mpeg1 ? SCF_SHORT + b * 3 + i
                    : (nlong ? 6 + (b - 3) * 3 + i : b * 3 + i);
      i32 v = g->global_gain - 8 * g->subblock_gain[i] -
              mult * (b < 12 && e < MP3_SCF_COUNT ? sf[e] : 0);
      for (i32 j = 0; j < width[b] && k < NLINES; j++, k++) st[k] = (i16) v);
  for (; k < NLINES; k++) st[k] = (i16) g->global_gain;
}

static u32 pow43[MAG_MAX + 2];

static void pow43_init(void) {
  for (u32 x = 0; x <= MAG_MAX + 1; x++) {
    u64 t = (u64) x * x * x * x * 512, r = 0;
    for (int b = 63; b >= 0; b -= 3) {
      r <<= 1;
      u64 c = 3 * r * (r + 1) + 1;
      if ((t >> b) >= c) { t -= c << b;  r++; }
    }
    pow43[x] = (u32) r;
  }
}

#include "mp3/zline.c"

#define NZ_TREE_ROOT 0x400

static i32 code_nz_tree(rcoder * rc, ctr * nodes, sse_node (*sse)[4][6],
                        u8 * hist, i32 val, i32 lo, u32 bias,
                        rate_tab sse_rates, ctr * t2, mix2 * mx) {
  u32 v = 0;
  for (int i = 9; i >= 0; i--) {
    int bit = tree_forced_bit(v, i, lo, NLINES + 1);
    if (bit < 0) {
      u32 node = (v + NZ_TREE_ROOT) >> (i + 1);
      if (t2)
        bit = sse_code_mix(rc, &nodes[node], sse[node][hist[node] & 3], 5,
                           (val >> i) & 1, rates_w20, bias, sse_rates,
                           &t2[node], rates_w40, &mx[i]);
      else
        bit = sse_code_bit(rc, &nodes[node], sse[node][hist[node] & 3], 5,
                           (val >> i) & 1, rates_w20, bias, sse_rates);
      hist[node] = (u8) (hist[node] * 2 + bit);
    }
    v |= (u32) bit << i;
  }
  return (i32) v;
}

static i32 code_big_values(model * m, i32 nz1, i32 nz, i32 bv) {
  coef_model * cm = &m->coef;
  rcoder * rc = &m->rc;
  i32 est = (nz1 + 1) / 2, lim = MIN((nz + 1) / 2, est + 2);

  if (code_bit(rc, &cm->bv_escape, bv < est || bv > lim, rates_w999, 16))
    return (i32) code_tree_lt(rc, cm->bv_tree, 9, (u32) bv, BV_MAX + 1,
                              rates_w250, 32);
  for (int i = 0; i < 2 && est < lim; i++, est++)
    if (code_bit(rc, &cm->bv_is_est[i], bv == est, rates_w250, 32)) break;
  return est;
}

static void code_extent(model * m, line_state * ls, int gr, int ch) {
  coef_model * cm = &m->coef;
  const i16 * coef = m->frame.coef[gr][ch];
  granule * g = &m->frame.gr[gr][ch];
  int cls = ls->cls;
  i32 nz, nz1;

  for (nz = NLINES; nz > 0 && coef[nz - 1] == 0; nz--);
  for (nz1 = nz; nz1 > 0 && ABS(coef[nz1 - 1]) <= 1; nz1--);

  zc_model * z = &m->zc;
  int ext = (z->opt & MP3Z_EXT) != 0;
  if (!z->nz_ready[cls]) {
    COUNTERS_INIT_ROWS(cm->nz1_tree[cls], NZ_CTX, z->nzshift);
    COUNTERS_INIT_ROWS(cm->nz_tree[cls], NZ_CTX, z->nzshift);
    SSE_INIT(cm->nz1_sse[cls], 5);  SSE_INIT(cm->nz_sse[cls], 5);
    z->nz_ready[cls] = 1;
  }
  if (ext) {
    int r1 = z->nz1_prev[ch] / 16, r = z->nz_prev[ch] / 16;
    if (!(z->ext_ready[ch][0] >> r1 & 1)) {
      COUNTERS_INIT(z->nz1_2[ch][r1]);
      z->ext_ready[ch][0] |= (u64) 1 << r1;
    }
    if (!(z->ext_ready[ch][1] >> r & 1)) {
      COUNTERS_INIT(z->nz_2[ch][r]);
      z->ext_ready[ch][1] |= (u64) 1 << r;
    }
  }
  nz1 = code_nz_tree(&m->rc, cm->nz1_tree[cls][(cm->prev_nz1[cls] / 48) >>
                                               m->zc.nzshift],
                     cm->nz1_sse[cls], cm->nz1_hist[cls], nz1, -1, 0x1364,
                     rates_w120, ext ? z->nz1_2[ch][z->nz1_prev[ch] / 16] : NULL,
                     z->nzm[0]);
  nz = code_nz_tree(&m->rc, cm->nz_tree[cls][(cm->prev_nz[cls] / 48) >>
                                             m->zc.nzshift],
                    cm->nz_sse[cls], cm->nz_hist[cls], nz, nz1 - 1, 0x1000,
                    rates_w150, ext ? z->nz_2[ch][z->nz_prev[ch] / 16] : NULL,
                    z->nzm[1]);
  cm->prev_nz[cls] = ls->nz = nz;  cm->prev_nz1[cls] = ls->nz1 = nz1;
  z->nz_prev[ch] = nz;  z->nz1_prev[ch] = nz1;
  g->big_values = code_big_values(m, nz1, nz, g->big_values);
}

static void repeat_extent(model * m, line_state * ls, int gr) {
  coef_model * cm = &m->coef;
  int cls = ls[1].cls;
  m->frame.gr[gr][1].big_values = m->frame.gr[gr][0].big_values;
  ls[1].nz = ls[0].nz;  ls[1].nz1 = ls[0].nz1;
  cm->prev_nz[cls] = m->zc.nz_prev[1] = ls[1].nz;
  cm->prev_nz1[cls] = m->zc.nz1_prev[1] = ls[1].nz1;
}

#define WS_REGION0       7
#define WS_REGION0_SHORT 5
#define WS_REGION1       22

static int best_table(const i16 * coef, i32 lo, i32 hi) {
  i32 mx = 0, best = 99999, sum[3] = {0, 0, 0};
  int sel = 0, i;

  for (i32 k = lo; k < hi; k++) mx = MAX(mx, ABS(coef[k]));
  if (mx >= 16) mx = (i32) blr_ilog((u32) (mx - 15)) + 15;

  const u8 * c = huff_candidates[mx];
  const u8 * b0 = huff_pair_bits[c[0]], * b1 = huff_pair_bits[c[1]];
  const u8 * b2 = huff_pair_bits[c[2]];
  for (i32 k = lo; k < hi; k += 2) {
    u32 q = huff_pair_index(coef + k);
    sum[0] += b0[q];  sum[1] += b1[q];  sum[2] += b2[q];
  }
  Fi(3,
    int tab = c[i];
    if (tab == 0) break;
    if (tab == 4 || tab == 14) sum[i] = 0;
    if (sum[i] < best) { best = sum[i];  sel = tab; });
  return sel;
}

static void code_region_counts(model * m, granule * g, int ch) {
  coef_model * cm = &m->coef;

  if (g->window_switching != 0) {
    int lsf_short = !hdr_mpeg1(m->frame.header) && g->block_type == BLOCK_SHORT;
    g->region0_count = lsf_short ? WS_REGION0_SHORT : WS_REGION0;
    g->region1_count = WS_REGION1;
  } else if (m->zc.opt & MP3Z_EXT) {
    zc_model * z = &m->zc;
    const u16 * bound = long_band_bounds(m->frame.header);
    i32 b = 0;
    while (b < 22 && (i32) bound[b + 1] <= g->big_values * 2) b++;
    g->region0_count = (i32) tree_mix(&m->rc, cm->region0[ch], z->r0_2[b],
                                      &z->rm[0], 4, (u32) g->region0_count,
                                      16, rates_w20, 16, rates_w20);
    g->region1_count = (i32) tree_mix(&m->rc,
                                      cm->region1[g->region0_count][ch],
                                      z->r1_2[b][g->region0_count], &z->rm[1],
                                      3, (u32) g->region1_count, 8, rates_w28,
                                      16, rates_w20);
  } else {
    g->region0_count = (i32) code_tree_lt(
        &m->rc, cm->region0[ch], 4, (u32) g->region0_count, 16, rates_w20, 16);
    g->region1_count =
        (i32) code_tree_lt(&m->rc, cm->region1[g->region0_count][ch], 3,
                           (u32) g->region1_count, 8, rates_w28, 16);
  }
}

static void code_regions(model * m, int gr, int ch) {
  coef_model * cm = &m->coef;
  granule * g = &m->frame.gr[gr][ch];
  const i16 * coef = m->frame.coef[gr][ch];

  code_region_counts(m, g, ch);

  regions r = granule_regions(m->frame.header, g);
  i32 start[4] = {0, r.end0, r.end1, r.big_end};
  i32 j;

  Fj(3 - g->window_switching,
    int sel = best_table(coef, start[j], start[j + 1]);
    g->table_select[j] =
        (i32) code_tree_lt(&m->rc, cm->table_select[sel][j], 5,
                           (u32) g->table_select[j], 32, rates_w20, 2));
}

static int coef_class(u32 header, int ch, int short_blocks) {
  if (hdr_mode(header) == 1) {
    u32 ext = hdr_mode_ext(header);
    if (ext == 2)
      return short_blocks + (ch == 1 ? 6 : 0);
    if (ext != 0)
      return short_blocks * 2 + ch + 2;
  }
  return short_blocks;
}

void coef_model_code(model * m) {
  mp3_frame * f = &m->frame;
  int ngr = hdr_granules(f->header), nch = hdr_channels(f->header);
  line_state ls[2][2];
  i16 st[2][2][NLINES];
  int i, j;

  memset(ls, 0, sizeof ls);
  Fi(ngr,
    Fj(nch,
      granule_steps(f, i, j, st[i][j]);
      ls[i][j].st = st[i][j];
      ls[i][j].cls =
          coef_class(f->header, j, f->gr[i][j].block_type == BLOCK_SHORT);
      if (j == 1 && m->zc.dup[i]) repeat_extent(m, ls[i], i);
      else code_extent(m, &ls[i][j], i, j)));

  Fi(ngr,
    Fj(nch,
      if (j == 1 && m->zc.dup[i]) line_repeat(m, &ls[i][1], i);
      else line_code(m, &ls[i][j], i, j)));

  Fi(ngr,
    Fj(nch,
      granule * g = &f->gr[i][j];
      if (j == 1 && m->zc.dup[i]) {
        g->region0_count = f->gr[i][0].region0_count;
        g->region1_count = f->gr[i][0].region1_count;
        memcpy(g->table_select, f->gr[i][0].table_select,
               sizeof g->table_select);
      } else
        code_regions(m, i, j)));
}

static void coef_lines_init(model * m) {
  m->coef.line = xmalloc(sizeof *m->coef.line);
  line_init(m->coef.line, MP3Z_NCTX(m->zc.opt));
}

int coef_model_init(model * m) {
  coef_model * cm = &m->coef;

  MIX_INIT(m->zc.nzm);  MIX_INIT(m->zc.rm);

  COUNTERS_INIT(cm->region0);
  COUNTERS_INIT(cm->region1);
  COUNTERS_INIT(cm->table_select);
  memset(cm->nz1_hist, 0, sizeof cm->nz1_hist);
  memset(cm->nz_hist, 0, sizeof cm->nz_hist);
  counters_init(&cm->bv_escape, 1);
  COUNTERS_INIT(cm->bv_tree);
  COUNTERS_INIT(cm->bv_is_est);
  memset(cm->prev_nz, 0, sizeof cm->prev_nz);
  memset(cm->prev_nz1, 0, sizeof cm->prev_nz1);

  return 0;
}

void coef_model_free(model * m) {
  xfree(m->coef.line);
  m->coef.line = NULL;
}

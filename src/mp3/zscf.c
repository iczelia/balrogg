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

#define SCF_W0 4000

#define LONG_BANDS        21
#define SHORT_BANDS       12
#define MIXED_LONG_BANDS  8
#define MIXED_FIRST_SHORT 3
#define SLEN1_LONG        11
#define SLEN1_SHORT       6

static int long_coded(const granule * g, int sfb) {
  return g->block_type != BLOCK_SHORT ||
         (g->mixed_block && sfb < MIXED_LONG_BANDS);
}

void scf_code(model * m, int gr, int ch, int base, int k, u32 slen) {
  zc_model * z = &m->zc;
  granule * g = &m->frame.gr[gr][ch];
  u16 * sf = m->frame.scalefac[gr][ch] + base;
  int set = base != 0, d = set ? 3 : 1, i;
  const u8 * last = z->scf_prev[set][ch], * sf0 = z->scf_prev[set][0];
  i32 mult = 2 * (1 + g->scalefac_scale);
  i32 band = set ? k / 3 : k % LONG_BANDS, prev = k >= d ? sf[k - d] : 0;
  i32 old = last[k], o = ch ? MIN(sf0[k], 15) : 0;
  i32 od = ch && k >= d ? CLAMP(prev - sf0[k - d], -2, 2) + 2 : 0;
  i32 pd = k >= d ? CLAMP(prev - last[k - d], -3, 3) + 3 : 3;
  i32 same = (g->global_gain - z->scf_step[set][ch][k] + mult / 2) / mult;
  u32 v = 0, n = 1;

  if (slen == 0) { sf[k] = 0;  return; }
  prev = MIN(prev, 15);  old = MIN(old, 15);  same = CLAMP(same, -1, 16) + 1;
  i16 (*w)[LN_LANES] = z->scfw[ch * (SCF_SETS / 2) + (int) slen - 1];
  ctr * c0 = z->scfc[0][((i32) slen * 16 + prev) * LONG_BANDS + band];
  ctr * c1 = z->scfc[1][(ch ? o * 5 + od : 80) * LONG_BANDS + band];
  ctr * c2 = z->scfc[2][(same * 7 + pd) * 16 + prev];
  ctr * c3 = z->scfc[3][(same * 18 + old) * 5 + od];
  for (i = (int) slen - 1; i >= 0; i--) {
    vec x = v_setr16(line_st(c0 + n), line_st(c1 + n), line_st(c2 + n),
                     line_st(c3 + n), LN_BIAS, 0, 0, 0);
    int bit = line_mix(&m->rc, w[n], NULL, NULL, x, sf[k] >> i & 1);
    line_count4(c0 + n, c1 + n, c2 + n, c3 + n, bit);
    v = v * 2 + (u32) bit;
    n = (n * 2 + (u32) bit) & ((1 << SCF_BITS) - 1);
  }
  sf[k] = (u16) v;
  g->part2_length += (i32) slen;
}

void scf_note(model * m, int gr, int ch, int base, int n) {
  const granule * g = &m->frame.gr[gr][ch];
  i32 mult = 2 * (1 + g->scalefac_scale);
  int set = base != 0, i;
  Fi(SCF_MAX,
    int v = i < n ? m->frame.scalefac[gr][ch][base + i] : 0;
    m->zc.scf_prev[set][ch][i] = (u8) v;
    m->zc.scf_step[set][ch][i] = (i16) (g->global_gain - mult * v));
}

static void code_short(model * m, int gr, int ch) {
  granule * g = &m->frame.gr[gr][ch];
  u16 * sf = m->frame.scalefac[gr][ch] + SCF_SHORT;
  u32 slen1 = (u32) mp3_slen1[g->scalefac_compress];
  u32 slen2 = (u32) mp3_slen2[g->scalefac_compress];
  int k = 0;

  if (g->mixed_block) {
    for (; k < MIXED_LONG_BANDS; k++) scf_code(m, gr, ch, 0, k, slen1);
    for (k = 0; k < MIXED_FIRST_SHORT * 3; k++) sf[k] = 0;
  }
  for (; k < SHORT_BANDS * 3; k++)
    scf_code(m, gr, ch, SCF_SHORT, k, k < SLEN1_SHORT * 3 ? slen1 : slen2);
  scf_note(m, gr, ch, SCF_SHORT, SHORT_BANDS * 3);
}

static void code_long(model * m, int gr, int ch) {
  mp3_frame * f = &m->frame;
  granule * g = &f->gr[gr][ch];
  u32 slen1 = (u32) mp3_slen1[g->scalefac_compress];
  u32 slen2 = (u32) mp3_slen2[g->scalefac_compress];
  int i;

  Fi(4,
    int lo = mp3_scfsi_band[i], hi = mp3_scfsi_band[i + 1];
    for (int k = lo; k < hi; k++)
      if (gr == 1 && f->scfsi[ch][i])
        f->scalefac[1][ch][k] =
            long_coded(&f->gr[0][ch], k) ? f->scalefac[0][ch][k] : 0;
      else
        scf_code(m, gr, ch, 0, k, k < SLEN1_LONG ? slen1 : slen2));
  scf_note(m, gr, ch, 0, LONG_BANDS);
}

void scf_model_code(model * m) {
  mp3_frame * f = &m->frame;
  int nch = hdr_channels(f->header), i, j;

  Fi(2,
    Fj(nch,
      granule * g = &f->gr[i][j];
      g->part2_length = 0;
      if (j == 1 && m->zc.dup[i]) {
        memcpy(f->scalefac[i][1], f->scalefac[i][0], sizeof f->scalefac[i][0]);
        g->part2_length = f->gr[i][0].part2_length;
        scf_note(m, i, 1, 0, LONG_BANDS);
      } else if (g->block_type == BLOCK_SHORT)
        code_short(m, i, j);
      else
        code_long(m, i, j)));
}

void scf_model_init(model * m) {
  ctr * c = &m->zc.scfc[0][0][0];
  i16 * w = &m->zc.scfw[0][0][0];
  sz i;
  Fi(sizeof m->zc.scfc / sizeof *c, c[i].p = LN_P0;  c[i].n = LN_RATE0);
  Fi(sizeof m->zc.scfw / sizeof *w, w[i] = SCF_W0);
}

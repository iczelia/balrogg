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

#define PARTITIONS 4

static u32 lsf_slen(const model * m, int ch, i32 sfc) {
  if ((hdr_mode_ext(m->frame.header) & HDR_MODE_EXT_IS) && ch == 1)
    return lsf_slen_is_tab[sfc >> 1];
  return lsf_slen_tab[sfc];
}

static const u8 * lsf_partitions(const granule * g, u32 slen) {
  int kind = g->block_type == BLOCK_SHORT ? (g->mixed_block == 0 ? 1 : 2) : 0;
  return &mp3_lsf_nr[((slen >> 12) & 7) * PARTITIONS + kind * 24];
}

void lsf_scf_model_code(model * m) {
  mp3_frame * f = &m->frame;
  int nch = hdr_channels(f->header), i, j;

  Fj(nch,
    granule * g = &f->gr[0][j];
    u32 slen = lsf_slen(m, j, g->scalefac_compress);
    const u8 * nr_sfb = lsf_partitions(g, slen);
    int k = 0;

    g->part2_length = 0;
    if (j == 1 && m->zc.dup[0]) {
      memcpy(f->scalefac[0][1], f->scalefac[0][0], sizeof f->scalefac[0][0]);
      g->part2_length = f->gr[0][0].part2_length;
      k = SCF_MAX;
    } else
      for (int part = 0; part < PARTITIONS; part++, slen >>= 3)
        Fi(nr_sfb[part], scf_code(m, 0, j, 0, k++, slen & 7));
    scf_note(m, 0, j, 0, k));
}

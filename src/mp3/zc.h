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

#ifndef MP3_ZC_H
#define MP3_ZC_H

#include "mp3/zrc.h"
#include "mp3/z.h"
#include "coder/acm.h"

#define ZC_GG_MID 8
#define ZC_GG_ESC 17

typedef struct {
  i32 w[3];
} mix2;

#define MIX_LR   6
#define ZC_BIAS2 16

static INLINE void mix_init(mix2 * x, sz count) {
  sz i;
  Fi(count, x[i].w[0] = 65536;  x[i].w[1] = 0;  x[i].w[2] = 0);
}

#define MIX_INIT(arr) mix_init((mix2 *) (arr), sizeof(arr) / sizeof(mix2))

static INLINE int mix_code(rcoder * rc, u32 p0, const ctr * c2, mix2 * x,
                           int bit) {
  i32 x0 = acm_str[(0x8000 - p0) >> 3], x1 = acm_str[(0x8000 - c2->p) >> 3];
  i32 dot = (i32) (((i64) x->w[0] * x0 + (i64) x->w[1] * x1 +
                    (i64) x->w[2] * 256) >> 16);
  i32 pm = acm_squash(MIN(dot, 2047)), pc0 = 0x8000 - pm * 8;
  bit = rc_bit(rc, (u32) CLAMP(pc0, 1, 0x7fff), bit);
  i32 err = ((bit ? 4095 : 0) - pm) * MIX_LR;
  x->w[0] = acm_wadd(x->w[0], (x0 * err) >> 14);
  x->w[1] = acm_wadd(x->w[1], (x1 * err) >> 14);
  x->w[2] = acm_wadd(x->w[2], (256 * err) >> 14);
  return bit;
}

static INLINE u32 tree_mix(rcoder * rc, ctr * nodes, ctr * c2, mix2 * x,
                           int nbits, u32 val, i32 hi, rate_tab rates,
                           u32 bias, rate_tab rates2) {
  u32 v = 0;
  for (int i = nbits - 1; i >= 0; i--) {
    int bit = tree_forced_bit(v, i, -1, hi);
    if (bit < 0) {
      u32 node = (v + (1u << nbits)) >> (i + 1);
      bit = mix_code(rc, nodes[node].p, &c2[node], x, ((i32) val >> i) & 1);
      counter_update(&nodes[node], bit, rates, bias);
      counter_update(&c2[node], bit, rates2, ZC_BIAS2);
    }
    v |= (u32) bit << i;
  }
  return v;
}

#define SCF_CTX  4
#define SCF_ROWS 2048
#define SCF_SETS 10
#define SCF_BITS 4
#define SCF_MAX  40

typedef struct {
  u32 opt;
  u8 nz_ready[COEF_CLASSES];
  u8 anc_ready[128];
  u64 ext_ready[2][2];
  int nzshift;

  ctr gg_tree[2][5][2][32];
  i32 gg_prev[2];
  i32 gg_diff[2];
  i32 ws_prev[2];

  ctr bitrate[16][16];
  ctr mode_ext[4][4];
  ctr sfc[2][16][16];
  u32 hdr_prev;
  i32 sfc_prev[2];

  ctr free_same;
  i32 free_last;

  ctr scfc[SCF_CTX][SCF_ROWS][1 << SCF_BITS];
  i16 scfw[SCF_SETS][1 << SCF_BITS][8];
  u8 scf_prev[2][2][SCF_MAX];
  i16 scf_step[2][2][SCF_MAX];

  ctr dup_flag[2];
  int dup[2];
  int dup_last;
  i32 gg_old0;

  ctr nz1_2[2][37][1024];
  ctr nz_2[2][37][1024];
  mix2 nzm[2][10];
  i32 nz1_prev[2], nz_prev[2];
  ctr r0_2[23][16];
  ctr r1_2[23][16][8];
  mix2 rm[2];
} zc_model;

#endif

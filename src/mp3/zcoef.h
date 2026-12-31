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

#ifndef MP3_ZCOEF_H
#define MP3_ZCOEF_H

#include "mp3/zrc.h"

typedef struct {
  u16 count;
  u16 prob;
} sse_node;

#define COEF_CLASSES 8
#define NZ_CTX       13
#define NZ_NODES     800

typedef struct line_eng line_eng;

typedef struct {
  ctr region0[2][16];
  ctr region1[16][2][8];
  ctr table_select[32][3][32];

  ctr nz1_tree[COEF_CLASSES][NZ_CTX][NZ_NODES];
  sse_node nz1_sse[COEF_CLASSES][NZ_NODES][4][6];
  u8 nz1_hist[COEF_CLASSES][NZ_NODES];
  ctr nz_tree[COEF_CLASSES][NZ_CTX][NZ_NODES];
  sse_node nz_sse[COEF_CLASSES][NZ_NODES][4][6];
  u8 nz_hist[COEF_CLASSES][NZ_NODES];

  ctr bv_escape;
  ctr bv_tree[512];
  ctr bv_is_est[2];

  i32 prev_nz[COEF_CLASSES];
  i32 prev_nz1[COEF_CLASSES];

  line_eng * line;
} coef_model;

#endif

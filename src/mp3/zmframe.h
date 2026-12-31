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

#ifndef MP3_ZMFRAME_H
#define MP3_ZMFRAME_H

#include "mp3/zrc.h"

typedef struct {
  ctr emphasis[4];
  ctr original[2];
  ctr copyright[2];
  ctr mode[4];
  ctr private_bit[2];
  ctr samplerate[4];
  ctr protection[2];
  ctr mpeg1[2];
  ctr not_mpeg25[2];
  ctr private_bits[32];

  ctr scfsi[2][2][2][4];
  ctr global_gain[256];
  ctr sfc_lsf[2][512];
  ctr window_switching[2][2];
  ctr preflag[16][2];
  ctr scalefac_scale[16][2][2];
  ctr count1table[2][2];
  ctr block_type[4];
  ctr mixed_block;
  ctr subblock_gain[3][8];

  runbit padding;
  runbit block_type_miss;
  u8 scfsi_prev[2][4];
  u8 scalefac_scale_prev[2][2];
  u8 block_switch;
} side_model;

typedef struct {
  ctr raw;
  ctr nonzero[2][2];
  ctr negative[2][2];
  ctr magnitude[2][2][2][4096];
} p23_model;

typedef struct {
  ctr mispredicted;
  ctr value[512];
} mdb_model;

#endif

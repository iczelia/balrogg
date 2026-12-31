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

#ifndef MP3_ZHDR_H
#define MP3_ZHDR_H

#include "mp3/zbase.h"
#include "mp3/zmodel.h"
#include "mp3/ztab.h"

typedef struct {
  model * model;
  ctr frame_flag;
  ctr literal[512];
  blr_file * in, * out;
  i32 nframes;
  i32 stored_nframes;
  long base;
} zctx;

void z_encoder_init(zctx * z, blr_file * mp3, blr_file * out, long at);
int z_decoder_init(zctx * z, blr_file * in, long at, blr_file * mp3,
                   u32 size);
int z_encoder_finish(zctx * z);
int z_decoder_finish(zctx * z);
void z_free(zctx * z);

i32 z_compress_frame(zctx * z);
i32 z_decompress_frame(zctx * z);

#endif

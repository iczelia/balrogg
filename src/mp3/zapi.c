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
#include "mp3/z.h"

static void zc_setup(zctx * z, unsigned opt) {
  zc_model * c = &z->model->zc;
  i32 n = z->model->file_size;
  c->opt = opt;
  c->nzshift = n < 262144 ? 2 : 0;
  if (opt & MP3Z_EXT) {
    COUNTERS_INIT(c->r0_2);  COUNTERS_INIT(c->r1_2);
  }
  coef_lines_init(z->model);
}

int mp3z_pack_stream(blr_file * in, blr_file * out, long at, unsigned opt) {
  zctx z;
  memset(&z, 0, sizeof z);
  z_encoder_init(&z, in, out, at);
  if (!z.model->file_size) { z_free(&z);  return 1; }
  zc_setup(&z, opt);
  while (z_compress_frame(&z)) blr_progress_update((sz) z.model->in_pos);
  return z_encoder_finish(&z) ? 2 : 0;
}

int mp3z_unpack_stream(blr_file * in, long at, blr_file * out, unsigned opt,
                       u32 size) {
  zctx z;
  memset(&z, 0, sizeof z);
  if (z_decoder_init(&z, in, at, out, size)) { z_free(&z);  return 1; }
  zc_setup(&z, opt);
  while (z_decompress_frame(&z))
    blr_progress_update((sz) (size - (u32) MAX(z.model->out_remaining, 0)));
  if (z.model->bad || z.nframes != z.stored_nframes) {
    z_free(&z);  return 1;
  }
  return z_decoder_finish(&z) ? 2 : 0;
}

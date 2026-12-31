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

static int model_create(zctx * z) {
  model * m = z->model = xcalloc(1, sizeof *m);
  side_model_init(m);  scf_model_init(m);
  part23_model_init(m);  anc_model_init(m);

  counters_init(&z->frame_flag, 1);
  counters_init(z->literal, ARRAY_LEN(z->literal));
  return coef_model_init(m);
}

void z_free(zctx * z) {
  if (!z->model) return;
  coef_model_free(z->model);
  xfree(z->model->slots);
  xfree(z->model);  z->model = NULL;
}

int z_encoder_init(zctx * z, blr_file * mp3, blr_file * out, long at) {
  z->in = mp3;  z->out = out;
  z->nframes = z->stored_nframes = 0;
  z->base = at;
  if (model_create(z)) return 1;
  mp3_reader_init(z->model, mp3);
  write_le32(out, at, 0);  write_le32(out, at + 4, 0);
  bs_open(&z->model->rc_bs, out, at + 8, 1);
  rc_init_encoder(&z->model->rc, &z->model->rc_bs);
  return 0;
}

int z_decoder_init(zctx * z, blr_file * in, long at, blr_file * mp3,
                   u32 size) {
  u32 nframes, flags;
  sz end = in->len;
  z->in = in;  z->out = mp3;  z->nframes = 0;
  if (!read_le32(in, at, &nframes) || !read_le32(in, at + 4, &flags) ||
      flags || (i32) size <= 0)
    return 1;
  z->stored_nframes = (i32) nframes;
  if (model_create(z)) return 1;
  z->model->rc_limit = end - (sz) at > 0x7fffffffL
                       ? 0xffffffffu : (u32) (end - (sz) at) + 64;
  z->model->file_size = (i32) size;
  mp3_writer_init(z->model, mp3);
  bs_open(&z->model->rc_bs, in, at + 8, 0);
  return rc_init_decoder(&z->model->rc, &z->model->rc_bs);
}

int z_encoder_finish(zctx * z) {
  model * m = z->model;
  int c;
  rc_flush(&m->rc);
  while ((c = bs_getc(&m->mp3_bs)) != EOF) bs_putc(&m->rc_bs, c);
  if (bs_flush(&m->rc_bs)) return 1;
  write_le32(z->out, z->base, (u32) z->nframes);
  z_free(z);
  return 0;
}

int z_decoder_finish(zctx * z) {
  model * m = z->model;
  int c;
  while ((c = bs_getc(&m->rc_bs)) != EOF) bs_putc(&m->mp3_bs, c);
  if (bs_flush(&m->mp3_bs)) return 1;
  z_free(z);
  return 0;
}

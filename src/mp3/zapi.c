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

int mp3z_pack_stream(blr_file * in, blr_file * out, long at, unsigned opt,
                     int64_t * junk) {
  zctx z;
  memset(&z, 0, sizeof z);
  if (z_encoder_init(&z, in, out, at) || z.model->file_size == 0) {
    z_free(&z);  return 1;
  }
  zc_setup(&z, opt);
  while (z_compress_frame(&z)) {}
  *junk = z.nframes ? z.lit_mid + z.model->raw_bits / 8 : z.model->file_size;
  return z_encoder_finish(&z) ? 2 : 0;
}

int mp3z_unpack_stream(blr_file * in, long at, blr_file * out, unsigned opt,
                       u32 size) {
  zctx z;
  memset(&z, 0, sizeof z);
  if (z_decoder_init(&z, in, at, out, size)) { z_free(&z);  return 1; }
  zc_setup(&z, opt);
  while (z_decompress_frame(&z)) {}
  if (z.model->bad || z.nframes != z.stored_nframes) {
    z_free(&z);  return 1;
  }
  return z_decoder_finish(&z) ? 2 : 0;
}

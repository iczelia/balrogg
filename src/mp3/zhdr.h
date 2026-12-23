#ifndef MP3_ZHDR_H
#define MP3_ZHDR_H

#include "mp3/zbase.h"
#include "mp3/zmodel.h"
#include "mp3/ztab.h"

#define Z_MAGIC 0x01050405u

typedef struct {
  model * model;
  ctr frame_flag;
  ctr literal[512];
  blr_file * in, * out;
  i32 nframes;
  i32 lit_run;
  long lit_mid;
  i32 stored_nframes;
  long base;
} zctx;

int z_encoder_init(zctx * z, blr_file * mp3, blr_file * out, long at);
int z_decoder_init(zctx * z, blr_file * in, long at, blr_file * mp3);
int z_encoder_finish(zctx * z);
int z_decoder_finish(zctx * z);
void z_free(zctx * z);

i32 z_compress_frame(zctx * z);
i32 z_decompress_frame(zctx * z);

#endif

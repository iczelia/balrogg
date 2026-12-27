#ifndef MP3_Z_H
#define MP3_Z_H

#include "sys/file.h"

int mp3z_pack_stream(blr_file * in, blr_file * out, long at, unsigned opt,
                     int64_t * junk);
int mp3z_unpack_stream(blr_file * in, long at, blr_file * out, unsigned opt,
                       u32 size);
#ifndef tables_init
void mp3z_tables_init(void);
#endif
#define MP3Z_EXT  0x10u
#define MP3Z_LINE(ctx, sets) ((unsigned) (ctx) << 8 | (unsigned) (sets) << 12)
#define MP3Z_NCTX(o)  ((o) >> 8 & 15)
#define MP3Z_NSETS(o) ((o) >> 12 & 3)

#endif

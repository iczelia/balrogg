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

#ifndef MP3_Z_H
#define MP3_Z_H

#include "sys/file.h"

int mp3z_pack_stream(blr_file * in, blr_file * out, long at, unsigned opt);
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

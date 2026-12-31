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

#ifndef BLR_ARCHIVE_H
#define BLR_ARCHIVE_H

#include "sys/common.h"
#include "sys/file.h"
#include "sys/op.h"

#define ARC_MAGIC     "BALROGG"
#define ARC_MAGLEN    (sizeof ARC_MAGIC - 1)
#define ARC_VERSION   0
#define ARC_AT_KIND   (ARC_MAGLEN + 1)
#define ARC_AT_A      (ARC_MAGLEN + 2)
#define ARC_AT_B      (ARC_MAGLEN + 3)
#define ARC_AT_META   (ARC_MAGLEN + 4)
#define ARC_AT_SIZE   (ARC_MAGLEN + 5)
#define ARC_AT_SUM    (ARC_MAGLEN + 13)
#define ARC_HDRMIN    (ARC_MAGLEN + 17)
#define ARC_HDRMAX    (ARC_HDRMIN + 24)
#define ARC_CHUNK     ((sz) 1 << 20)

enum {
  ARC_KSTORE = 1, ARC_KOGG = 2, ARC_KMP3 = 3, ARC_KMOD = 4, ARC_KIT = 5,
  ARC_KS3M = 6, ARC_KXM = 7, ARC_KMKV = 8, ARC_KMKVP = 9, ARC_KFLAC = 10,
  ARC_KTHEO = 11, ARC_KWEM = 12, ARC_KBNK = 13, ARC_KN
};
enum {
  ARC_FOPUS = 1, ARC_FSPEEX = 2, ARC_FGAPS = 4, ARC_FEXT = 8, ARC_FALL = 15
};
enum { ARC_OK = 0, ARC_ENOT, ARC_ETRUNC, ARC_EVER, ARC_EKIND, ARC_EBAD };

typedef struct {
  int kind, a, b;
  uint64_t size;  u32 crc;
  sz len;
  fmeta meta;
} arc_head;

typedef struct { blr_file * file;  sz off, len;  int owned; } arc_stream;

typedef struct {
  u8 gaps, ext;
  uint64_t size;
  u32 crc;
  u8 opus, speex;
  u8 cfg;
  arc_stream * s;
  sz n, cap;
  blr_file * output;
} archive;

void arc_sum_set(u32 crc);
u32 arc_sum_get(void);
int arc_is(const u8 * h, sz n);
int arc_kind(const u8 * h, sz n);
int arc_is_nest(const u8 * h, sz n);
int arc_head_get(const u8 * h, sz n, arc_head * r);
int arc_peek(const char * path, arc_head * r);
sz arc_head_len(void);
sz arc_head_put(u8 * h, int kind, int a, int b, uint64_t size, u32 crc);
void arc_put(const char * out, const u8 * h, sz hn, const u8 * b, sz n);
int arc_store(const char * in, const char * out);
int arc_unstore(const char * in, const char * out);

void arc_init(archive * a, int opus, int cfg);
void arc_begin(archive * a, blr_file * output);
blr_file * arc_newstream(archive * a);
void arc_finish(archive * a);
void arc_free(archive * a);
sz arc_size(const archive * a);
void arc_read(archive * a, blr_file * file);

#endif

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

#ifndef BLR_DISPATCH_H
#define BLR_DISPATCH_H
#include "sys/common.h"

enum {
  F_READ = -2, F_BAD = -1, F_UNKNOWN = 0, F_VORBIS = 1, F_OPUS = 2, F_MP3 = 3,
  F_MOD = 4, F_IT = 5, F_S3M = 6, F_XM = 7, F_MKV = 8, F_FLAC = 9,
  F_MP2 = 10, F_THEORA = 11, F_SPEEX = 12, F_WEM = 13, F_BNK = 14
};

int blr_sniff(const char * path);
const char * blr_archive_ext(const char * path);

#include "fmt/mkv.h"
int blr_code_piece(const char * in, const char * out, int level,
                   uint64_t start, const mkv_track * t, const mkv_pkt * pk,
                   sz np);
struct blr;
int blr_encode_piece(struct blr * h, const void * in, size_t n, uint64_t start,
                     const mkv_track * t, const mkv_pkt * pk, size_t np,
                     void ** out, size_t * out_len);

#define BLR_VERIFY 1
#define BLR_OWNOUT 2

#define MKVP_EXT_LEN 17
#define MKVP_MAX (ARC_HDRMAX + MKVP_EXT_LEN)
#define MKVP_INNER 1
#define MKVP_EXT 2

typedef struct {
  int fmt, cfg, stored, scanned;
  uint64_t in, out, enc, dec, pk, pg, room, frag, pmax;
} blr_plan;
const char * blr_fmt_name(int fmt);
void blr_plan_enc(const char * in, int level, unsigned flags, blr_plan * p);
int blr_plan_arc(const char * arc, const blr_plan * from, blr_plan * p);

int blr_mem_enc(const u8 * in, sz n, int level, u8 * out, sz cap, sz * len);
int blr_mem_dec(const u8 * in, sz n, u8 ** out, sz * len);
int blr_code(int enc, const char * in, const char * out, int level,
             unsigned flags);

#endif

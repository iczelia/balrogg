/*  Copyright (C) 2026 Kamila Szewczyk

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

/*  What a file holds, as the dispatcher sees it.  */
enum {
  F_READ = -2, F_BAD = -1, F_UNKNOWN = 0, F_VORBIS = 1, F_OPUS = 2, F_MP3 = 3,
  F_MOD = 4, F_IT = 5, F_S3M = 6, F_XM = 7, F_MKV = 8, F_FLAC = 9
};

int blr_sniff(const char * path);
int blr_is_opus_archive(const char * path);
int blr_is_mkv_archive(const char * path);

#include "fmt/mkv.h"
/*  Code the file in as one piece of a Matroska file that starts start
    bytes before it, to a piece's own archive (the frame format's).  */
int blr_code_piece(const char * in, const char * out, int level,
                   uint64_t start, const mkv_track * t, const mkv_pkt * pk,
                   sz np);
/*  The same from the library, for the frame format: in holds the piece.  */
struct blr;
int blr_encode_piece(struct blr * h, const void * in, size_t n, uint64_t start,
                     const mkv_track * t, const mkv_pkt * pk, size_t np,
                     void ** out, size_t * out_len);

#define BLR_VERIFY 1
#define BLR_OWNOUT 2   /* out is a temporary of the caller's: removed on failure */

/*  Encode or decode one file inside an operation (run by blr_op_run).
    Decoding checks the output against the archive's CRC-32C; with
    BLR_VERIFY, encoding decodes the archive it wrote and checks it the
    same way.  An archive larger than its input is replaced by a stored
    one.  Errors are reported through blr_say.  Returns an exit
    code.  */
int blr_code(int enc, const char * in, const char * out, int level,
             unsigned flags);

#endif

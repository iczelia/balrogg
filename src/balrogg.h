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

#ifndef BALROGG_H
#define BALROGG_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BLR_API_VERSION 1

#if defined(BLR_SHARED) && defined(_WIN32)
#define BLR_API __declspec(dllexport)
#elif defined(BLR_SHARED) && defined(__GNUC__)
#define BLR_API __attribute__((visibility("default")))
#else
#define BLR_API
#endif

enum {
  BLR_OK = 0,
  BLR_E_REFUSED = 1,  /* unsupported or damaged input */
  BLR_E_USAGE = 2,
  BLR_E_IO = 3,       /* a callback failed */
  BLR_E_INTERNAL = 4, /* a bug or a failed verification */
  BLR_E_MEMORY = 5
};

enum {
  BLR_KIND_UNKNOWN = 0,
  BLR_KIND_VORBIS = 1, BLR_KIND_OPUS = 2, BLR_KIND_MP3 = 3, BLR_KIND_MOD = 4,
  BLR_KIND_IT = 5, BLR_KIND_S3M = 6, BLR_KIND_XM = 7, BLR_KIND_MATROSKA = 8,
  BLR_KIND_FLAC = 9, BLR_KIND_MP2 = 10, BLR_KIND_THEORA = 11,
  BLR_KIND_SPEEX = 12, BLR_KIND_WWISE = 13,
  BLR_KIND_ARCHIVE = 16
};

/*  New fields are only appended; blr_options_default sets size.  */
typedef struct {
  size_t size;         /* sizeof (blr_options) */
  int level;           /* 1 to 20, default 8 */
  size_t memory_mib;   /* limit per call, 0 for none, default 2048 */
  int verify;          /* check each new archive, default 0 */
} blr_options;

enum { BLR_META_TIME = 1, BLR_META_MODE = 2, BLR_META_OWNER = 4 };

/*  File details kept in an archive; has says which fields are set.  */
typedef struct {
  unsigned has;
  long long sec;       /* modification time, seconds since 1970 */
  unsigned nsec;       /* below 1000000000 */
  unsigned mode;       /* permission bits, at most 07777 */
  unsigned uid, gid;
} blr_meta;

/*  Use a handle on one thread at a time.  */
typedef struct blr blr;

/*  Sets *got to the bytes read, 0 at the end.  Returns nonzero on error.  */
typedef int (* blr_read_fn)(void * ctx, void * p, size_t n, size_t * got);
/*  Returns 0, or nonzero to stop.  */
typedef int (* blr_write_fn)(void * ctx, const void * p, size_t n);

BLR_API void blr_options_default(blr_options * opt);

/*  opt may be NULL.  Returns NULL if out of memory or opt is invalid.  */
BLR_API blr * blr_new(const blr_options * opt);
BLR_API void blr_free(blr * h);

/*  Free *out with blr_release.  */
BLR_API int blr_encode(blr * h, const void * in, size_t in_len,
                       void ** out, size_t * out_len);
BLR_API int blr_decode(blr * h, const void * in, size_t in_len,
                       void ** out, size_t * out_len);
BLR_API void blr_release(void * p);

/*  Packets lie one after another.  Vorbis has 3 headers, Opus has OpusHead.  */
BLR_API int blr_encode_packets(blr * h, int kind, const void * headers,
                               const size_t * header_len, size_t nheaders,
                               const void * packets, const size_t * packet_len,
                               size_t npackets, void ** out, size_t * out_len);
/*  Reads archives of blr_encode_packets.  Free all 4 with blr_release.  */
BLR_API int blr_decode_packets(blr * h, const void * in, size_t in_len,
                               int * kind, void ** headers,
                               size_t ** header_len, size_t * nheaders,
                               void ** packets, size_t ** packet_len,
                               size_t * npackets);

/*  Keep the input and output in temporary files in TMPDIR when they can.  */
BLR_API int blr_encode_cb(blr * h, blr_read_fn rd, void * rctx,
                          blr_write_fn wr, void * wctx);
BLR_API int blr_decode_cb(blr * h, blr_read_fn rd, void * rctx,
                          blr_write_fn wr, void * wctx);

/*  Details stored by later encodes; NULL stores none.  Returns BLR_E_USAGE
    for invalid fields.  */
BLR_API int blr_set_meta(blr * h, const blr_meta * m);
/*  Details of the last decoded archive; has is 0 if it kept none.  */
BLR_API void blr_get_meta(const blr * h, blr_meta * m);

/*  Pass at least 4096 bytes, or the whole file.  */
BLR_API int blr_detect(const void * in, size_t n);

/*  "" after success.  */
BLR_API const char * blr_message(const blr * h);
/*  Peak memory of the last call, in bytes.  */
BLR_API size_t blr_peak(const blr * h);

BLR_API const char * blr_version(void);

#ifdef __cplusplus
}
#endif

#endif

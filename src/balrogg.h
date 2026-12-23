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

/*  libbalrogg: lossless recompression of Ogg Vorbis, Ogg Opus, MP3, MOD, IT,
    S3M and XM files in memory.

    A handle carries options and the last error.  Use one handle on one
    thread at a time; different handles may work at once on different
    threads.  No call writes to stdout or stderr, exits or aborts: every
    error comes back as a code and a message.  */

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

/*  Return codes.  1-4 match the command's exit statuses.  */
enum {
  BLR_OK = 0,
  BLR_E_REFUSED = 1,  /* unsupported, malformed or damaged input */
  BLR_E_USAGE = 2,    /* bad options or arguments */
  BLR_E_IO = 3,       /* a callback failed */
  BLR_E_INTERNAL = 4, /* a bug, or a failed verification */
  BLR_E_MEMORY = 5    /* the memory budget or the system ran out */
};

/*  What blr_detect finds.  */
enum {
  BLR_KIND_UNKNOWN = 0,
  BLR_KIND_VORBIS = 1, BLR_KIND_OPUS = 2, BLR_KIND_MP3 = 3, BLR_KIND_MOD = 4,
  BLR_KIND_IT = 5, BLR_KIND_S3M = 6, BLR_KIND_XM = 7, BLR_KIND_MATROSKA = 8,
  BLR_KIND_FLAC = 9,
  BLR_KIND_ARCHIVE = 16
};

typedef struct {
  int level;           /* effort, 1 to 20; default 8 */
  size_t memory_mib;   /* budget per call in MiB, 0 for none; default 2048 */
  int verify;          /* decode each archive made and check it; default 0 */
} blr_options;

typedef struct blr blr;

/*  Read up to n bytes into p; return the count, 0 at the end, or a
    negative value on error.  */
typedef long (* blr_read_fn)(void * ctx, void * p, size_t n);
/*  Take n bytes; return 0, or nonzero to stop with BLR_E_IO.  */
typedef int (* blr_write_fn)(void * ctx, const void * p, size_t n);

BLR_API void blr_options_default(blr_options * opt);

/*  NULL opt means the defaults.  Returns NULL when out of memory or when
    the options are invalid.  */
BLR_API blr * blr_new(const blr_options * opt);
BLR_API void blr_free(blr * h);

/*  Encode a file or decode an archive held in memory.  On success *out
    holds *out_len bytes from malloc, which blr_release frees.  */
BLR_API int blr_encode(blr * h, const void * in, size_t in_len,
                       void ** out, size_t * out_len);
BLR_API int blr_decode(blr * h, const void * in, size_t in_len,
                       void ** out, size_t * out_len);
BLR_API void blr_release(void * p);

/*  The same, reading the input from rd and giving the output to wr in
    pieces once it is complete.  */
BLR_API int blr_encode_cb(blr * h, blr_read_fn rd, void * rctx,
                          blr_write_fn wr, void * wctx);
BLR_API int blr_decode_cb(blr * h, blr_read_fn rd, void * rctx,
                          blr_write_fn wr, void * wctx);

/*  The kind of file in the first n bytes, n at least 4096 or the whole
    file for a reliable answer about MP3.  */
BLR_API int blr_detect(const void * in, size_t n);

/*  The last call's error message, "" after success.  */
BLR_API const char * blr_message(const blr * h);
/*  The peak memory of the last call in bytes.  */
BLR_API size_t blr_peak(const blr * h);

BLR_API const char * blr_version(void);

#ifdef __cplusplus
}
#endif

#endif

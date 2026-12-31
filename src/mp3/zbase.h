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

#ifndef MP3_ZBASE_H
#define MP3_ZBASE_H

#include "sys/common.h"
#include "sys/file.h"
#include "mp3/mp3.h"

typedef uint64_t u64;
typedef int64_t i64;

#if (-1 >> 1) != -1
#error "the z engine requires arithmetic signed right shift"
#endif

static inline void write_le32(blr_file * f, long at, u32 v) {
  u8 b[4];  wr32le(b, v);
  bf_write(f, (sz) at, b, 4);
}

static inline int read_le32(blr_file * f, long at, u32 * v) {
  u8 b[4];
  if (at < 0 || (sz) at > f->len || f->len - (sz) at < 4) return 0;
  bf_read(f, (sz) at, b, 4);
  *v = rd32le(b);  return 1;
}

#define BSTREAM_SIZE 0x10000

typedef struct {
  blr_file * f;
  u8 * p, * e;
  i64 base;
  int err;
  u8 b[BSTREAM_SIZE];
} bstream;

void bs_open(bstream * s, blr_file * f, long at, int writing);
int bs_fill(bstream * s);
int bs_flush(bstream * s);

static INLINE int bs_getc(bstream * s) {
  return s->p < s->e ? *s->p++ : bs_fill(s);
}

static INLINE void bs_putc(bstream * s, int c) {
  if (s->p == s->e) bs_flush(s);
  *s->p++ = (u8) c;
}

static inline i64 bs_tell(const bstream * s) {
  return s->base + (i64) (s->p - s->b);
}

#endif

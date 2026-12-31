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

#ifndef BLR_FRAME_H
#define BLR_FRAME_H

#include <stddef.h>
#include <stdint.h>

#define BLRF_VERSION 0

enum {
  BLRF_OK = 0,
  BLRF_EDATA = 1,
  BLRF_EWRITE = 2,
  BLRF_EMEM = 3,
  BLRF_EUSAGE = 4
};

typedef int (* blrf_write_fn)(void * ctx, const void * p, size_t n);

typedef struct blrf blrf;

typedef struct {
  int level;
  int threads;
  size_t memory_mib;
  size_t reserve_kib;
} blrf_options;

void blrf_options_default(blrf_options * o);

blrf * blrf_new(int enc, const blrf_options * o, blrf_write_fn wr, void * ctx);
int blrf_put(blrf * f, const void * p, size_t n);
int blrf_end(blrf * f);
const char * blrf_message(const blrf * f);
size_t blrf_budget(const blrf * f);
void blrf_stats(const blrf * f, uint64_t * in, uint64_t * out,
              unsigned long * coded, unsigned long * raw);
unsigned long blrf_again(const blrf * f);
void blrf_free(blrf * f);

#endif

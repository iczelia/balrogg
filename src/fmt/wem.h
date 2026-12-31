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

#ifndef BLR_WEM_H
#define BLR_WEM_H

#include "sys/common.h"
#include "sys/file.h"

#define WEM_NBOOK 598

enum { WEM_VORBIS = 1, WEM_OGG = 2, WEM_OPUS = 3 };
enum { WS_TRIAD, WS_FULL, WS_INLINE, WS_STD, WS_AOTUV, WS_N };

#define WEM_FST   0x07
#define WEM_FMOD  0x08
#define WEM_FSAME 0x10
#define WEM_FSEEK 0x20
#define WEM_FBE   0x40
#define WEM_FALL  0x7F

extern const u16 WEM_LIB[2][WEM_NBOOK];

typedef struct {
  int codec, flags, hs, sig, ext;
  u32 ch, rate, avg, pre, mask;  u8 bs[2], map;
  sz * off, * len;  sz n, nh, cap;
  u8 * hx;
  const char * why;
} wem_info;

int wem_sniff(const u8 * b, sz n);
int wem_parse(blr_file * f, wem_info * w);
void wem_free(wem_info * w);
u8 * wem_ogg(wem_info * w, blr_file * f, sz * outn);
void wem_list(const wem_info * w, sz ** off, sz ** len, sz * n);
void wem_back(int codec, int flags, int hs, const u8 * ogg, sz oggn,
              u8 ** data, sz ** len, sz * n, u8 ** hx);

#endif

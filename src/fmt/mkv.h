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


#ifndef BLR_MKV_H
#define BLR_MKV_H

#include "sys/common.h"
#include "sys/file.h"

#define MKV_VORBIS 1
#define MKV_OPUS   2

#define MKV_PIECE    ((uint64_t) 16 << 20)
#define MKV_MAXPKT   ((sz) 1 << 24)
#define MKV_HEADMAX  ((sz) 1 << 24)

int mkv_sniff(const u8 * b, sz n);
int mkv_head_ok(int codec, const u8 * b, const sz * len);

typedef struct { uint64_t off;  sz len; } mkv_pkt;

typedef struct {
  int codec, nh;
  u8 * hdr;  sz hlen[3];
  uint64_t hoff, hend;
} mkv_track;

enum { MKV_W_NEED, MKV_W_MORE, MKV_W_END, MKV_W_BAD };

typedef struct {
  int phase, ready, found, seg_unk, clu_unk;
  uint64_t start, pos, seg_end, clu_end, grp_end, track;
  mkv_track t;
  mkv_pkt * pk;  sz npk, cpk;
  uint64_t end;
  uint64_t need_at;  sz need_n;
  const char * why;
  void * (* re)(void * p, size_t n);
  void (* fr)(void * p);
  int oom;
} mkv_walk;

void mkv_walk_init(mkv_walk * w, uint64_t start);
void mkv_walk_free(mkv_walk * w);
int mkv_walk_step(mkv_walk * w, const u8 * b, uint64_t base, sz avail,
                  int eof, uint64_t stop);
void mkv_walk_drop(mkv_walk * w, sz k);
uint64_t mkv_cut(const mkv_walk * w, uint64_t ps, uint64_t end, sz * np);

u8 * mkv_ogg(const mkv_track * t, blr_file * f, const sz * off,
             const sz * len, sz n, sz * outn);
u8 * mkv_ogg_mem(const mkv_track * t, const u8 * mem, const sz * off,
                 const sz * len, sz n, sz * outn);
int mkv_ogg_same(const mkv_track * t, blr_file * f, const sz * off,
                 const sz * len, sz n, const u8 * ogg, sz oggn);
int mkv_ogg_read(const u8 * b, sz n, u8 ** data, sz ** lens, sz * np);

u8 * mkv_skel_enc(blr_file * f, sz ps, sz pe, const sz * off, const sz * len,
                  sz n, blr_file * out, sz * raw, u32 * crc, sz * rcn,
                  const u8 * hx, sz hs);
void mkv_skel_dec(blr_file * f, sz raw, sz rawn, const u8 * rc, sz rcn,
                  const u8 * const * pd, const sz * pl, sz np, uint64_t n,
                  blr_file * out, const u8 * hx, sz hs);

#endif

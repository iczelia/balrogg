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


#ifndef BLR_MKV_H
#define BLR_MKV_H

#include "sys/common.h"
#include "sys/file.h"

/*  Matroska and WebM files with a Vorbis or Opus track.  The file splits
    into the track's packets and the rest, its skeleton.  The packets go
    into an Ogg stream balrogg codes as usual; the skeleton is coded on
    its own, each stretch of it predicted from the one before, given the
    length of the packet that follows.  Decoding takes the packets out of
    the Ogg stream and puts them back between the stretches.  */

#define MKV_VORBIS 1
#define MKV_OPUS   2

/*  A Matroska or WebM header in the first n bytes.  */
int mkv_sniff(const u8 * b, sz n);

typedef struct {
  int codec;
  u8 * ogg;  sz ogg_len;    /* the Ogg stream of the track */
  u8 * skel;  sz skel_len;  /* the skeleton, coded */
} mkv_parts;

/*  Split a file; 0 with a reason in *why when it cannot.  */
int mkv_split(const u8 * in, sz n, mkv_parts * p, const char ** why);
/*  Write the file made of an Ogg stream and a coded skeleton; n is its
    length, from the archive.  */
void mkv_join(int codec, const u8 * ogg, sz ogg_len, const u8 * skel,
              sz skel_len, uint64_t n, blr_file * out);
void mkv_parts_free(mkv_parts * p);

#endif

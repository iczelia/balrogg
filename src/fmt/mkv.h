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

/*  Matroska and WebM files with a Vorbis or Opus track, coded in pieces of
    about MKV_PIECE bytes so that neither side ever holds more than one.
    A walk over the file's elements finds the track's packets as the bytes
    go by; a piece is cut every MKV_PIECE bytes, never inside a packet.
    Each piece splits into its packets and the rest, its skeleton.  The
    packets, behind the track's headers, go into an Ogg stream balrogg
    codes as usual; the skeleton is coded on its own, each stretch of it
    predicted from the one before, given the length of the packet after
    it, and the long stretches of other tracks' data are kept as they are.
    Decoding takes the packets out of the Ogg stream and puts them back
    between the stretches.  */

#define MKV_VORBIS 1
#define MKV_OPUS   2

#define MKV_PIECE    ((uint64_t) 16 << 20)  /* bytes of the file in a piece */
#define MKV_MAXPKT   ((sz) 1 << 24)         /* longest audio block */
#define MKV_HEADMAX  ((sz) 1 << 24)         /* longest track list */

/*  A Matroska or WebM header in the first n bytes.  */
int mkv_sniff(const u8 * b, sz n);

typedef struct { uint64_t off;  sz len; } mkv_pkt;

/*  The track: its codec and headers, and the bytes these lie in.  */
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
  mkv_pkt * pk;  sz npk, cpk;     /* packets found and not dropped */
  uint64_t end;                   /* MKV_W_END: where the file's data ends */
  uint64_t need_at;  sz need_n;   /* MKV_W_NEED: the bytes wanted */
  const char * why;               /* MKV_W_BAD */
  /*  The walk's memory: realloc and free when set, so that it may live
      outside an operation, xrealloc and xfree otherwise; oom when
      realloc failed.  */
  void * (* re)(void * p, size_t n);
  void (* fr)(void * p);
  int oom;
} mkv_walk;

/*  A walk of a file that starts at offset start.  */
void mkv_walk_init(mkv_walk * w, uint64_t start);
void mkv_walk_free(mkv_walk * w);
/*  Walk on with the bytes [base, base + avail) at b; eof when no bytes
    follow them.  Returns MKV_W_MORE once the walk is in the first cluster
    and at stop or past it, MKV_W_NEED for the bytes at need_at and
    need_n (the next call's base must not pass need_at), MKV_W_END at the
    end of the file's elements, or MKV_W_BAD with a reason when the file
    cannot be coded, which it says before the first cluster.  */
int mkv_walk_step(mkv_walk * w, const u8 * b, uint64_t base, sz avail,
                  int eof, uint64_t stop);
/*  Forget the first k packets.  */
void mkv_walk_drop(mkv_walk * w, sz k);
/*  Where the piece from ps ends, the walk being at ps + MKV_PIECE or
    past it, or ended with the piece's bytes ending at end: never inside a
    packet or the headers.  The count of the piece's packets goes to *np.  */
uint64_t mkv_cut(const mkv_walk * w, uint64_t ps, uint64_t end, sz * np);

/*  The Ogg stream of the track's headers and the n packets at off and
    len in f.  */
u8 * mkv_ogg(const mkv_track * t, blr_file * f, const sz * off,
             const sz * len, sz n, sz * outn);
/*  The packets of an Ogg stream of one logical stream, in order.  */
int mkv_ogg_read(const u8 * b, sz n, u8 ** data, sz ** lens, sz * np);

/*  Code the skeleton of [ps, pe) in f around the n packets at off and
    len: the stretches' long runs go to the end of out as they are, the
    range coder's bytes come back.  *raw counts the bytes written and *crc
    is the CRC-32C of [ps, pe).  */
u8 * mkv_skel_enc(blr_file * f, sz ps, sz pe, const sz * off, const sz * len,
                  sz n, blr_file * out, sz * raw, u32 * crc, sz * rcn);
/*  Append the n bytes of a piece to out: the stretches decoded from rc
    and the rawn bytes at raw in f, and the np packets between them.  */
void mkv_skel_dec(blr_file * f, sz raw, sz rawn, const u8 * rc, sz rcn,
                  const u8 * const * pd, const sz * pl, sz np, uint64_t n,
                  blr_file * out);

#endif

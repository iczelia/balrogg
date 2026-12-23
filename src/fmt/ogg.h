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

#ifndef BLR_OGG_H
#define BLR_OGG_H

#include "coder/model.h"

#define OGG_HDRMIN  27
#define OGG_MAXSEG  255
#define OGG_NFIELD  7

typedef struct {
  u8 type;
  u32 glo, ghi;
  u32 serial, seq;
  int nseg;  u8 lace[OGG_MAXSEG];
  int np;  u32 plen[OGG_MAXSEG];
  int tail;
  sz blen;
} ogg_page;

void ogg_crc_init(void);
u32 ogg_crc(const u8 * d, sz n);
sz ogg_fold_clmul(u32 c, const u8 * d, sz n, u8 r[16]);
u32 ogg_crc_page(const u8 * p, sz n);
int ogg_crc_ok(const u8 * p, sz n);
void ogg_crc_set(u8 * p, sz n);

sz ogg_parse(ogg_page * p, const u8 * b, sz n);
sz ogg_read(blr_file * file, sz off, ogg_page * p, u8 * image);
u8 * ogg_wrap(const ogg_page * p, u8 * body, sz * n);

void ogg_unpack(ogg_page * p);
void ogg_pack(ogg_page * p);

typedef struct { sz at, len, src; } ogg_gap;
typedef struct { ogg_gap * g;  sz n, cap; } ogg_gaps;

void ogg_gaps_find(ogg_gaps * gs, blr_file * input, int eos);
void ogg_gaps_free(ogg_gaps * gs);
sz ogg_gaps_len(const ogg_gaps * gs);
blr_file * ogg_gaps_view(const ogg_gaps * gs, blr_file * input);
void ogg_gaps_enc(const ogg_gaps * gs, blr_file * input, blr_file * stream);
void ogg_gaps_dec(blr_file * out, blr_file * f, sz off, sz len);
blr_file * ogg_gaps_spool(ogg_gaps * gs, blr_file * f, sz off, sz len,
                          sz clean, const char * out);

#define OGG_VORBIS 1
#define OGG_OPUS   2
#define OGG_NCODEC 2
#define OGG_NSEC   4
#define OGG_DXCTX  32

int ogg_probe(blr_file * f, sz * head);

/*  A section holds the logical streams of one codec, coded together; the
    first is the archive's own kind, the others follow its streams.  */
typedef struct {
  int codec, cfg, first, n;
  sz narc;
  blr_file * view;
} ogg_sec;

typedef struct ogg_dxpage ogg_dxpage;
typedef struct {
  blr_file * raw, * strip;
  ogg_gaps gaps;
  ogg_dxpage * pg;
  int npg, nkept, nstream, npatch, mux, active, codecs, nsec;
  int * order;
  ogg_sec sec[OGG_NSEC];
} ogg_demux;

int ogg_demux_open(ogg_demux * d, blr_file * raw, int codecs, int lead);
int ogg_demux_ext(const ogg_demux * d);
void ogg_demux_enc(const ogg_demux * d, blr_file * stream);
void ogg_demux_close(ogg_demux * d);

/*  The extension on the decoding side: load it before the coders run, place
    their output, then restore strips, page order and gaps. The coders write
    to the output itself unless pages must be reordered or the output takes
    its bytes only in order; then they write to a scratch file, and the
    pages and gaps go to the output in one pass.  */
typedef struct ogg_strip ogg_strip;
typedef struct {
  rc_dec d;
  u16 sp[OGG_DXCTX];
  int flags, live, nsec;
  ogg_sec sec[OGG_NSEC];
  ogg_strip * pt;
  u8 * pb;
  sz npt, grow, ns, npg, active, size, * cnt;
  blr_file * dst, * gsrc;
  const char * path;
  sz goff, glen;
  int stage, direct, lead, sorder[OGG_NSEC];
  u32 * ord;
} ogg_ext;

void ogg_ext_none(ogg_ext * x);
void ogg_ext_load(ogg_ext * x, blr_file * f, sz off, sz len, sz size);
/*  The file the coders write to; gaps names the gap stream, or is NULL.  */
blr_file * ogg_ext_place(ogg_ext * x, blr_file * out, const char * path,
                         sz size, blr_file * gaps, sz goff, sz glen);
void ogg_ext_finish(ogg_ext * x, blr_file * out);
void ogg_ext_free(ogg_ext * x);

typedef struct {
  model f[OGG_NFIELD];
  model ct;
  u16 tl;
  u16 dp[2];
  u8 dh;
  u32 cum;
  blr_arena tbl;
} ogg_hdr;

void ogg_cont_enc(ogg_hdr * h, rc_enc * e, u32 spill);
u32 ogg_cont_dec(ogg_hdr * h, rc_dec * d);

void ogg_hdr_init(ogg_hdr * h);
void ogg_hdr_free(ogg_hdr * h);
void ogg_hdr_reset(ogg_hdr * h);

void ogg_hdr_enc(ogg_hdr * h, rc_enc * e, const ogg_page * p, int first,
                 const u8 * df);
int ogg_hdr_dec(ogg_hdr * h, rc_dec * d, ogg_page * p, int first, u8 * df);
int ogg_whole(const ogg_page * p, int j);
void ogg_hdr_step(ogg_hdr * h, u32 samples);

#endif

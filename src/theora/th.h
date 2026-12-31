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

#ifndef BLR_TH_H
#define BLR_TH_H

#include "sys/common.h"

#define TH_NHUF  80
#define TH_NTOK  32
#define TH_ALPHA 0x030200
#define TH_ONE   0x030101
#define TH_PLAIN 0
#define TH_COMBO 1

enum { TM_NOMV, TM_INTRA, TM_MV, TM_LAST, TM_LAST2, TM_GOLD, TM_GOLDMV,
       TM_FOUR, TM_N };

typedef struct {
  u32 code[TH_NTOK];
  u8 len[TH_NTOK];
  i16 kid[TH_NTOK][2];
  u16 lut[256];
  int single;
} th_huff;

typedef struct {
  u32 ver;
  int mbw, mbh, pf, shift;
  u8 lf[64];
  u16 ac[64], dc[64];
  u16 qm[2][3][64][64];
  th_huff h[TH_NHUF];
  int nh[3], nv[3], at0[4], nf, nsb, sbat[4], nmb;
  i32 * hil, * mbseq;
} th_setup;

typedef struct { i16 val;  u8 pos, form;  i32 next; } th_ent;

typedef struct {
  int inter, nq, rsv, sch, mvm, h[4], ncod, nend, nsplit;
  int q[3], cut, cutz, cuta;
  u8 alpha[8];
  u8 * cod, * qi, * mode, * sbk, * tis, * pend;
  i8 * mv;
  i32 * head, * tail, * list, * rank;
  th_ent * e;
  sz ne, cape;
  u32 * split;
  sz caps;
  u8 * out;
  sz nout, cout;
  const char * why;
} th_frame;

int th_ident(th_setup * s, const u8 * b, sz n);
int th_tables(th_setup * s, const u8 * b, sz n);
int th_size(th_setup * s, sz most);
int th_geom(th_setup * s, sz most);
void th_setup_free(th_setup * s);

void th_frame_init(th_frame * f, const th_setup * s);
void th_frame_free(th_frame * f);
int th_parse(th_frame * f, const th_setup * s, const u8 * b, sz n);
sz th_write(th_frame * f, const th_setup * s);
int th_mbblk(const th_setup * s, int mb, int k);

extern const u8 TH_ZZ[64];
extern const u8 TH_MODES[7][8];

#endif

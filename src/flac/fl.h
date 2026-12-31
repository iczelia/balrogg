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

#ifndef BLR_FL_H
#define BLR_FL_H

#include "flac/flac.h"
#include "coder/rc.h"
#include "coder/model.h"

#define FL_MAXCH   8
#define FL_MAXORD  32
#define FL_MAXBS   65535
#define FL_MAXPO   15
#define FL_MAXBPS  24
#define FL_MAXFRAME ((sz) 1 << 24)

enum { FT_CONST, FT_VERB, FT_FIXED, FT_LPC };
enum { FC_LS = 8, FC_RS = 9, FC_MS = 10 };

typedef struct {
  u8 type, order, wasted, prec, method, porder;
  int shift, bps;
  i32 coef[FL_MAXORD];
  i32 cval;
} fl_sub;

typedef struct {
  u8 strat, bsc, src, chc, ssc;
  u32 bs, srx;
  uint64_t num;
  int nch, bps;
  u8 crc8, bad8, bad16;
  u16 crc16;
  sz len;
  fl_sub sub[FL_MAXCH];
} fl_frame;

typedef struct {
  fl_frame f;
  i32 * sig[FL_MAXCH], * res[FL_MAXCH], * x[FL_MAXCH];
  u8 * rice[FL_MAXCH], * esc[FL_MAXCH];
  u8 * out;
  sz cap;
} fl_blk;

void fl_blk_init(fl_blk * k);
void fl_blk_free(fl_blk * k);

u8 fl_crc8(const u8 * b, sz n);
u16 fl_crc16(u16 c, const u8 * b, sz n);

u32 fl_bs_of(int code);
int fl_sub_bps(const fl_frame * f, int ch);
int fl_nch(int chc);
int fl_bps_of(int ssc, int si_bps);

sz fl_parse(fl_blk * k, const u8 * b, sz n, int si_bps);
sz fl_scan(fl_blk * k, const u8 * b, sz n, int si_bps, sz * used,
           int strict);
int fl_modelable(fl_blk * k);
void fl_stereo(fl_blk * k, int fwd);
int fl_residual(const fl_sub * s, const i32 * sig, u32 bs, i32 * res);
sz fl_write(fl_blk * k);

#endif

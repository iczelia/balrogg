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

#ifndef BLR_TH_MI_H
#define BLR_TH_MI_H

#include "theora/model.h"
#include "coder/cm.h"

enum { K_E, K_Z, K_M1, K_M2, K_M3, K_M4, K_M5, K_FORM, K_SIGN, K_COD, K_SBK,
       K_MODE, K_MV, K_QI, K_MISC, K_BIG, K_BYTE, K_N };

enum { L_FAST, L_LOW, L_MID0, L_MID, L_REC, L_HIGH, L_TOP };

#define TM_CDF2  (4096 * 3 + 1024)
#define TM_NCDF  (TM_CDF2 + 32768)
#define TM_NC    16
#define TM_NF    8
#define TM_NSET  3
#define TM_NSEL  1024
#define TM_NBIN  33
#define TM_LBITS 13
#define TM_SBITS 16
#define TM_LINES ((sz) TM_NC << (TM_LBITS + 3))
#define TM_NTAB  (TM_LINES + ((sz) TM_NC << TM_SBITS))
#define TM_BBITS 18
#define TM_NBC   8
#define TM_HIST  65536

struct th_model {
  rc_enc * e;
  rc_dec * d;
  int cfg, lv, kind;
  u32 * tab;
  i16 * w;
  i32 * w2;
  u16 * apm, * cdf, * bcdf;
  u32 cx[TM_NC];
  int sel[TM_NSET];
  u32 ap[2];
  i16 str[4096];
  u8 qt[256 + 128];
  u32 rate[1024];
  u32 last[8];
  i32 lw[4][64][TM_NF];
  u32 * btab;
  u8 * hist;
  u32 hn, hmatch;
  i32 * hhead;
  u16 bits[256];
  u32 used, bused;
  int skip, wait;
};

typedef struct { i32 q[64], rq[64], rl[64], ru[64]; } tm_qt;

struct th_state {
  i8 * co;
  uint64_t * mask;
  u8 * age, * nz, * pcod, * pqi, * pmode;
  i8 * pmv;
  i16 * dc;
  u8 * mvok;
  th_pic pic;
  tm_qt * qt[2][3][64];
  int seen;
};

typedef struct {
  void (* frame)(th_model *, th_state *, const th_setup *, th_frame *);
  int (* sym)(th_model *, int, int, u32, u32);
  void (* bytes)(th_model *, u8 *, sz);
} tm_ops;

extern const tm_ops tm_ops_c;
#if defined(HAVE_AVX2)
extern const tm_ops tm_ops_avx2;
#endif

#endif

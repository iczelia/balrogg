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

#ifndef BLR_SX_H
#define BLR_SX_H

#include "coder/model.h"
#include "speex/speex.h"

#define SX_SUB    40
#define SX_NSUB   4
#define SX_FRAME  (SX_SUB * SX_NSUB)
#define SX_HIST   320
#define SX_NLP    10
#define SX_NHP    8
#define SX_NLAG   128
#define SX_LAG0   17
#define SX_NMODE  9
#define SX_NHIGH  5
#define SX_NLAY   3
#define SX_NOHIGH 9
#define SX_AMP    ((i32) 32000 * 64)
#define SX_GTOP   ((u32) 1 << 24)
#define SX_LTOP   8192

#define SX_END    0
#define SX_MSG    1
#define SX_USER   2
#define SX_NFRAME 3
#define SX_IDMSG  14
#define SX_IDUSER 13

typedef struct {
  u8 lsp, ol, fg, pb, gb, sg, ns, sb, dbl;
  const i8 * book;
} sx_low;
typedef struct { u8 ns, sb, sign, dbl;  const i8 * book; } sx_high;

#define SX_NLSP 5

typedef struct { const i8 * book;  u8 at, n, mul; } sx_lspart;

extern const sx_low sx_lows[SX_NMODE];
extern const sx_high sx_highs[SX_NHIGH];
extern const sx_lspart sx_lsps[SX_NLSP];
extern const u8 sx_lspseq[2][SX_NLSP], sx_msgbits[16];
extern const i8 * const sx_hlspb[2];
extern const i8 sx_gain7[384], sx_gain5[96];
extern const u16 sx_sg3[8], sx_sg1[2];
extern const u32 sx_olg[32], sx_hcg[16];

int sx_lowbits(int m);
int sx_highbits(int m);

enum {
  SN_LSP = 0, SN_QE = 5, SN_PG5 = 6, SN_PG7 = 7, SN_SG3 = 8, SN_SG1 = 9,
  SN_INN = 10, SN_INN2 = 19, SN_HLSP = 20, SN_FOLD = 24, SN_HCG = 26,
  SN_HINN = 27, SN_HINN2 = 30, SN_MODE = 31, SN_N = 32
};

#define SX_XMAX   72
#define SX_HMAX   32
#define SX_OMAX   256
#define SX_XLIM   1023
#define SX_XONE   256
#define SX_HONE   512
#define SX_NLW    16
#define SX_NLG    5
#define SX_TERMS  32
#define SX_DSTEP  16
#define SX_DN     (1024 + SX_DSTEP * SX_XMAX / 2 + 2 * SX_OMAX)
#define SX_TAPS   48
#define SX_NW     2
#define SX_W0     48
#define SX_W1     96

enum { SB_FREE, SB_HIGH, SB_GAIN, SB_LOW };
extern const u8 sx_weights[];

typedef struct {
  int ni, nh, no, q;
  u8 sh[SX_HMAX];
  i16 * a[SX_NW], * b[SX_NW];
} sx_net;

typedef struct sx_nets {
  sx_net net[SN_N];
  i16 lag[SX_NLAG], lagw[SX_NLG][SX_NLW];
  i16 * mem;
  u32 seq;
  int nw, la[SX_NW];
} sx_nets;

typedef struct {
  void (* acc)(i32 * s, const i16 * w, const i16 * x, int np, int n);
  void (* cor)(const i16 * s, i32 * c0, i32 * c1);
  u32 (* soft)(const i32 * s, int n, int shift, u32 * f);
  u32 (* upto)(const u32 * f, int n);
  int (* find)(const u32 * f, u32 t, u32 * lo);
  void (* norm)(const i32 * c, const u32 * f, int sh, int m, i32 te,
                const u16 * rsq, i16 * r);
  void (* learn)(i16 * w, const i16 * a, const i16 * b, int np, int n,
                 const i16 * r);
  void (* back)(const i16 * w, const i16 * a, int np, int n, i32 * g);
  void (* lags)(const i16 * a, const i16 * b, const i16 * v, const i16 * w,
                i32 * q);
  void (* taps)(const i16 (* t)[SX_TAPS], i32 * q);
  uint64_t (* power)(const i32 * y);
} sx_ops;
extern const sx_ops * sx_op, sx_ops_sse2, sx_ops_avx2;

void sx_net_prepare(void);
void sx_nets_init(sx_nets * n, int nw);
void sx_nets_free(sx_nets * n);
void sx_net_first(const sx_nets * n, int id, const i16 * x, int from, int upto,
                  i32 * s);
u32 sx_net_last(const sx_nets * n, int id, const i32 * s, i16 * h, u32 * f);
void sx_net_learn(sx_nets * n, int id, const i16 * x, const i16 * h,
                  const u32 * f, u32 tot, int v, int nw);

typedef struct {
  i32 exc[SX_HIST + SX_FRAME], inn[SX_HIST + SX_FRAME];
  i32 hin[SX_HIST + SX_FRAME];
  int prev, prev2, lag, lag2, gain, sg[4], qe, qe2, gn[3], wm[SX_NLAY];
  i32 q1[SX_NLP], q2[SX_NLP], h1[SX_NLAY][SX_NHP], h2[SX_NLAY][SX_NHP];
  i32 liy[4], lix[4], ehl[SX_NLAY][4];
  int fold[SX_NLAY][2], hcg[2];
} sx_state;

typedef struct { u8 ord, lsp, syn, lag, inn, per, la, two; } sx_cfg;

typedef struct {
  rc_enc * e;
  rc_dec * d;
  int nlay, fpp;
  const sx_cfg * k;
  u32 tick[SN_N];
  u8 was[SN_N];
  u8 * b;
  sz at, end;
  sx_nets nets;
  sx_state s;
  i16 x[SX_XMAX];
  u32 f[SX_OMAX];
  u16 * p;
  u8 * cn;
} sx_ctx;

int sx_init(sx_ctx * c, int cfg);
void sx_free(sx_ctx * c);
void sx_begin(sx_ctx * c, int layers, int fpp);
void sx_enc(sx_ctx * c, rc_enc * e, const u8 * b, sz n);
sz sx_dec(sx_ctx * c, rc_dec * d, u8 * b, sz cap);

#endif

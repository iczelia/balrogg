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

#ifndef BLR_L12F_H
#define BLR_L12F_H

#include "sys/common.h"

#define L12_NSB   32
#define L12_NS    36
#define L12_NGR   12
#define L12_NTAB  5
#define L12_NQ    17
#define L12_NOQ   255
#define L12_MAXFRAME 8192

typedef struct {
  u8 ver, layer, crc, bri, sri, pad, mode, mext, nch;
  int rate, br, bytes;
} l12_hdr;

typedef struct {
  u8 layer, nch, nsb, bound, tab, ns, first;
  u8 al[2][L12_NSB], qc[2][L12_NSB], si[2][L12_NSB], sf[2][L12_NSB][3];
  i16 q[2][L12_NSB][L12_NS];
  u32 odd[2][L12_NSB];
  int nodd, crcbits, endbit;
} l12_frame;

extern const u8 l12_qbits[L12_NQ];
extern const u16 l12_qlev[L12_NQ];

int l12_header(u32 h, int freeb, l12_hdr * f);
int l12_table(const l12_hdr * h);
void l12_shape(l12_frame * f, const l12_hdr * h, int tab);
int l12_albits(const l12_frame * f, int sb);
int l12_qclass(const l12_frame * f, int sb, int al);
int l12_sfmask(const l12_frame * f, int si);
void l12_sffill(u8 * sf, int si);
int l12_parse(l12_frame * f, const u8 * b, int len);
int l12_write(l12_frame * f, u8 * b, int len);
u32 l12_crc(const u8 * b, int nbits);

static INLINE int l12_grouped(const l12_frame * f, int qc) {
  return f->layer == 2 && (qc < 2 || qc == 3);
}

static INLINE int l12_chans(const l12_frame * f, int sb) {
  return sb < f->bound ? f->nch : 1;
}

#endif

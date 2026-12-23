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

#ifndef BLR_FM_H
#define BLR_FM_H

#include "flac/fl.h"
#include "sys/prof.h"

/*  One coder, two directions: d set decodes, else e encodes.  */
typedef struct { rc_enc * e;  rc_dec * d; } fl_rc;

#define FL_LIM 60

static INLINE int fl_bit(fl_rc * c, u32 * s, int bit) {
  if (c->d) return rc_dec_bit_packed(c->d, s, FL_LIM);
  rc_enc_bit_packed(c->e, s, FL_LIM, bit);
  return bit;
}

static INLINE int fl_bitp(fl_rc * c, u32 p0, int bit) {
  if (c->d) bit = rc_dec_bit_raw(c->d, p0);
  else rc_enc_bit_raw(c->e, p0, bit);
  PROF(prof_hook(NULL, p0, bit));
  return bit;
}

#ifdef BLR_PROFILE
#define FL_SITE(s) (prof_site = (s))
#else
#define FL_SITE(s) ((void) 0)
#endif

static INLINE uint64_t fl_raw(fl_rc * c, uint64_t v, int n) {
  if (c->d) v = rc_dec_bits(c->d, n);
  else rc_enc_bits(c->e, v, n);
  PROF(prof_sym(prof_site, 0, 1, 1u << MIN(n, 31)));
  return v;
}

static INLINE u32 fl_sym(fl_rc * c, u32 * t, int nb, u32 v) {
  u32 idx = 1;
  int i;
  for (i = nb - 1; i >= 0; i--)
    idx = idx * 2 + (u32) fl_bit(c, t + idx, (int) (v >> i & 1));
  return idx - (1u << nb);
}

static INLINE u32 fl_num(fl_rc * c, model * m, u32 v) {
  if (c->d) return mdl_dec(m, c->d);
  mdl_enc(m, c->e, v);
  return v;
}

/*  A level's model: the filters' sizes and the coder's inputs.  */
typedef struct {
  u8 on, om, kk, fs;
  u16 nn[3];
  u8 ns[3];
  u8 gn, gk, sse, two;
} fl_cfg;

typedef struct fl_mdl fl_mdl;

const fl_cfg * fl_cfg_of(int cfg);
fl_mdl * fl_mdl_new(const fl_cfg * c, int nch, int nsh);
void fl_mdl_free(fl_mdl * m);

/*  What FLAC's own predictor says of a sample, already in the sample's
    units: on 0 none, 1 a guess, 2 exact.  */
typedef struct { int on;  int64_t v; } fl_hint;

i32 fl_mdl_sample(fl_mdl * m, fl_rc * rc, int ch, int t, fl_hint h, i32 x,
                  int bps);
void fl_mdl_known(fl_mdl * m, int ch, i32 x);

#endif

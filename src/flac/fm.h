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

static INLINE int fl_dec_even(rc_dec * d, u32 p) {
  u32 sp, k;
  rc_dec_norm(d);
  sp = (d->range >> 16) * p;
  k = -(u32) (d->code >= sp);
  d->code -= sp & k;
  d->range = sp + ((d->range - 2 * sp) & k);
  return (int) (k & 1);
}

static INLINE void fl_enc_even(rc_enc * e, u32 p, int bit) {
  u32 sp = (e->range >> 16) * p, k = -(u32) bit;
  rc_addlow(e, sp & k);
  e->range = sp + ((e->range - 2 * sp) & k);
  rc_norm(e);
}

static INLINE int fl_bit_even(fl_rc * c, u32 * s, int bit) {
  u32 st = *s, p = rc_packed_prob(st);
  if (c->d) bit = fl_dec_even(c->d, p);
  else fl_enc_even(c->e, p, bit);
  REPORT(p, bit);
  *s = rc_adapt_packed(st, FL_LIM, bit);
  return bit;
}

static INLINE uint64_t fl_raw(fl_rc * c, uint64_t v, int n) {
  int i;
  if (c->d) {
    v = 0;
    Fi(n, v = v << 1 | (uint64_t) fl_dec_even(c->d, RC_PINIT));
  } else for (i = n - 1; i >= 0; i--)
    fl_enc_even(c->e, RC_PINIT, (int) (v >> i & 1));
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

#define FL_NS 4

typedef struct {
  u8 on, o1, ob, ol;
  u16 nn[FL_NS];
} fl_cfg;

typedef struct fl_mdl fl_mdl;

const fl_cfg * fl_cfg_of(int cfg);
fl_mdl * fl_mdl_new(const fl_cfg * c, int nch, int bps);
void fl_mdl_free(fl_mdl * m);

#define FL_HREL 4

typedef struct { int on;  int64_t v; } fl_hint;

int fl_mdl_groups(const fl_mdl * m);
int fl_mdl_span(const fl_mdl * m, int gi, int * c0);
void fl_mdl_skip(fl_mdl * m, int gi, const i32 * a, const i32 * b, u32 n,
                 int inc);
typedef void fl_group_fn(fl_mdl * m, fl_rc * rc, int gi, int md,
                         const int * t, const fl_hint * hint, i32 * v,
                         const int * bps);
fl_group_fn fl_mdl_group;
fl_group_fn * fl_mdl_fn(const fl_mdl * m);

#endif

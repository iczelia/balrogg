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

#ifndef BLR_TH_MODEL_H
#define BLR_TH_MODEL_H

#include "coder/rc.h"
#include "theora/pic.h"

typedef struct th_model th_model;
typedef struct th_state th_state;

int tm_level_cfg(int level);
int tm_cfg_ok(int cfg);
th_model * tm_new(int cfg, rc_enc * e, rc_dec * d);
void tm_free(th_model * m);
th_state * tm_state(const th_model * m, const th_setup * s);
void tm_state_free(th_state * t);
void tm_frame(th_model * m, th_state * t, const th_setup * s, th_frame * f);
int tm_sym(th_model * m, int id, int nb, u32 v, u32 ctx);
uint64_t tm_num(th_model * m, int id, uint64_t v);
uint64_t tm_raw(th_model * m, uint64_t v, int nb);
void tm_bytes(th_model * m, u8 * b, sz n);

#endif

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

#ifndef BLR_L12M_H
#define BLR_L12M_H

#include "mp3/l12f.h"
#include "coder/rc.h"

typedef struct l12_mdl l12_mdl;

int l12_cfg_known(int cfg);
void l12_tables_init(void);
l12_mdl * l12_mdl_new(int cfg, rc_enc * e, rc_dec * d);
void l12_mdl_free(l12_mdl * m);
u32 l12_mdl_num(l12_mdl * m, int slot, int nb, u32 v);
u32 l12_mdl_header(l12_mdl * m, u32 h);
int l12_mdl_frame(l12_mdl * m, l12_frame * f);
void l12_mdl_bytes(l12_mdl * m, u8 * b, sz n);
void l12_mdl_tail(l12_mdl * m, u8 * b, int pos, int end);

enum { L12_SKIND, L12_SCRC, L12_STAB, L12_SFREE, L12_SRAW, L12_NSLOT };

#endif

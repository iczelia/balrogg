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

#ifndef BLR_REP_H
#define BLR_REP_H

#include "coder/model.h"

typedef struct rep_ctx rep_ctx;

rep_ctx * rep_new(rc_enc * e, rc_dec * d);
void rep_free(rep_ctx * r);
int rep_enc(rep_ctx * r, const u8 * pk, sz n);
int rep_dec(rep_ctx * r, u8 * pk, sz room, sz * n);
void rep_put(rep_ctx * r, const u8 * pk, sz n);
int rep_worth(blr_file * f, int nhdr, const u8 * skip);

#endif

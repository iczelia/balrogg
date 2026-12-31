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

#ifndef BLR_FLSIDE_H
#define BLR_FLSIDE_H

#include "flac/fm.h"

typedef struct fl_side fl_side;

fl_side * fl_side_new(int cfg, int nch, int si_bps);
void fl_side_free(fl_side * S);
void fl_side_frame(fl_side * S, fl_rc * rc, fl_blk * k);

#endif

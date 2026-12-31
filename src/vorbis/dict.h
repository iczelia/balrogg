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

#ifndef BLR_VDICT_H
#define BLR_VDICT_H

#include "sys/common.h"

#define VD_BOOK_IDX  12
#define VD_TAIL_IDX  10
#define VD_SETUP_IDX 11

extern const u32 VD_NBOOK, VD_NTAIL, VD_NSETUP;
extern const u32 VD_BOOKBITS[], VD_TAILBITS[];
extern const u16 VD_RECIPE[];
extern const u8 VD_DATA[];

#endif

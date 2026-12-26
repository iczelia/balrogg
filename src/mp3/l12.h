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

#ifndef BLR_L12_H
#define BLR_L12_H

#include "sys/common.h"

int l12_level_cfg(int level);
int l12_sniff(const u8 * b, sz n, int eof, int loose);
int l12_is_archive(const char * path);
int l12_pack(const char * in, const char * out, int cfg);
int l12_unpack(const char * in, const char * out);

#endif

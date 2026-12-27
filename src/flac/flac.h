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

#ifndef BLR_FLAC_H
#define BLR_FLAC_H

#include "sys/common.h"

#define FLAC_CFG0 900

enum { FLAC_NATIVE = 1, FLAC_OGG = 2 };

int flac_kind(const u8 * b, sz n);
int flac_sniff(const char * path);
int flac_is_archive(const char * path);
int flac_config(int cfg);
int flac_level_cfg(int level, sz len);
int flac_pack(const char * in, const char * out, int cfg);
int flac_unpack(const char * in, const char * out);

#endif

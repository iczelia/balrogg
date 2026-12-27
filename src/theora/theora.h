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

#ifndef BLR_THEORA_H
#define BLR_THEORA_H

#include "sys/common.h"

int theora_sniff(const char * path);
int theora_is_archive(const char * path);
int theora_pack(const char * in, const char * out, int level);
int theora_unpack(const char * in, const char * out, int level);

#endif

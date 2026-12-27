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

#ifndef BLR_SPEEX_H
#define BLR_SPEEX_H

#include "fmt/oggsec.h"

void sx_prepare(void);
int spx_level_cfg(int level);
void spx_pack(const char * in, const char * out, const ogg_cfgs * c);
int spx_unpack(const char * in, const char * out);
int spx_is_archive(const char * path);
void spx_sec_enc(ogg_demux * d, int i, archive * a, int cfg, const char * in);
void spx_sec_dec(const ogg_sec * q, archive * a, sz first, blr_file * out,
                 const char * in);

#endif

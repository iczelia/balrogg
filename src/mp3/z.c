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

#include "mp3/znames.h"
#include "mp3/zcodec.c"
#include "mp3/zhufftab.c"
#include "mp3/zhuff.c"
#include "mp3/zcoef.c"
#include "mp3/zmframe.c"
#undef RATES
#undef BIAS
#include "mp3/zlsf.c"
#include "mp3/zpart23.c"
#undef RATES
#undef BIAS
#include "mp3/zscf.c"
#define code_field side_code_field
#include "mp3/zside.c"
#undef code_field
#undef RATES
#undef BIAS
#define code_regions frame_code_regions
#define code_granule frame_code_granule
#include "mp3/zframe.c"
#undef code_regions
#undef code_granule
#include "mp3/zread.c"
#include "mp3/zwrite.c"
#include "mp3/zhdr.c"
#include "mp3/zrc.c"
#include "mp3/zstdtab.c"
#include "mp3/ztab.c"
#include "mp3/zapi.c"

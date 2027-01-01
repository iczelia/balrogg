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

#include "flac/fm.h"

#define CTOP 5
#define CSMALL 3
#define CSHORT 7
#define SHORT 65536
#define MID 131072

static const u8 LEVELS[BLR_NLEV] = {
  0, 1, 2, 2, 3, 3, 4, 4, 4, 4, 4, 4, 5, 5, 5, 5, 6, 6, 6, 6
};

int flac_config(int cfg) { return fl_cfg_of(cfg - FLAC_CFG0) != NULL; }

int flac_level_cfg(int level, sz len, sz top) {
  int c = LEVELS[CLAMP(level, 1, BLR_NLEV) - 1], s = top <= MID;
  int k = s ? CSMALL : CTOP;
  return FLAC_CFG0 + (c >= k && len <= (s ? MID : SHORT) ? CSHORT : c);
}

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

#ifndef BLR_OGGSEC_H
#define BLR_OGGSEC_H

#include "fmt/arc.h"
#include "fmt/ogg.h"

/*  Where the codecs of an Ogg file meet: the configurations of each by
    class, and the coders of the sections after the first.  */
#define OGG_NCLS 8
typedef struct ogg_cfgs { int vorbis[OGG_NCLS], opus[OGG_NCLS]; } ogg_cfgs;

void ogg_sec_enc(ogg_demux * d, int i, archive * a, const ogg_cfgs * c,
                 const char * in);
void ogg_sec_dec(const ogg_sec * q, archive * a, sz first, blr_file * out,
                 const char * in);
sz ogg_sec_arcs(const ogg_ext * x, sz most);
/*  Decode the sections after the first that come at places from to upto
    of the order the file needs; own: the archive stream of section 1.  */
void ogg_sec_run(const ogg_ext * x, archive * a, sz own, int from, int upto,
                 blr_file * out, const char * in);
int ogg_pack_all(const char * in, const char * out, const ogg_cfgs * c,
                 int probe);

#endif

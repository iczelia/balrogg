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

#include "fmt/oggsec.h"
#include "vorbis/vorbis.h"
#include "opus/opus.h"
#include "speex/speex.h"

typedef char ogg_ncls_fits[VC_N <= OGG_NCLS && OC_N <= OGG_NCLS ? 1 : -1];

int ogg_pack_all(const char * in, const char * out, const ogg_cfgs * c,
                 int probe) {
  blr_file * raw = bf_open(in, 0);
  ogg_demux d;
  int k;
  ogg_demux_open(&d, raw, OGG_VORBIS | OGG_OPUS | OGG_SPEEX, OGG_OPUS);
  k = d.codecs;
  ogg_demux_close(&d);  bf_close(raw);
  if (!k) k = probe;
  if (k & OGG_OPUS) return opus_pack_mix(in, out, c->opus, c);
  if (k & OGG_SPEEX) spx_pack(in, out, c);
  else vb_pack_level(in, out, c->vorbis);
  return BLR_EXIT_OK;
}

void ogg_sec_enc(ogg_demux * d, int i, archive * a, const ogg_cfgs * c,
                 const char * in) {
  switch (d->sec[i].codec) {
  case OGG_VORBIS:  vb_sec_enc(d, i, a, c->vorbis, in);  return;
  case OGG_SPEEX:  spx_sec_enc(d, i, a, c->speex, in);  return;
  }
  FATAL_CODE(BLR_EXIT_INTERNAL, "internal: no coder for Ogg section %d", i);
}

void ogg_sec_dec(const ogg_sec * q, archive * a, sz first, blr_file * out,
                 const char * in) {
  FATAL_UNLESS(first <= a->n && q->narc <= a->n - first,
               "%s: invalid Ogg section", in);
  switch (q->codec) {
  case OGG_VORBIS:  vb_sec_dec(q, a, first, out, in);  return;
  case OGG_SPEEX:  spx_sec_dec(q, a, first, out, in);  return;
  }
  FATAL("%s: no coder for an Ogg section of codec %d", in, q->codec);
}

sz ogg_sec_arcs(const ogg_ext * x, sz most) {
  sz n = 0;
  int i;
  for (i = 1; i < x->nsec; i++) {
    FATAL_UNLESS(x->sec[i].narc <= most - n,
                 "invalid Ogg section");
    n += x->sec[i].narc;
  }
  return n;
}

void ogg_sec_run(const ogg_ext * x, archive * a, sz own, int from, int upto,
                 blr_file * out, const char * in) {
  int i, j;
  for (i = from; i < upto; i++) {
    int k = x->sorder[i];
    sz at = own;
    if (!k) continue;
    for (j = 1; j < k; j++) at += x->sec[j].narc;
    ogg_sec_dec(x->sec + k, a, at, out, in);
  }
}

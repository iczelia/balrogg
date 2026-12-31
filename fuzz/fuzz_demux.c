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

#define FZ_TAG "demux"
#include "harness.h"

static void fixcrc(u8 * b, sz n) {
  sz at;
  ogg_page p;
  for (at = 0; at + OGG_HDRMIN <= n; at++) {
    sz got;
    if (b[at] != 'O' || memcmp(b + at, "OggS", 4)) continue;
    got = ogg_parse(&p, b + at, n - at);
    if (got) ogg_crc_set(b + at, got);
  }
}

int LLVMFuzzerTestOneInput(const uint8_t * data, size_t size) {
  blr_file * raw, * out, * s, * g, * dst;
  ogg_demux d;
  ogg_ext x;
  u8 * b;
  sz n = size - 1, at;
  int codecs, lead, i;
  if (size < 2 || size > (1u << 20)) return 0;
  b = xmalloc(n);
  memcpy(b, data + 1, n);
  if (!(data[0] & 2)) fixcrc(b, n);
  raw = bf_memory(b, n);
  codecs = data[0] & 4 ? OGG_VORBIS | OGG_OPUS | OGG_SPEEX
         : data[0] & 1 ? OGG_OPUS : OGG_VORBIS;
  lead = data[0] & 1 ? OGG_OPUS : OGG_VORBIS;
  if (!ogg_demux_open(&d, raw, codecs, lead)) {
    out = bf_heap();  s = g = NULL;
    out->seq = (data[0] & 8) != 0;
    Fi(d.nsec, d.sec[i].narc = 1);
    if (d.gaps.n) {
      g = bf_heap();
      ogg_gaps_enc(&d.gaps, raw, g);
    }
    if (ogg_demux_ext(&d)) {
      s = bf_heap();
      ogg_demux_enc(&d, s);
      ogg_ext_load(&x, s, 0, s->len, n);
    } else ogg_ext_none(&x);
    dst = ogg_ext_place(&x, out, NULL, n, g, 0, g ? g->len : 0);
    Fi(d.nsec, {
      const ogg_sec * q = d.sec + x.sorder[i];
      bf_copy(dst, q->view, 0, q->view->len); });
    ogg_ext_finish(&x, out);
    ogg_ext_free(&x);  bf_close(s);  bf_close(g);
    if (out->len != n) fz_die("the demultiplexer changed the length");
    for (at = 0; at < n; at++)
      if (bf_get(out, at) != b[at]) fz_die("the demultiplexer changed a byte");
    bf_close(out);
  }
  ogg_demux_close(&d);
  bf_close(raw);
  xfree(b);
  return 0;
}

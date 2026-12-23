#define FZ_TAG "demux"
#include "harness.h"

/*  The Ogg demultiplexer without a coder: the fuzz bytes, their Ogg page
    checksums made valid, go through ogg_demux_open; the coder's view is
    copied as if a coder had reproduced it, and the strips, the page order
    and the gaps are put back.  The result must equal the input.  */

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
  blr_file * raw, * out, * s;
  ogg_demux d;
  u8 * b;
  sz n = size - 1, at;
  if (size < 2 || size > (1u << 20)) return 0;
  b = xmalloc(n);
  memcpy(b, data + 1, n);
  if (!(data[0] & 2)) fixcrc(b, n);
  raw = bf_memory(b, n);
  if (!ogg_demux_open(&d, raw, data[0] & 1 ? OGG_OPUS : OGG_VORBIS)) {
    out = bf_heap();
    bf_copy(out, d.view, 0, d.view->len);
    if (ogg_demux_ext(&d)) {
      s = bf_heap();
      ogg_demux_enc(&d, s);
      ogg_demux_dec(out, s, 0, s->len);
      bf_close(s);
    }
    if (d.gaps.n) {
      s = bf_heap();
      ogg_gaps_enc(&d.gaps, raw, s);
      ogg_gaps_dec(out, s, 0, s->len);
      bf_close(s);
    }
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

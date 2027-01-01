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

#include "t_harness.h"
#include "coder/cm.h"
#include "sys/cpu.h"
#include "sys/crc.h"
#include "fmt/arc.h"
#include "coder/model.h"
#include "fmt/ogg.h"
#include "sys/map.h"
#include "mod/mod.h"
#include "it/it.h"
#include "flac/fl.h"
#include "coder/acm.h"
#include "mp3/zvec.h"
#include "vorbis/xc.h"
#include <errno.h>
#if defined(HAVE_FORK) && defined(HAVE_WAITPID) && \
    defined(HAVE_SYS_WAIT_H) && defined(HAVE_UNISTD_H)
#include <sys/wait.h>
#include <unistd.h>
#define T_FORK 1
#endif
#if !defined(BLR_WIN32) && !defined(BLR_DOS) && !defined(BLR_WASI)
#include <sys/stat.h>
#include <unistd.h>
#define T_MODES 1
#endif
#if defined(BLR_REGION_CHECK) || defined(__SANITIZE_ADDRESS__)
#define T_RGWRITES 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define T_RGWRITES 1
#endif
#endif

typedef struct { u8 * b;  sz n, cap; } dx_buf;

static void dx_put(dx_buf * o, const u8 * d, sz n) {
  o->b = xgrow(o->b, &o->cap, o->n + n + 1, 1, 65536);
  memcpy(o->b + o->n, d, n);  o->n += n;
}

typedef struct { u32 serial, seq, left;  int kind, live; } dx_gst;

static void dx_emit(dx_buf * o, ogg_page * p, const u8 * body) {
  u8 * img = xmalloc(OGG_HDRMIN + OGG_MAXSEG + OGG_MAXSEG * OGG_MAXSEG);
  ogg_pack(p);
  dx_put(o, img, xt_ogg_emit(p, img, body));
  xfree(img);
}

static void dx_gen(dx_buf * o, xt_rng * r, int codec) {
  const char * const MAGIC[] = { "\001vorbis",
                                 codec & OGG_SPEEX ? "Speex   " : "OpusHead",
                                 "\200theora", "fishead" };
  dx_gst st[4];
  u8 * body = xmalloc(OGG_MAXSEG * OGG_MAXSEG);
  int ns = 1 + (int) xt_next(r, 4), i, k, pages = 4 + (int) xt_next(r, 60);
  ogg_page p;
  Fi(ns,
    st[i].serial = xt_next(r, 0xFFFFFFFFUL);  st[i].seq = 0;  st[i].left = 0;
    st[i].kind = i == 0 || xt_next(r, 3)
                 ? (codec == OGG_VORBIS ? 0
                    : codec == OGG_OPUS || codec == OGG_SPEEX ? 1
                                            : (int) xt_next(r, 2))
                 : 2 + (int) xt_next(r, 2);
    st[i].live = 1);
  Fi(ns,
    sz m = strlen(MAGIC[st[i].kind]);
    memset(&p, 0, sizeof p);
    p.type = 2;  p.serial = st[i].serial;  p.seq = st[i].seq++;  p.np = 1;
    p.plen[0] = (u32) (m + 20 + xt_next(r, 40));
    memcpy(body, MAGIC[st[i].kind], m);
    Fk((int) (p.plen[0] - m), body[m + (sz) k] = (u8) xt_next(r, 256));
    dx_emit(o, &p, body));
  Fi(pages,
    dx_gst * g = st + xt_next(r, (u32) ns);
    sz at = 0, room = 200 + xt_next(r, 3000);
    int np = 1 + (int) xt_next(r, 8);
    memset(&p, 0, sizeof p);
    p.serial = g->serial;  p.seq = g->seq++;
    if (!xt_next(r, 40)) { p.seq++;  g->seq++; }
    p.glo = (u32) i * 1024;
    if (g->left) {
      u32 take = g->left;
      p.type |= 1;
      if (take > room) { take = (u32) (room / OGG_MAXSEG + 1) * OGG_MAXSEG;
                         if (take >= g->left) take = g->left; }
      p.plen[p.np++] = take;  g->left -= take;
      if (g->left) { p.tail = 1;  np = 0; }
      at += take;
    }
    for (k = 0; k < np && p.np < 200; k++) {
      u32 len = (u32) xt_next(r, 900);
      if (at + len > room && len >= OGG_MAXSEG && !xt_next(r, 2)) {
        u32 take = (u32) (1 + xt_next(r, len / OGG_MAXSEG)) * OGG_MAXSEG;
        if (take < len) {
          p.plen[p.np++] = take;  p.tail = 1;  g->left = len - take;  break;
        }
      }
      p.plen[p.np++] = len;  at += len;
    }
    { sz n = 0;
      Fk(p.np, n += p.plen[k]);
      Fk((int) n, body[k] = (u8) xt_next(r, 256)); }
    if (!xt_next(r, 25)) p.type |= 4;
    if (!xt_next(r, 30)) {
      u8 j[64];
      Fk(64, j[k] = (u8) xt_next(r, 256));
      dx_put(o, j, 1 + xt_next(r, 64));
    }
    { sz before = o->n;
      dx_emit(o, &p, body);
      if (!xt_next(r, 40)) o->b[before + o->n / 2 % (o->n - before)] ^= 0x10; });
  if (xt_next(r, 2) && o->n > 64) o->n -= xt_next(r, (u32) MIN(o->n / 2, 5000));
  xfree(body);
}

static int dx_trip(const u8 * img, sz n, int codecs, int lead, int inorder,
                   int * mux, int * strip, int * kept, int * mixed,
                   int * staged) {
  blr_file * raw = bf_memory(img, n), * out, * s = NULL, * g = NULL, * dst;
  ogg_demux d;
  ogg_ext x;
  int same = 1, i;
  sz at;
  if (ogg_demux_open(&d, raw, codecs, lead)) {
    ogg_demux_close(&d);  bf_close(raw);
    return 1;
  }
  (*kept)++;
  *mux += d.mux != 0;  *strip += d.npatch != 0;  *mixed += d.nsec > 1;
  out = bf_heap();  out->seq = inorder;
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
  *staged += x.stage;
  Fi(d.nsec, {
    const ogg_sec * q = d.sec + x.sorder[i];
    bf_copy(dst, q->view, 0, q->view->len); });
  ogg_ext_finish(&x, out);
  ogg_ext_free(&x);  bf_close(s);  bf_close(g);
  same = out->len == n;
  for (at = 0; same && at < n; at++) same = bf_get(out, at) == img[at];
  ogg_demux_close(&d);  bf_close(out);  bf_close(raw);
  return same;
}

static void t_demux(void) {
  xt_rng r;
  int i, bad = 0, mux = 0, strip = 0, kept = 0, mixed = 0, staged = 0;
  xt_section_begin("Ogg demultiplexer");
  xt_seed(&r, 20261223UL);
  Fi(xt_level > 1 ? 3000 : 600,
    dx_buf o;
    const int other = i % 5 == 4 ? OGG_SPEEX : OGG_OPUS;
    int codec = i % 3 == 2 ? OGG_VORBIS | other : i & 1 ? other : OGG_VORBIS;
    o.b = NULL;  o.n = o.cap = 0;
    dx_gen(&o, &r, codec);
    if (!dx_trip(o.b, o.n, codec, codec == OGG_VORBIS ? OGG_VORBIS : other,
                 (i >> 1) & 1, &mux, &strip, &kept, &mixed, &staged)) {
      if (!bad++) CHECK(0, "random Ogg stream %d does not round-trip", i);
    }
    xfree(o.b));
  CHECK(!bad, "%d random Ogg streams of %d do not round-trip", bad, i);
  CHECK(kept > i / 2 && mux > 10 && strip > 10 && mixed > 10 && staged > 10,
        "random streams: %d kept, %d interleaved, %d stripped, %d mixed, "
        "%d through scratch", kept, mux, strip, mixed, staged);
}

static xt_rng rng;

static void t_mapping(void) {
  blr_map m;
  sz i, n = BLR_IO_CHUNK + 37;
  int bad = 0;
  xt_section_begin("zeroed mappings");
  bm_alloc(&m, n);
  Fi(n, if (m.p[i]) bad = 1;  m.p[i] = (u8) (i * 17));
  CHECK(!bad && m.p[n - 1] == (u8) ((n - 1) * 17),
        "anonymous allocation is zeroed and writable through its last byte");
  CHECK(!blr_no_mmap || m.heap, "--no-mmap forces heap allocation");
  bm_free(&m);  bm_free(&m);
  CHECK(!m.p && !m.len, "mapping can be released twice");
}

static int rg_cycle(void * p) {
  sz * d = p, u0;
  u8 * w = xmalloc((sz) 1 << 20), * v;
  u0 = blr_cur_op->used;
  v = xmalloc(1800);  xfree(v);
  v = xmalloc(1100);  xfree(v);
  *d = u0 - blr_cur_op->used;
  xfree(w);
  return 0;
}

static void t_region(void) {
  u8 * p[48], * v;
  sz i, j, n = 0, d = 1;
  int bad = 0;
  blr_op o;
  xt_section_begin("region");
  v = rg_take(5000, 0);
  if (!v) { CHECK(1, "no region on this host");  return; }
  CHECK(rg_owns(v) && rg_size(v) == 5000 && !rg_owns(&n),
        "a region block is owned and knows its size");
  rg_give(v);
  Fi(48, n = 1024 + i * 2731;  p[i] = xmalloc(n);  memset(p[i], 0xff, n));
  Fi(48, xfree(p[i]));
  Fi(48,
    n = 1024 + (47 - i) * 2731;  p[i] = xcalloc(n, 1);
    Fj(n, bad |= p[i][j]));
  CHECK(!bad, "xcalloc blocks are zero after reuse");
  Fi(48, xfree(p[i]));
  v = xmalloc(1500);
  Fi(1500, v[i] = (u8) (i * 7));
  for (n = 3000; n <= ((sz) 6 << 20); n *= 2) {
    v = xrealloc(v, n);
    Fi(1500, bad |= v[i] != (u8) (i * 7));
  }
  v = xrealloc(v, 1200);
  Fi(1200, bad |= v[i] != (u8) (i * 7));
  CHECK(!bad, "xrealloc keeps a block's bytes as it grows and shrinks");
  xfree(v);
  v = xmalloc((sz) 600 << 10);  memset(v, 0x5a, (sz) 600 << 10);  xfree(v);
  v = xcalloc((sz) 600 << 10, 1);
  Fi(((sz) 600 << 10), bad |= v[i]);
  CHECK(!bad, "a large block reads as zero after its pages are given back");
  xfree(v);
  CHECK(!rg_walk(), "every block of the region is consistent");
  blr_op_init(&o, 0);
  CHECK(!blr_op_run(&o, rg_cycle, &d) && !d,
        "a block reused from a larger class is charged what it gives back");
  blr_op_free(&o);
}

#ifdef T_FORK
static int t_dies(void (*body)(void)) {
  int st;
  pid_t c;
  fflush(NULL);
  c = fork();
  if (c < 0) return 0;
  if (!c) {
    if (!freopen("/dev/null", "w", stderr)) _exit(0);
    body();  _exit(0);
  }
  while (waitpid(c, &st, 0) < 0) if (errno != EINTR) return 0;
  return !WIFEXITED(st) || WEXITSTATUS(st);
}

static void d_twice(void) { u8 * p = xmalloc(3000);  xfree(p);  xfree(p); }
static void d_wild(void) { u8 * p = xmalloc(3000);  xfree(p + 64); }
static void d_header(void) {
  volatile u8 * p = xmalloc(3000);
  p[-12] ^= 0x55;
  if (rg_walk()) abort();
}
#ifdef T_RGWRITES
static void d_past(void) {
  volatile u8 * p = xmalloc(3000);
  p[3000] = 1;  xfree((u8 *) p);
}
static void d_after(void) {
  volatile u8 * p = xmalloc(3000);
  int i;
  xfree((u8 *) p);  p[100] = 1;
  Fi(600, xfree(xmalloc(2000)));
}
#endif

static void t_region_dies(void) {
  u8 * v = rg_take(5000, 0);
  xt_section_begin("region damage");
  if (!v) { CHECK(1, "no region on this host");  return; }
  rg_give(v);
  CHECK(t_dies(d_twice), "a block freed twice stops the program");
  CHECK(t_dies(d_wild), "freeing a pointer into a block stops the program");
  CHECK(t_dies(d_header), "an overwritten header is found");
#ifdef T_RGWRITES
  CHECK(t_dies(d_past), "a write past a block's end is found");
  CHECK(t_dies(d_after), "a write to a freed block is found");
#endif
}
#endif

static void t_file_windows(void) {
  const char * path = xt_tmp("window.bin"), * path2 = xt_tmp("window-copy.bin");
  blr_file * f = bf_open(path, 1), * copy = bf_open(path2, 1);
  sz n = 3 * BLR_IO_CHUNK + 17, i;
  u8 * expected = xmalloc(n + 1), * actual = xmalloc(n + 1);
  static const sz marks[] = { 0, BLR_IO_CHUNK - 1, BLR_IO_CHUNK,
                              2 * BLR_IO_CHUNK + 1 };
  int bad = 0;
  xt_section_begin("file windows");
  Fi(n, expected[i] = (u8) (i * 29 + i / 251));
  bf_write(f, 0, expected, n);
  Fi(ARRAY_LEN(marks),
    sz at = marks[i];
    expected[at] ^= 0xA7;
    bf_write(f, at, expected + at, 1));
  CHECK(bf_get(f, 0) == expected[0], "backward read after overwrite");
  expected[n] = 0x37;  bf_put(f, expected[n]);
  bf_copy(copy, f, 0, n + 1);
  bf_read(copy, 0, actual, n + 1);
  CHECK(!memcmp(actual, expected, n + 1),
        "file windows preserve overwrite and append");
  for (i = n + 1; i > 0; i -= MIN(i, (sz) 7919)) {
    sz at = i - MIN(i, (sz) 7919);
    if (bf_get(f, at) != expected[at]) bad = 1;
  }
  CHECK(!bad, "reverse reads across windows");
  bf_resize(f, n + 1 + 4096);
  bf_move(f, 4096, 0, n + 1);
  bf_read(f, 4096, actual, n + 1);
  CHECK(!memcmp(actual, expected, n + 1), "overlapping backwards expansion");
  bf_move(f, 0, 4096, n + 1);  bf_resize(f, n + 1);
  bf_read(f, 0, actual, n + 1);
  CHECK(f->len == n + 1 && !memcmp(actual, expected, n + 1),
        "overlapping forward compaction and truncation");
  bf_dropcache(f);  bf_readmeta(f, BLR_IO_CHUNK - 3, actual, 17);
  CHECK(!memcmp(actual, expected + BLR_IO_CHUNK - 3, 17),
        "metadata reads span windows after dropping the cache");
  bf_close(f);  bf_close(copy);
  CHECK(xt_file_size(path) == (long) n + 1,
        "closing removes mapped output padding");
  f = bf_open(path, 0);  bf_read(f, 0, actual, n + 1);
  CHECK(!memcmp(actual, expected, n + 1), "reopened input matches the output");
  bf_dropcache(f);
  CHECK(bf_get(f, n) == expected[n], "input can be read after unmapping");
  bf_close(f);  xfree(expected);  xfree(actual);
  xt_unlink(path);  xt_unlink(path2);
}

#ifdef T_MODES
static int private_path(const char * path) {
  struct stat st;
  return path && !stat(path, &st) && !(st.st_mode & 077);
}

static int temps_body(void * p) {
  blr_file * f = bf_scratch(xt_tmp("scratch.out"));
  int * ok = p;
  ok[0] = private_path(bf_temp());
  ok[1] = private_path(f->tmp);
  bf_close(f);
  return 0;
}

static void t_temps(void) {
  blr_op o;
  int ok[2] = { 0, 0 };
  xt_section_begin("temporary files");
  blr_op_init(&o, 0);
  CHECK(!blr_op_run(&o, temps_body, ok) && ok[0] && ok[1],
        "temporary and scratch files are private");
  blr_op_free(&o);
}

static int open_body(void * p) {
  bf_close(bf_open((const char *) p, 1));
  return 0;
}

static int kept(const char * path) {
  struct stat st;
  return !stat(path, &st) && (st.st_mode & 07777) == 0600 &&
         xt_file_size(path) == 7 && xt_file_contains(path, "keep me");
}

static void t_links(void) {
  const char * v = xt_tmp("victim.bin"), * s = xt_tmp("victim.lnk");
  const char * h = xt_tmp("victim.hl"), * name[2];
  fmeta m;
  blr_op o;
  int i, rc;
  xt_section_begin("outputs through links");
  memset(&m, 0, sizeof m);  m.has = FM_MODE | FM_TIME;  m.mode = 0644;
  xt_unlink(s);  xt_unlink(h);
  xt_spew(v, (const u8 *) "keep me", 7);
  if (chmod(v, 0600) || symlink(v, s) || link(v, h)) {
    CHECK(0, "make a symbolic and a hard link");  return;
  }
  name[0] = s;  name[1] = h;
  Fi(2,
    blr_op_init(&o, 0);
    rc = blr_op_run(&o, open_body, (void *) name[i]);
    blr_op_free(&o);
    CHECK(rc && kept(v), "an output through a %s link is refused",
          i ? "hard" : "symbolic");
    CHECK(bf_meta_set(name[i], &m) && kept(v),
          "details are not set through a %s link", i ? "hard" : "symbolic"));
  xt_unlink(s);  xt_unlink(h);  xt_unlink(v);
}
#endif

static void t_chunks(void) {
  const char * path = xt_tmp("chunks.blr");
  blr_file * output = bf_open(path, 1), * st[3], * input;
  archive a, b;
  u8 * data = xmalloc(BLR_IO_CHUNK + 257), * got = xmalloc(BLR_IO_CHUNK + 257);
  sz i, n;
  int ok;
  xt_section_begin("interleaved archive chunks");
  Fi(BLR_IO_CHUNK + 257, data[i] = (u8) (i * 71 + i / 113));
  arc_init(&a, 0, 9);  arc_begin(&a, output);
  Fi(3, st[i] = arc_newstream(&a));
  bf_write(st[2], 0, data, BLR_IO_CHUNK + 257);
  bf_write(st[1], 0, data, BLR_IO_CHUNK + 17);
  bf_write(st[2], st[2]->len, data, BLR_IO_CHUNK);
  bf_write(st[0], 0, data, 19);
  arc_finish(&a);  n = output->len;
  CHECK(arc_size(&a) == n, "chunk framing size accounting");
  arc_free(&a);  bf_close(output);
  input = bf_open(path, 0);  arc_read(&b, input);
  CHECK(b.n == 3 && b.s[2].len == 2 * BLR_IO_CHUNK + 257,
        "chunk parser restores logical stream lengths");
  bf_read(b.s[1].file, 0, got, BLR_IO_CHUNK + 17);
  ok = !memcmp(got, data, BLR_IO_CHUNK + 17);
  bf_read(b.s[2].file, BLR_IO_CHUNK + 257, got, BLR_IO_CHUNK);
  CHECK(ok && !memcmp(got, data, BLR_IO_CHUNK),
        "logical reads span physically interleaved chunks");
  arc_free(&b);  bf_close(input);
  xfree(data);  xfree(got);  xt_unlink(path);
}

static void t_ilog(void) {
  static const u32 v[] = { 0, 1, 2, 3, 4, 7, 8, 255, 256, 0x7FFFFFFFUL,
                           0x80000000UL, 0xFFFFFFFFUL };
  static const u32 want[] = { 0, 1, 2, 2, 3, 3, 4, 8, 9, 31, 32, 32 };
  sz i;
  xt_section_begin("ilog");
  Fi(ARRAY_LEN(v),
    CHECK(blr_ilog(v[i]) == want[i], "ilog(%lu) = %lu, expected %lu",
          (unsigned long) v[i], (unsigned long) blr_ilog(v[i]),
          (unsigned long) want[i]));
}

static void t_crc(void) {
  static const u8 check[] = "123456789";
  u8 short_page[OGG_HDRMIN] = { 0 };
  xt_section_begin("Ogg CRC");
  CHECK(ogg_crc(check, sizeof check - 1) == 0x89A1897FUL,
        "known CRC vector");
  CHECK(!ogg_crc_ok(short_page, OGG_HDRMIN - 1),
        "short page accepted by CRC check");
}

static void t_crc32c(void) {
  static const u8 check[] = "123456789";
  u8 v[4][32], * b = xmalloc(65536 + 16);
  const u32 want[4] = {
    0x8A9136AAUL, 0x62A8AB43UL, 0x46DD794EUL, 0x113FDB5CUL
  };
  static const sz edge[12] = {
    767, 768, 769, 775, 776, 24575, 24576, 24577, 24583, 25351, 49152, 65536
  };
  const char * name;
  crc32c_fn f;
  int i, j, k;
  xt_section_begin("CRC-32C");
  Fi(32,
    v[0][i] = 0;  v[1][i] = 0xFF;  v[2][i] = (u8) i;  v[3][i] = (u8) (31 - i));
  Fi(65536 + 16, b[i] = (u8) xt_next(&rng, 256));
  CHECK(crc32c(0, check, 9) == 0xE3069283UL, "crc32c of 123456789 is %08lx",
        (unsigned long) crc32c(0, check, 9));
  for (k = 0; (f = crc32c_impl(k, &name)); k++) {
    int ok = 1;
    CHECK(f(0, check, 9) == 0xE3069283UL && f(0, check, 0) == 0,
          "%s: check value", name);
    Fi(4, CHECK(f(0, v[i], 32) == want[i], "%s: RFC 3720 vector %d", name, i));
    Fi(400 + 12,
      sz at = xt_next(&rng, 16);
      sz n = i < 100 ? (sz) i : i < 250 ? xt_next(&rng, 4097)
           : i < 400 ? xt_next(&rng, 65537) : edge[i - 400];
      sz cut = n ? xt_next(&rng, (u32) n + 1) : 0;
      u32 r = crc32c_sw(0, b + at, n);
      if (f(0, b + at, n) != r ||
          f(f(0, b + at, cut), b + at + cut, n - cut) != r) ok = 0);
    CHECK(ok, "%s: equal to the portable CRC on random lengths, offsets and "
          "splits", name);
    xt_trace("CRC-32C implementation %s", name);
  }
  CHECK(k >= 1, "no CRC-32C implementation");
  Fj(2,
    CHECK(crc32c(0, b + j, 65536) == crc32c_sw(0, b + j, 65536),
          "crc32c dispatches to an equal implementation"));
  xfree(b);
}

static void t_short_init(void) {
  static const u8 b[4] = { 0x80, 0x12, 0x34, 0x56 };
  static const u32 want[5] = { 0, 0x80000000UL, 0x80120000UL, 0x80123400UL,
                               0x80123456UL };
  rc_dec d;
  sz i;
  xt_section_begin("rc short init");
  Fi(5,
    rc_dec_init(&d, b, i);
    CHECK(d.code == want[i] && d.range == 0xFFFFFFFFUL && d.pos == i,
          "rc_dec_init on a %lu-byte stream", (unsigned long) i));
}

static int roundtrip(sz nslots, sz n, int mode) {
  u16 * pe = xmalloc(nslots * sizeof *pe), * pd = xmalloc(nslots * sizeof *pd);
  u8 * slot = xmalloc(n), * bit = xmalloc(n);
  rc_enc e;  rc_dec d;
  sz i, len;
  int ok = 1;
  rc_probs_init(pe, nslots);  rc_probs_init(pd, nslots);
  rc_enc_init(&e);
  Fi(n,
    slot[i] = (u8) xt_next(&rng, (u32) nslots);
    bit[i] = (u8) (mode == 0 ? xt_next(&rng, 2) : mode == 1 ? 0 : mode == 2 ? 1
                             : xt_next(&rng, 100) < 97);
    rc_enc_bit(&e, pe + slot[i], bit[i]));
  len = rc_enc_finish(&e);
  rc_dec_init(&d, rc_enc_data(&e), len);
  Fi(n, if (rc_dec_bit(&d, pd + slot[i]) != bit[i]) { ok = 0;  break; });
  rc_enc_free(&e);
  xfree(pe);  xfree(pd);  xfree(slot);  xfree(bit);
  return ok;
}

static void t_coder(void) {
  static const sz ns[4] = { 1, 2, 8, 64 };
  static const sz nb[8] = { 1, 2, 3, 4, 5, 17, 200, 5000 };
  sz i, rounds = 400 * (sz) xt_level;
  int bad = 0;
  xt_section_begin("rc round trip");
  Fi(rounds, if (!roundtrip(ns[xt_next(&rng, 4)], nb[xt_next(&rng, 8)],
                            (int) (i % 4))) bad++);
  CHECK(!bad, "%d of %lu sequences failed", bad, (unsigned long) rounds);
}

static void t_coder_ad(void) {
  enum { N = 20000, NS = 16 };
  u16 pe[NS], pd[NS];
  u8 ce[NS], cd[NS], * bit = xmalloc(N), * slot = xmalloc(N);
  rc_enc e;  rc_dec d;
  sz i, len;
  int bad = 0, rail = 0;
  xt_section_begin("rc adaptive round trip");
  rc_probs_init(pe, NS);  rc_probs_init(pd, NS);
  memset(ce, 0, sizeof ce);  memset(cd, 0, sizeof cd);
  rc_enc_init(&e);
  Fi(N,
    slot[i] = (u8) xt_next(&rng, NS);
    bit[i] = (u8) (slot[i] < 4 ? 1 : slot[i] < 8 ? 0 : xt_next(&rng, 2));
    rc_enc_bit_ad(&e, pe + slot[i], ce + slot[i], RC_ALIM, bit[i]));
  len = rc_enc_finish(&e);
  rc_dec_init(&d, rc_enc_data(&e), len);
  Fi(N,
    if (rc_dec_bit_ad(&d, pd + slot[i], cd + slot[i], RC_ALIM) != bit[i])
      bad++);
  Fi(NS, if (!pe[i] || pe[i] == 0xFFFF) rail++);
  CHECK(!bad, "%d bits decoded wrong", bad);
  CHECK(!memcmp(pe, pd, sizeof pe) && !memcmp(ce, cd, sizeof ce),
        "encoder and decoder model state differ");
  CHECK(!rail, "%d probabilities reached a rail", rail);
  CHECK(ce[0] == RC_ALIM, "count capped at %d, not %d", ce[0], RC_ALIM);
  rc_enc_free(&e);  xfree(bit);  xfree(slot);
}

static void t_packed(void) {
  static const int limit[] = { 0, 1, RC_ALIM, RC_CNTMAX };
  u32 i, j;
  int bad = 0;
  xt_section_begin("rc packed initialization");
  Fi(ARRAY_LEN(limit),
    Fj(2,
      u8 count = 0;
      u32 p = rc_adapt(RC_PINIT, &count, limit[i], (int) j);
      if (rc_adapt_packed(0, limit[i], (int) j) !=
          ((p ^ RC_PINIT) | (u32) count << 16)) bad++));
  CHECK(!bad, "%d lazy initializations differ", bad);
}

static int head_same(const arc_head * a, int kind, int x, int y,
                     const fmeta * m) {
  return a->kind == kind && a->a == x && a->b == y && a->size == 12345 &&
         a->crc == 0xDEADBEEFu && a->meta.has == m->has &&
         (!(m->has & FM_TIME) || (a->meta.sec == m->sec &&
                                  a->meta.nsec == m->nsec)) &&
         (!(m->has & FM_MODE) || a->meta.mode == m->mode) &&
         (!(m->has & FM_OWNER) || (a->meta.uid == m->uid &&
                                   a->meta.gid == m->gid));
}

static void t_heads(void) {
  blr_op * o = blr_cur_op;
  fmeta save = o->meta;
  u8 h[ARC_HDRMAX];
  arc_head r;
  unsigned has;
  int k, bad = 0;
  sz n;
  xt_section_begin("archive headers");
  o->meta.sec = -(INT64_C(1) << 40);  o->meta.nsec = 999999999u;
  o->meta.mode = 07777;  o->meta.uid = 0xFFFFFFFFu;  o->meta.gid = 3;
  for (has = 0; has <= FM_ALL; has++)
    for (k = 1; k < ARC_KN; k++) {
      int b = k == ARC_KOGG ? ARC_FGAPS | ARC_FOPUS : k == ARC_KSTORE ? 0 : 5;
      o->meta.has = has;
      n = arc_head_put(h, k, k == ARC_KSTORE ? 0 : 200, b, 12345, 0xDEADBEEFu);
      if (n != arc_head_len() || arc_head_get(h, n, &r) || r.len != n ||
          !head_same(&r, k, k == ARC_KSTORE ? 0 : 200, b, &o->meta) ||
          arc_head_get(h, n - 1, &r) != ARC_ETRUNC) bad++;
    }
  CHECK(!bad, "%d header shapes failed to round-trip", bad);
  o->meta.has = FM_ALL;
  n = arc_head_put(h, ARC_KMP3, 1, 2, 12345, 0xDEADBEEFu);
  h[ARC_AT_META] |= 8;
  CHECK(arc_head_get(h, n, &r) == ARC_EBAD, "a reserved detail bit is refused");
  h[ARC_AT_META] &= 7;  h[ARC_HDRMIN + 8] = 0xFF;  h[ARC_HDRMIN + 11] = 0xFF;
  CHECK(arc_head_get(h, n, &r) == ARC_EBAD, "a nanosecond count above 1e9 is refused");
  arc_head_put(h, ARC_KN, 0, 0, 0, 0);
  CHECK(arc_head_get(h, n, &r) == ARC_EKIND, "an unknown kind is refused");
  arc_head_put(h, ARC_KOGG, 0, ARC_FOPUS | ARC_FSPEEX, 0, 0);
  CHECK(arc_head_get(h, n, &r) == ARC_EBAD, "Opus and Speex flags together are refused");
  h[ARC_MAGLEN] = 1;
  CHECK(arc_head_get(h, n, &r) == ARC_EVER, "another version is refused");
  o->nest = 1;
  CHECK(arc_head_put(h, ARC_KMP3, 0, 0, 0, 0) == ARC_HDRMIN,
        "nested archives keep no details");
  o->nest = 0;  o->meta = save;
}

static void t_container(void) {
  const char * path = xt_tmp("container.blr");
  u8 * blob = xmalloc(70000);
  sz i, j, k;
  int bad = 0;
  xt_section_begin("container");
  Fi(70000, blob[i] = (u8) xt_next(&rng, 256));
  Fi(7,
    archive a, b;
    blr_file * out = bf_open(path, 1), * in;
    arc_init(&a, (int) (i & 1), (int) i * 37);
    arc_begin(&a, out);
    Fj(i,
      blr_file * st = arc_newstream(&a);
      bf_write(st, 0, blob, j == 0 ? 1 : j * j * 700));
    arc_finish(&a);
    if (arc_size(&a) != out->len) bad++;
    arc_free(&a);  bf_close(out);
    in = bf_open(path, 0);
    arc_read(&b, in);
    if (b.n != i || b.opus != (i & 1) || b.cfg != (u8) (i * 37)) bad++;
    else
      Fk(b.n,
        sz want = k == 0 ? 1 : k * k * 700;
        u8 * got = xmalloc(want);
        if (b.s[k].len != want) bad++;
        else {
          bf_read(b.s[k].file, 0, got, want);
          if (memcmp(got, blob, want)) bad++;
        }
        xfree(got));
    arc_free(&b);  bf_close(in));
  xt_unlink(path);  xfree(blob);
  CHECK(!bad, "%d shapes failed to round-trip", bad);
}

static const mdl_cfg CFG[] = {
  { 3, 0, 0,  2, 0, 0 },  { 5, 1, 2,  8, 0, 1 },
  { 5, 1, 1,  1, 0, 1 },
  { 5, 1, 2,  8, 0, 2 },  { 3, 0, 0,  8, 1, 0 },
  { 4, 0, 0, 32, 1, 0 },
  { 2, 0, 0,  1, 0, 0 },  { 2, 1, 1,  1, 1, 0 },
  { 4, 1, 1,  8, 1, 2 },  { 5, 0, 0, 32, 1, 1 },
  { 3, 1, 2,  2, 1, 1 }
};

#define NCFG ((int) ARRAY_LEN(CFG))
#define NVAL 1024

static u32 vals[NVAL];
static int nval;

static void gen(const mdl_cfg * c) {
  u32 top = 1UL << c->depth, mask, i, s = 12345;
  nval = 0;
  for (i = 0; i < top && i < 32 && nval < NVAL - 8; i++) {
    u32 m = 1UL << i;
    s = s * 1103515245UL + 12345;
    vals[nval++] = 0;
    vals[nval++] = m;
    vals[nval++] = m | (m - 1);
    vals[nval++] = m | (s & (m - 1));
    if (c->sgn) { vals[nval++] = 0 - m;  vals[nval++] = 0 - (m | (m - 1)); }
  }
  mask = top >= 32 ? 0xFFFFFFFFUL : (1UL << top) - 1;
  while (nval < NVAL) {
    s = s * 1103515245UL + 12345;
    vals[nval++] = s >> 8 & mask;
  }
}

typedef struct { u32 a, b; } accum;

static u32 drive(const mdl_cfg * c, u32 v, accum * s) {
  if (c->order >= 2) { s->b += v;  v = s->b; }
  if (c->order >= 1) { s->a += v;  v = s->a; }
  return v;
}

static void t_model(void) {
  int i, k;
  xt_section_begin("value coder");
  Fk(NCFG,
    model me, md;
    accum s;
    rc_enc e;
    rc_dec d;
    sz len;
    int wrong = 0;
    gen(CFG + k);
    mdl_init(&me, CFG + k);  mdl_init(&md, CFG + k);
    rc_enc_init(&e);  s.a = s.b = 0;
    Fi(nval,
      if (i == nval / 2) { mdl_reset(&me);  s.a = s.b = 0; }
      mdl_enc(&me, &e, drive(CFG + k, vals[i], &s)));
    len = rc_enc_finish(&e);
    rc_dec_init(&d, rc_enc_data(&e), len);  s.a = s.b = 0;
    Fi(nval,
      if (i == nval / 2) { mdl_reset(&md);  s.a = s.b = 0; }
      if (drive(CFG + k, vals[i], &s) != mdl_dec(&md, &d)) wrong++);
    CHECK(!wrong, "cfg %d (depth %d): %d values decoded wrong", k,
          CFG[k].depth, wrong);
    CHECK(me.n == md.n && !memcmp(me.p, md.p, me.n * sizeof *me.p) &&
          !memcmp(me.cn, md.cn, me.n), "cfg %d: model memory diverged", k);
    xt_trace("cfg %-2d depth=%d %s -> %lu bytes", k, CFG[k].depth,
             CFG[k].sgn ? "signed" : "unsigned", (unsigned long) len);
    rc_enc_free(&e);  mdl_free(&me);  mdl_free(&md));
}

static void t_training_direction(cm_plain_fn kernel, const char * name) {
  static const int rates[] = { 16, 17, 31 };
  int i, bit;
  xt_section_begin(name);
  Fi(3, for (bit = 0; bit <= 1; bit++) {
    cm c;
    rc_enc e;
    u32 p = 0;
    memset(&c, 0, sizeof c);
    cm_new(&c, 1, 4, 1, rates[i]);
    rc_enc_init(&e);  cm_bind(&c, &e, NULL);
    kernel(&c, 0, 0, 0, &p, bit);
    CHECK(c.st[0].w[2] == (bit ? 8 : -8) * rates[i],
          "rate %d, bit %d: bias weight %d, expected %d", rates[i], bit,
          c.st[0].w[2], (bit ? 8 : -8) * rates[i]);
    rc_enc_free(&e);  cm_free(&c);
  });
}

static void t_plain_kernel(cm_bit_fn reference, cm_plain_fn plain,
                            int lr, const char * name) {
  cm a, b, c;
  rc_enc ea, eb;
  rc_dec d;
  blr_file * input = NULL;
  xt_rng r;
  u32 pa[64] = { 0 }, pb[64] = { 0 }, pc[64] = { 0 };
  sz la, lb;
  int i, j, same = 1, wrong = 0;
  xt_section_begin(name);
  xt_trace("learning rate %d", lr);
  memset(&a, 0, sizeof a);  memset(&b, 0, sizeof b);  memset(&c, 0, sizeof c);
  cm_new(&a, 3, 12, 8, lr);  cm_new(&b, 3, 12, 8, lr);
  cm_new(&c, 3, 12, 8, lr);
  Fi(3, Fj(8 * CM_NI,
    static const short weights[] = {
      32767, -32768, 129, -257, -1, 1, 1234, -2345
    };
    a.st[i].w[j] = b.st[i].w[j] = c.st[i].w[j] = weights[j % CM_NI]));
  rc_enc_init(&ea);  rc_enc_init(&eb);
  cm_bind(&a, &ea, NULL);  cm_bind(&b, &eb, NULL);
  Fj(2,
    xt_seed(&r, 17);
    Fi(8192,
      int st = (int) xt_next(&r, 3), sel = (int) xt_next(&r, 8);
      u32 h = xt_next(&r, 3000);
      int k = (int) xt_next(&r, 64);
      int bit = (int) ((xt_next(&r, 100) < 80) ^ (h & 1));
      if (!j) {
        reference(&a, st, sel, h, pa + k, bit);
        if (plain(&b, st, sel, h, pb + k, bit) != bit) wrong++;
      } else if (plain(&c, st, sel, h, pc + k, !bit) != bit) wrong++);
    if (!j) {
      la = rc_enc_finish(&ea);  lb = rc_enc_finish(&eb);
      CHECK(la == lb && !memcmp(rc_enc_data(&ea), rc_enc_data(&eb), la),
            "plain archive differs from the general kernel");
      input = bf_memory(rc_enc_data(&eb), lb);
      rc_dec_file(&d, input, 0, lb);
      d.avail = d.pos;
      cm_bind(&c, NULL, &d);
    });
  CHECK(!wrong, "plain kernel returned %d wrong bits", wrong);
  CHECK(d.base > 0, "plain decoder did not refill");
  Fi(3,
    if (memcmp(a.st[i].w, b.st[i].w, 8 * CM_NI * sizeof(short)) ||
        memcmp(b.st[i].w, c.st[i].w, 8 * CM_NI * sizeof(short))) same = 0;
    if (memcmp(a.st[i].sm, b.st[i].sm, 256 * sizeof *a.st[i].sm) ||
        memcmp(b.st[i].sm, c.st[i].sm, 256 * sizeof *b.st[i].sm)) same = 0;
    if (memcmp(a.st[i].hist, b.st[i].hist, (sz) 1 << 12) ||
        memcmp(b.st[i].hist, c.st[i].hist, (sz) 1 << 12)) same = 0);
  CHECK(same && !memcmp(pa, pb, sizeof pa) && !memcmp(pb, pc, sizeof pb),
        "plain kernel model states differ");
  rc_dec_free(&d);  bf_close(input);
  rc_enc_free(&ea);  rc_enc_free(&eb);
  cm_free(&a);  cm_free(&b);  cm_free(&c);
}

#if defined(HAVE_SSE2) || defined(HAVE_AVX2)
static void t_kernels(cm_bit_fn reference, cm_bit_fn kernel,
                       int lr, const char * name) {
  cm a, b;
  rc_enc ea, eb;
  xt_rng r;
  u32 pa[64], pb[64];
  sz la, lb;
  int i, same = 1;
  xt_section_begin(name);
  xt_trace("learning rate %d", lr);
  memset(&a, 0, sizeof a);  memset(&b, 0, sizeof b);
  cm_new(&a, 3, 12, 8, lr);  cm_new(&b, 3, 12, 8, lr);
  rc_enc_init(&ea);  rc_enc_init(&eb);
  cm_bind(&a, &ea, NULL);  cm_bind(&b, &eb, NULL);
  memset(pa, 0, sizeof pa);  memset(pb, 0, sizeof pb);
  xt_seed(&r, 3);
  Fi(200000,
    int st = (int) xt_next(&r, 3), sel = (int) xt_next(&r, 8);
    u32 h = xt_next(&r, 3000);
    int k = (int) xt_next(&r, 64);
    int bit = (int) ((xt_next(&r, 100) < 80) ^ (h & 1));
    reference(&a, st, sel, h, pa + k, bit);
    kernel(&b, st, sel, h, pb + k, bit));
  la = rc_enc_finish(&ea);  lb = rc_enc_finish(&eb);
  CHECK(la == lb && !memcmp(rc_enc_data(&ea), rc_enc_data(&eb), la),
        "kernel output differs (%lu, %lu bytes)",
        (unsigned long) la, (unsigned long) lb);
  Fi(3,
    if (memcmp(a.st[i].w, b.st[i].w, 8 * CM_NI * sizeof(short))) same = 0;
    if (memcmp(a.st[i].sm, b.st[i].sm, 256 * sizeof *a.st[i].sm)) same = 0;
    if (memcmp(a.st[i].hist, b.st[i].hist, (sz) 1 << 12)) same = 0);
  CHECK(same, "kernel state differs");
  CHECK(!memcmp(pa, pb, sizeof pa),
        "kernel probabilities differ");
  xt_trace("kernels agree over 200000 bits, %lu coded bytes",
           (unsigned long) la);
  rc_enc_free(&ea);  rc_enc_free(&eb);
  cm_free(&a);  cm_free(&b);
}
#endif

#if defined(HAVE_AVX2)
static int t_pick(xt_rng * r, const int * edge, int lim) {
  u32 k = xt_next(r, 8);
  return k < 4 ? edge[k] : (int) xt_next(r, 2 * (u32) lim + 1) - lim;
}

static void t_acm_kernels(void) {
  static const int XE[4] = { -ACM_XMAX, ACM_XMAX, 0, 64 },
                   HE[4] = { -32768, 32767, -32767, 0 },
                   WE[4] = { -ACM_WLIM, ACM_WLIM, 1 - ACM_WLIM, ACM_WLIM - 1 },
                   EE[4] = { -4096 * 1247, 4096 * 1247, -1, 1 },
                   FE[4] = { -32767, 32767, -1, 1 };
  i16 a[128], b[128], x16[128];
  i32 w[136], v[136];
  int x[136], i, k, n, e, bad = 0;
  xt_rng r;
  xt_section_begin("ACM AVX2 kernels at the edges");
  xt_seed(&r, 7);
  Fk(4000,
    Fi(136,
      x[i] = k < 2 ? XE[k] : t_pick(&r, XE, ACM_XMAX);
      w[i] = v[i] = k < 2 ? WE[k] : t_pick(&r, WE, ACM_WLIM));
    Fi(128,
      x16[i] = (i16) x[i];
      a[i] = b[i] = (i16) (k < 2 ? HE[k] : t_pick(&r, HE, 32767)));
    n = k < 2 ? 128 : 16 * (1 + (int) xt_next(&r, 8));
    bad += acm_dot16_scalar(a, x16, n) != acm_dot16_avx2(a, x16, n);
    e = t_pick(&r, FE, 32767);
    acm_train16_scalar(a, x16, n, e);  acm_train16_avx2(b, x16, n, e);
    bad += memcmp(a, b, sizeof a) != 0;
    n = k < 2 ? 136 : 1 + (int) xt_next(&r, 136);
    bad += acm_dot_scalar(w, x, n) != acm_dot_avx2(w, x, n);
    e = t_pick(&r, EE, 4096 * 1247);
    acm_train_scalar(w, x, n, e);  acm_train_avx2(v, x, n, e);
    bad += memcmp(w, v, sizeof w) != 0);
  CHECK(!bad, "%d ACM AVX2 kernel results differ from scalar", bad);
}
#endif

static u32 t_fbits(i32 v) {
  float f = (float) v;
  u32 b;
  memcpy(&b, &f, sizeof b);
  return b;
}

static void t_zvec(void) {
  i16 h[8], o[8];
  i32 in[4], pw[4], fr[4], lim[4], u;
  vec p, f, l;
  int i, j, bad = 0;
  xt_rng r;
  xt_section_begin("MP3 vector kernels against IEEE single precision");
  for (i = -32768; i < 32768; i += 8) {
    Fj(8, h[j] = (i16) (i + j));
    v_st(o, v_lg16(v_ld(h)));
    Fj(8, bad += o[j] != (i32) (t_fbits(h[j]) >> 19) - (127 << 4));
  }
  CHECK(!bad, "v_lg16 differs from the float exponent at %d inputs", bad);
  xt_seed(&r, 5);
  bad = 0;
  Fi(40000,
    Fj(4,
      u = (i32) xt_next(&r, 29) - 3 + (1 << (i % 29));
      in[j] = j == 3 ? 1 + (i32) xt_next(&r, (1u << 28) + 1) : MAX(u, 1));
    v_rsqrt(v_ld(in), &p, &f, &l);
    v_st(pw, p);  v_st(fr, f);  v_st(lim, l);
    Fj(4,
      u32 q = (127u + 12) * (1u << 23) + (127u << 22) - (t_fbits(in[j]) >> 1);
      i32 x = (i32) (q >> 23 & 255) - 127;
      bad += pw[j] != (x < 0 ? 0 : 1 << x);
      bad += fr[j] != (i32) (((q & 0x7fffff) | 0x800000) >> 9);
      bad += lim[j] != (x > 14 ? 0 : 1 << (14 - x))));
  CHECK(!bad, "v_rsqrt differs from the float reciprocal root %d times", bad);
}

#if defined(HAVE_SSE2) || defined(HAVE_AVX2)
static void t_xl_kernel(const vbx_lkern * k, const char * name) {
  vbx * a = vbx_new(0, 1000), * b = vbx_new(0, 1000);
  rc_enc ea, eb;
  i16 pr[64];
  xask q;
  xt_rng r;
  sz la, lb;
  int i, j, bad = 0;
  xt_section_begin(name);
  rc_enc_init(&ea);  rc_enc_init(&eb);
  vbx_bind(a, &ea, NULL);  vbx_bind(b, &eb, NULL);
  a->lk = &vbx_lkern_scalar;  b->lk = k;
  memset(&q, 0, sizeof q);  q.pr = pr;
  xt_seed(&r, 11);
  Fi(20000,
    u32 n = 2 + xt_next(&r, 31), v = xt_next(&r, n);
    Fj(64, pr[j] = (i16) (xt_next(&r, 4) ? (int) xt_next(&r, 4096) - 2048
                                         : XP_YES + (int) xt_next(&r, 2)));
    Fj(XL_ONC, q.h[j] = xt_next(&r, i & 1 ? 1u << 30 : 16) * 4);
    Fj(XL_ONV, q.v[j] = (int) xt_next(&r, 600) - 40);
    q.r0 = xt_next(&r, 1u << 20);  q.r1 = xt_next(&r, 1u << 20);
    q.ra = xt_next(&r, 1u << 20);  q.node = (int) xt_next(&r, 2);
    bad += a->lk->sym(a, v, n, &q) != b->lk->sym(b, v, n, &q));
  la = rc_enc_finish(&ea);  lb = rc_enc_finish(&eb);
  CHECK(!bad && la == lb && !memcmp(rc_enc_data(&ea), rc_enc_data(&eb), la),
        "vorbis kernel output differs (%d symbols, %lu, %lu bytes)", bad,
        (unsigned long) la, (unsigned long) lb);
  CHECK(!memcmp(a->ow, b->ow, 2 * XC_OSEL * 16 * sizeof *a->ow),
        "vorbis kernel weights differ");
  rc_enc_free(&ea);  rc_enc_free(&eb);
  vbx_free(a);  vbx_free(b);
}
#endif

static void t_mod_cell(u8 * c, u32 per, u32 smp, u32 eff, u32 par) {
  c[0] = (u8) ((smp & 0xF0) | per >> 8);  c[1] = (u8) per;
  c[2] = (u8) ((smp & 15) << 4 | eff);  c[3] = (u8) par;
}

static sz t_mod_make(u8 * b, int v) {
  static const u16 per[6] = { 856, 428, 214, 113, 339, 1712 };
  int ns = v == 5 ? 15 : 31, ch = v == 4 ? 8 : 4, i, k, np, p0 = 0;
  sz hdr = ns == 31 ? MOD_HDR31 : MOD_HDR15, n, so = 20 + 30 * (sz) ns;
  u32 len;
  memset(b, 0, hdr);
  memcpy(b, "synthetic module", 16);
  Fi(ns,
    u8 * s = b + 20 + 30 * i;
    len = i < 4 ? 64 + 32 * (u32) i : 0;
    if (i < 4) memcpy(s, "smp", 3);
    if (v == 8) { s[10] = (u8) ('a' + i);  s[20] = 0x41; }
    s[22] = (u8) (len >> 8);  s[23] = (u8) len;
    s[24] = ns == 31 ? (u8) (i & 15) : 0;  s[25] = (u8) (v == 9 ? 64 : 40);
    if (v == 8 && i < 4) {
      s[27] = (u8) (i * 3);  s[29] = (u8) (len - (u32) i * 3 - (i & 1));
    } else s[29] = (u8) (v == 8 && i == 5 ? 0 : 1));
  b[so] = 3;  b[so + 1] = (u8) (v == 2 ? 0 : 127);
  Fk(3, b[so + 2 + k] = (u8) (k == 2 ? 0 : k);  p0 = MAX(p0, b[so + 2 + k]));
  if (v == 8) { b[so + 2 + 9] = 5;  p0 = 5; }
  p0++;
  if (ns == 31) memcpy(b + 1080, v == 4 ? "8CHN" : v == 1 ? "FLT4" : "M.K.", 4);
  np = v == 6 ? p0 + 2 : p0;
  n = hdr;
  Fk(np * 64 * ch,
    u8 * c = b + n + 4 * (sz) k;
    if (v == 7)
      t_mod_cell(c, xt_next(&rng, 4096), xt_next(&rng, 256),
                 xt_next(&rng, 16), xt_next(&rng, 256));
    else if (xt_next(&rng, 3))
      t_mod_cell(c, 0, 0, xt_next(&rng, 2) ? 0 : 12, xt_next(&rng, 65));
    else
      t_mod_cell(c, per[xt_next(&rng, 6)], 1 + xt_next(&rng, 4),
                 xt_next(&rng, 16), xt_next(&rng, 256)));
  n += (sz) np * 64 * (sz) ch * 4;
  Fi(4,
    len = 2 * (64 + 32 * (u32) i);
    Fk((int) len, b[n + (sz) k] = (u8) (k < 2 ? 0 : (k * 7 + i * 3) & 255));
    n += len);
  if (v == 1) { memcpy(b + n, "\0\x11U3\"\x11\1\2\0", 9);  n += 9; }
  if (v == 2) n -= 100;
  if (v == 3) n = hdr + 1003;
  return n;
}

static void t_mod(void) {
  u8 * b = xmalloc(1 << 20), * o = xmalloc(1 << 20), * w = xmalloc(1 << 20),
     * a;
  int v, cfg;
  xt_section_begin("MOD layout and round trip");
  CHECK(mod_semi(4095) == 0 && mod_semi(856) == 27 && mod_semi(1) == 96,
        "period buckets");
  CHECK(mod_tag_ch((const u8 *) "M.K.") == 4 &&
        mod_tag_ch((const u8 *) "6CHN") == 6 &&
        mod_tag_ch((const u8 *) "32CH") == 32 &&
        !mod_tag_ch((const u8 *) "MK.."), "tag channels");
  for (v = 0; v < 10; v++) {
    sz n = t_mod_make(b, v), al, i;
    int ok;
    if (v == 9) Fi(950, b[i] = (u8) xt_next(&rng, 256));
    if (v == 9) Fi(128, b[952 + i] = (u8) xt_next(&rng, 3));
    ok = mod_kind(b, n, n) == (v == 5 ? 15 : 31);
    CHECK(ok, "synthetic module %d is recognised", v);
    if (!ok) continue;
    for (cfg = MOD_CFG0; cfg < MOD_SCFG0 + 100; cfg++) {
      int pc = cfg < MOD_SCFG0 ? cfg : MOD_CFG0 + 1,
          sc = cfg < MOD_SCFG0 ? MOD_SCFG0 : cfg;
      if (!mod_config(pc) || !mod_sconfig(sc)) continue;
      al = mod_code(b, n, pc, sc, MOD_SCFG0 + (cfg % 2 ? 41 : 2), &a);
      CHECK(a[0] == sc - MOD_SCFG0,
            "synthetic module %d keeps its sample coder", v);
      memset(o, 0xA5, n);
      CHECK(!mod_decode(a, al, n, pc, o) && !memcmp(o, b, n),
            "synthetic module %d round-trips with configuration %d", v, cfg);
      Fi(3,
        memcpy(o, a, al);
        o[xt_next(&rng, (u32) al)] ^= (u8) (1 + xt_next(&rng, 255));
        (void) mod_decode(o, al, n, pc, w));
      xfree(a);
    }
  }
  xfree(b);  xfree(o);  xfree(w);
}

static void t_mod_pick(void) {
  const sz cap = (sz) 1 << 22;
  u8 * b = xmalloc(cap), * o = xmalloc(cap), * a;
  sz n = t_mod_make(b, 0) - 896, al;
  int i, k, v = 0, got[2];
  xt_section_begin("MOD sample coder choice");
  Fi(16,
    u8 * s = b + 20 + 30 * i;
    s[22] = 33000 >> 8;  s[23] = 33000 & 255;  s[27] = 0;  s[29] = 1;
    Fk(66000,
      v = i < 8 ? CLAMP(v + (int) xt_next(&rng, 9) - 4, -128, 127)
                : (int) xt_next(&rng, 256) - 128;
      b[n++] = (u8) v));
  CHECK(mod_kind(b, n, n) == 31, "large synthetic module is recognised");
  Fk(2,
    int sc = k ? 12 : 31, alt = k ? 31 : 12;
    al = mod_code(b, n, MOD_CFG0 + 1, MOD_SCFG0 + sc, MOD_SCFG0 + alt, &a);
    got[k] = a[0];
    memset(o, 0xA5, n);
    CHECK(!mod_decode(a, al, n, MOD_CFG0 + 1, o) && !memcmp(o, b, n),
          "large synthetic module round-trips with coder %d", a[0]);
    xfree(a));
  CHECK((got[0] == 12 || got[0] == 31) && got[0] == got[1],
        "the sample coder choice does not depend on the order");
  xfree(b);  xfree(o);
}

static sz t_it_pat(u8 * b, u32 rows, int bad) {
  u8 lm[64], seen[64];
  sz q = IT_PATH;
  u32 r;
  int c, j;
  memset(lm, 0, sizeof lm);  memset(seen, 0, sizeof seen);
  for (r = 0; r < rows; r++) {
    if (bad && r == 3) {
      b[q++] = 0x84;  b[q++] = 1;  b[q++] = 60;
      b[q++] = 0x82;  b[q++] = 1;  b[q++] = 61;
    } else
      for (c = 0; c < 12; c++) {
        u8 mk;
        int mp;
        if (xt_next(&rng, 3)) continue;
        mk = (u8) xt_next(&rng, 256);
        mp = mk != lm[c] || !seen[c] || xt_next(&rng, 4) == 0;
        if (!xt_next(&rng, 4)) { mk = lm[c];  mp = xt_next(&rng, 2); }
        b[q++] = (u8) ((c + 1) | (mp ? 0x80 : 0));
        if (mp) b[q++] = lm[c] = mk;
        seen[c] = 1;
        Fj(3, if (mk >> j & 1)
                b[q++] = (u8) (j ? xt_next(&rng, 100)
                                 : 40 + xt_next(&rng, 40)));
        if (mk & 8) {
          b[q++] = (u8) (1 + xt_next(&rng, 26));
          b[q++] = (u8) xt_next(&rng, 256);
        }
      }
    b[q++] = 0;
  }
  wr16le(b, (u32) (q - IT_PATH));  wr16le(b + 2, rows);
  return q;
}

static sz t_it_make(u8 * b, int v) {
  static const u8 fl[4] = { 1, 7, 9, 3 }, cv[4] = { 1, 1, 1, 2 };
  static const u32 fr[4] = { 300, 200, 500, 100 };
  const sz on = 5, ni = 2, ns = 4, np = 3, t0 = IT_HDR + on;
  sz n = t0 + 4 * (ni + ns + np), so[4], i, k, pa[3];
  int j;
  memset(b, 0, 1 << 16);
  memcpy(b, "IMPM", 4);  memcpy(b + 4, "synthetic it", 12);
  wr16le(b + 0x20, (u32) on);  wr16le(b + 0x22, (u32) ni);
  wr16le(b + 0x24, (u32) ns);  wr16le(b + 0x26, (u32) np);
  wr16le(b + 0x28, 0x0214);  wr16le(b + 0x2A, 0x0214);  b[0x2C] = 13;
  b[0x30] = 128;  b[0x31] = 48;  b[0x32] = 6;  b[0x33] = 125;
  Fi(64, b[0x40 + i] = 32;  b[0x80 + i] = 64);
  Fi(on, b[IT_HDR + i] = (u8) (i < 3 ? i : 255));
  if (v == 1) {
    memcpy(b + n, "hello\rmessage\r", 14);
    wr16le(b + 0x36, 14);  wr32le(b + 0x38, (u32) n);  n += 14;
    memcpy(b + n, "junkgap", 7);  n += 7;
  }
  Fi(ni,
    u8 * s = b + n;
    memcpy(s, "IMPI", 4);  s[0x11] = 2;  s[0x14] = (u8) (i * 3);
    memcpy(s + 0x20, "instrument", 10);
    Fk(120, s[0x40 + 2 * k] = (u8) k;  s[0x41 + 2 * k] = (u8) (1 + i));
    Fk(25, s[0x136 + 3 * k] = (u8) (64 - 2 * k));
    s[0x131] = 1;  s[0x132] = 5;
    wr32le(b + t0 + 4 * i, v == 1 && i == 1 ? 5 : (u32) n);
    n += IT_INS);
  Fi(ns,
    u8 * s = b + n;
    memcpy(s, "IMPS", 4);  s[0x11] = 64;  s[0x12] = fl[i];  s[0x13] = 64;
    memcpy(s + 0x14, "sample", 6);  s[0x2E] = cv[i];
    wr32le(s + 48, fr[i]);  wr32le(s + 60, 8363);
    wr32le(b + t0 + 4 * (ni + i), (u32) n);
    so[i] = n;  n += IT_SHD);
  Fi(np,
    pa[i] = n;
    if (i < 2) n += t_it_pat(b + n, i ? 32 : 64, i == 1);
    wr32le(b + t0 + 4 * (ni + ns + i),
           i < 2 ? (u32) pa[i] : v == 1 ? (u32) pa[0] : 0));
  Fj(4,
    int s = v == 2 ? (j < 2 ? j : 5 - j) : j;
    u8 * h = b + so[s];
    wr32le(h + 72, (u32) n);
    if (s == 2) {
      uint64_t acc = 0;
      int na = 0, x = 0, px = 0;
      sz at = n;
      n += 2;
      Fk(fr[2],
        x = (int) (k * 5 % 97) - 48 + (int) xt_next(&rng, 5);
        acc |= (uint64_t) ((x - px) & 255) << na;  na += 9;  px = x;
        while (na >= 8) { b[n++] = (u8) acc;  acc >>= 8;  na -= 8; });
      if (na) b[n++] = (u8) acc;
      wr16le(b + at, (u32) (n - at - 2));
    } else {
      sz len = fr[s] * (s == 1 ? 4 : s == 3 ? 2 : 1);
      Fk(len, b[n + k] = (u8) (k * 13 % 251 + xt_next(&rng, 3)));
      n += len;
    });
  if (v == 1) n -= 50;
  if (v == 2) n -= 30;
  return n;
}

static void t_it(void) {
  u8 * b = xmalloc(1 << 16), * o = xmalloc(1 << 16), * w = xmalloc(1 << 16),
     * a;
  int v, k;
  xt_section_begin("IT layout and round trip");
  for (v = 0; v < 3; v++) {
    sz n = t_it_make(b, v), al, i;
    CHECK(it_kind(b, n), "synthetic IT %d is recognised", v);
    if (!it_kind(b, n)) continue;
    for (k = 0; k < 300; k++) {
      it_cfg c;
      c.s8 = k < 100 ? MOD_SCFG0 + k : MOD_SCFG0 + 12;
      c.st = k >= 100 && k < 200 ? IT_STC0 + k - 100 : IT_STC0 + 1;
      c.s16 = k >= 200 ? IT_S16C0 + k - 200 : IT_S16C0 + 1;
      if (!it_cfg_ok(&c)) continue;
      al = it_code(b, n, &c, &a);
      memset(o, 0xA5, n);
      CHECK(!it_decode(a, al, n, c.s8, IT_FIT, o) && !memcmp(o, b, n),
            "synthetic IT %d round-trips with configuration %d/%d/%d", v,
            c.s8, c.s16, c.st);
      Fi(3,
        memcpy(o, a, al);
        o[xt_next(&rng, (u32) al)] ^= (u8) (1 + xt_next(&rng, 255));
        (void) it_decode(o, al, n, c.s8, IT_FIT, w));
      xfree(a);
    }
  }
  xfree(b);  xfree(o);  xfree(w);
}

static sz t_s3m_pat(u8 * b, int bad, int st3) {
  sz q = 2;
  u32 r;
  int c;
  for (r = 0; r < 64; r++) {
    if (bad && r == 3) {
      b[q++] = 0x44;  b[q++] = 30;  b[q++] = 0x42;  b[q++] = 20;
    } else
      for (c = 0; c < 8; c++) {
        u8 fl = (u8) (xt_next(&rng, 8) << 5);
        if (xt_next(&rng, 3) || (!fl && !c)) continue;
        b[q++] = (u8) (fl | c);
        if (fl & 0x20) {
          u32 o = xt_next(&rng, 8), k = xt_next(&rng, 14);
          b[q++] = (u8) (k == 12 ? 254 : k == 13 ? 255 : o << 4 | k);
          b[q++] = (u8) (1 + xt_next(&rng, 4));
        }
        if (fl & 0x40) b[q++] = (u8) xt_next(&rng, 65);
        if (fl & 0x80) {
          b[q++] = (u8) (1 + xt_next(&rng, 26));
          b[q++] = (u8) xt_next(&rng, 256);
        }
      }
    b[q++] = 0;
  }
  wr16le(b, (u32) (st3 ? q : q - 2));
  return q;
}

static sz t_s3m_make(u8 * b, int v) {
  static const u8 ty[5] = { 1, 1, 1, 2, 0 }, fl[5] = { 1, 4, 2, 0, 0 };
  static const u32 fr[5] = { 300, 200, 150, 0, 0 };
  const sz on = 6, ni = 5, np = 3, t0 = S3_HDR + on;
  sz n = t0 + 2 * (ni + np) + (v == 1 ? 0 : 32), io[5], so[3], i, k;
  memset(b, 0, 1 << 16);
  memcpy(b, "synthetic s3m", 13);  b[0x1C] = 0x1A;  b[0x1D] = 16;
  wr16le(b + 0x20, (u32) on);  wr16le(b + 0x22, (u32) ni);
  wr16le(b + 0x24, (u32) np);  wr16le(b + 0x28, 0x1320);
  wr16le(b + 0x2A, v == 1 ? 1 : 2);  memcpy(b + 0x2C, "SCRM", 4);
  b[0x30] = 64;  b[0x31] = 6;  b[0x32] = 125;  b[0x33] = 176;
  b[0x35] = v == 1 ? 0 : 0xFC;
  Fi(32, b[0x40 + i] = (u8) (i < 8 ? i : 255));
  Fi(on, b[S3_HDR + i] = (u8) (i < 2 ? i : i == 2 ? 254 : i == 3 ? 2 : 255));
  if (v != 1) Fi(32, b[t0 + 2 * (ni + np) + i] = (u8) (i < 8 ? 0x23 : 0));
  Fi(ni,
    u8 * s;
    n = (n + 15) & ~(sz) 15;
    s = b + n;  io[i] = n;
    s[0] = ty[i];  memcpy(s + 1, "SAMPLE.SMP", 10);
    if (ty[i] == 1) {
      wr32le(s + 0x10, fr[i]);  wr32le(s + 0x18, fr[i]);
      s[0x1F] = (u8) (fl[i] | (i == 0));
    } else if (ty[i] == 2) Fk(12, s[0x10 + k] = (u8) (k * 17));
    s[0x1C] = 48;  wr32le(s + 0x20, 8363);
    memcpy(s + 0x30, "instrument", 10);
    memcpy(s + 0x4C, ty[i] == 2 ? "SCRI" : "SCRS", 4);
    wr16le(b + t0 + 2 * i, (u32) (n >> 4));
    n += S3_INS);
  Fi(np,
    n = (n + 15) & ~(sz) 15;
    if (v == 2 && i == 2) continue;
    wr16le(b + t0 + 2 * (ni + i), (u32) (n >> 4));
    n += t_s3m_pat(b + n, i == 1, v != 1));
  if (v == 1) { memcpy(b + n, "junk", 4);  n += 4; }
  Fi(3,
    sz j = v == 2 && i == 2 ? 0 : i, len = fr[j] * (j ? 2 : 1);
    u8 * s = b + io[i];
    n = (n + 15) & ~(sz) 15;
    so[i] = j == i ? n : so[j];
    s[0x0D] = (u8) (so[i] >> 20);  wr16le(s + 0x0E, (u32) (so[i] >> 4));
    if (j != i) continue;
    Fk(len, b[n + k] = (u8) (k * 7 % 241 + xt_next(&rng, 3)));
    n += len);
  if (v == 1) n -= 40;
  return n;
}

static void t_s3m(void) {
  u8 * b = xmalloc(1 << 16), * o = xmalloc(1 << 16), * w = xmalloc(1 << 16),
     * a;
  int v, k;
  xt_section_begin("S3M layout and round trip");
  for (v = 0; v < 3; v++) {
    sz n = t_s3m_make(b, v), al, i;
    CHECK(it_kind(b, n) == IT_FS3M, "synthetic S3M %d is recognised", v);
    if (it_kind(b, n) != IT_FS3M) continue;
    for (k = 0; k < 40; k++) {
      it_cfg c;
      c.s8 = MOD_SCFG0 + (k < 20 ? 2 * k : 12);
      c.st = IT_STC0 + (k < 20 ? 1 : 1 + (k - 20) % 4);
      c.s16 = IT_S16C0 + (k < 20 ? 1 : k - 20);
      if (!it_cfg_ok(&c)) continue;
      al = it_code(b, n, &c, &a);
      memset(o, 0xA5, n);
      CHECK(!it_decode(a, al, n, c.s8, IT_FS3M, o) && !memcmp(o, b, n),
            "synthetic S3M %d round-trips with configuration %d/%d/%d", v,
            c.s8, c.s16, c.st);
      Fi(3,
        memcpy(o, a, al);
        o[xt_next(&rng, (u32) al)] ^= (u8) (1 + xt_next(&rng, 255));
        (void) it_decode(o, al, n, c.s8, IT_FS3M, w));
      CHECK(it_decode(a, al / 2, n, c.s8, IT_FS3M, w) ||
            memcmp(w, b, n), "truncated S3M archive %d is not accepted", v);
      xfree(a);
    }
  }
  xfree(b);  xfree(o);  xfree(w);
}

static sz t_xm_pat(u8 * b, u32 rows, int kind) {
  sz q = 9;
  u32 r, c;
  int j;
  wr32le(b, 9);  b[4] = 0;  wr16le(b + 5, rows);
  for (r = 0; r < rows && kind != 1; r++)
    for (c = 0; c < 4; c++) {
      u8 f[5], m = 0;
      f[0] = (u8) (xt_next(&rng, 3) ? 0 : 1 + xt_next(&rng, 97));
      f[1] = (u8) (f[0] && xt_next(&rng, 2) ? 1 + xt_next(&rng, 3) : 0);
      f[2] = (u8) (xt_next(&rng, 4) ? 0 : 0x10 + xt_next(&rng, 0x41));
      f[3] = (u8) (xt_next(&rng, 3) ? 0 : xt_next(&rng, 36));
      f[4] = (u8) (f[3] || !xt_next(&rng, 8) ? xt_next(&rng, 256) : 0);
      if (!xt_next(&rng, 5)) Fj(5, f[j] = (u8) (1 + xt_next(&rng, 90)));
      Fj(5, m |= (u8) ((f[j] != 0) << j));
      if (m == 31 || !xt_next(&rng, 9)) {
        memcpy(b + q, f, 5);  q += 5;
        continue;
      }
      if (!xt_next(&rng, 7)) m |= (u8) (1 << xt_next(&rng, 5));
      b[q++] = (u8) (0x80 | m);
      Fj(5, if (m >> j & 1) b[q++] = f[j]);
    }
  if (kind == 2) b[q++] = 0x55;
  wr16le(b + 7, (u32) (q - 9));
  return q;
}

static const u8 XNS[3] = { 2, 0, 2 }, XTY[3][2] = { { 1, 16 }, { 0, 0 },
                                                    { 2, 48 } };
static const u32 XSL[3][2] = { { 300, 401 }, { 0, 0 }, { 120, 360 } };

static sz t_xm_ins(u8 * t, u32 i) {
  sz is = XNS[i] ? 263 : 29, j;
  wr32le(t, (u32) is);  memcpy(t + 4, "instrument", 10);
  wr16le(t + 27, XNS[i]);
  if (XNS[i]) {
    wr32le(t + 29, 40);
    Fj(96, t[33 + j] = (u8) (j >= 48));
    Fj(6, wr16le(t + 129 + 4 * j, (u32) (8 * j));
          wr16le(t + 131 + 4 * j, (u32) (64 - 10 * j)));
    t[225] = 6;  t[233] = 1;  wr16le(t + 239, 256);
  }
  Fj(XNS[i],
    u8 * s = t + is + XM_SHD * j;
    wr32le(s, XSL[i][j]);  s[12] = 64;  s[14] = XTY[i][j];
    s[15] = 128;  s[16] = (u8) (j * 12);
    memcpy(s + 18, "sample", 6));
  return is + XM_SHD * XNS[i];
}

static sz t_xm_data(u8 * t, u32 i) {
  sz n = 0, j, k;
  Fj(XNS[i],
    Fk(XSL[i][j], t[n + k] = (u8) (k % 7 + xt_next(&rng, 3)));
    n += XSL[i][j]);
  return n;
}

static sz t_xm_make(u8 * b, int v) {
  const u32 hs = v == 1 ? 280 : 276;
  sz n = 60 + hs;
  u32 i;
  memset(b, 0, 1 << 16);
  memcpy(b, "Extended Module: synthetic xm", 29);  b[37] = 0x1A;
  memcpy(b + 38, "FastTracker v2.00   ", 20);
  wr16le(b + 58, v == 2 ? 0x103 : 0x104);  wr32le(b + 60, hs);
  wr16le(b + 64, 4);  wr16le(b + 68, 4);  wr16le(b + 70, 3);
  wr16le(b + 72, 3);  wr16le(b + 74, 1);  wr16le(b + 76, 6);
  wr16le(b + 78, 125);
  Fi(4, b[80 + i] = (u8) (i & 1 ? 2 : i / 2));
  if (v == 1) memcpy(b + 336, "junk", 4);
  if (v != 2) Fi(3, n += t_xm_pat(b + n, i == 1 ? 64 : 16 + 8 * i, (int) i));
  Fi(3,
    n += t_xm_ins(b + n, i);
    if (v != 2) n += t_xm_data(b + n, i));
  if (v == 2) {
    Fi(3, n += t_xm_pat(b + n, i == 1 ? 64 : 16 + 8 * i, (int) i));
    Fi(3, n += t_xm_data(b + n, i));
    n -= 70;
  }
  if (v == 1) { memcpy(b + n, "trailing", 8);  n += 8; }
  return n;
}

static void t_xm(void) {
  u8 * b = xmalloc(1 << 16), * o = xmalloc(1 << 16), * w = xmalloc(1 << 16),
     * a;
  int v, k;
  xt_section_begin("XM layout and round trip");
  for (v = 0; v < 3; v++) {
    sz n = t_xm_make(b, v), al, i;
    CHECK(it_kind(b, n) == IT_FXM, "synthetic XM %d is recognised", v);
    if (it_kind(b, n) != IT_FXM) continue;
    for (k = 0; k < 40; k++) {
      it_cfg c;
      c.s8 = MOD_SCFG0 + (k < 20 ? 2 * k : 12);
      c.st = IT_STC0 + (k < 20 ? 1 : 1 + (k - 20) % 4);
      c.s16 = IT_S16C0 + (k < 20 ? 1 : k - 20);
      if (!it_cfg_ok(&c)) continue;
      al = it_code(b, n, &c, &a);
      memset(o, 0xA5, n);
      CHECK(!it_decode(a, al, n, c.s8, IT_FXM, o) && !memcmp(o, b, n),
            "synthetic XM %d round-trips with configuration %d/%d/%d", v,
            c.s8, c.s16, c.st);
      Fi(3,
        memcpy(o, a, al);
        o[xt_next(&rng, (u32) al)] ^= (u8) (1 + xt_next(&rng, 255));
        (void) it_decode(o, al, n, c.s8, IT_FXM, w));
      CHECK(it_decode(a, al / 2, n, c.s8, IT_FXM, w) ||
            memcmp(w, b, n), "truncated XM archive %d is not accepted", v);
      xfree(a);
    }
  }
  xfree(b);  xfree(o);  xfree(w);
}

static void t_flac_predictors(void) {
  fl_blk k;
  fl_sub * s = k.f.sub;
  sz n;
  xt_section_begin("flac predictor limits");
  fl_blk_init(&k);
  k.f.bs = 16;  k.f.bsc = 6;  k.f.src = 9;  k.f.nch = 1;
  s->type = FT_LPC;  s->order = 1;  s->bps = 24;
  s->prec = 11;  s->coef[0] = 512;  s->method = 1;
  k.rice[0][0] = 30;  k.sig[0][0] = 1 << 22;
  memset(k.res[0], 0, 16 * sizeof (i32));
  k.res[0][1] = -INT32_MAX;  k.res[0][2] = -512;
  n = fl_write(&k);
  CHECK(fl_parse(&k, k.out, n, 24) == n, "-INT32_MAX rejected as a residual");
  k.res[0][1] = INT32_MIN;
  n = fl_write(&k);
  CHECK(!fl_parse(&k, k.out, n, 24), "INT32_MIN is taken for a FLAC residual");

  s->type = FT_FIXED;  s->order = 0;  s->wasted = 10;  s->bps = 14;
  s->method = 0;  k.rice[0][0] = 15;  k.esc[0][0] = 24;
  memset(k.res[0], 0, 16 * sizeof (i32));
  k.res[0][0] = -(1 << 13);  k.res[0][1] = (1 << 13) - 1;
  n = fl_write(&k);
  CHECK(fl_parse(&k, k.out, n, 24) == n, "14-bit sample limits rejected");
  k.res[0][0] = 1 << 22;
  n = fl_write(&k);
  CHECK(!fl_parse(&k, k.out, n, 24), "a sample outside 14 bits is taken");
  fl_blk_free(&k);
}

void xt_run_unit(void) {
  int lr;
  xt_seed(&rng, 20260810UL);
  t_ilog();
  t_crc();
  t_crc32c();
  t_short_init();
  t_coder();
  t_coder_ad();
  t_packed();
  t_heads();
  t_container();
  t_demux();
  t_mapping();  t_file_windows();
  blr_no_mmap = 1;
  t_mapping();  t_file_windows();
  blr_no_mmap = 0;
#ifdef T_MODES
  t_temps();
  t_links();
#endif
  t_region();
#ifdef T_FORK
  t_region_dies();
#endif
  t_chunks();
  t_model();
  t_mod();
  t_mod_pick();
  t_it();
  t_s3m();
  t_xm();
  t_flac_predictors();
  t_training_direction(cm_plain_scalar, "scalar training direction");
#if defined(HAVE_SSE2)
  if (blr_cpu_sse2())
    t_training_direction(cm_plain_sse2, "SSE2 training direction");
#endif
#if defined(HAVE_AVX2)
  if (blr_cpu_avx2())
    t_training_direction(cm_plain_avx2, "AVX2 training direction");
#endif
  for (lr = 1; lr <= 31; lr++) {
    t_plain_kernel(cm_bit_scalar, cm_plain_scalar, lr, "scalar plain kernel");
#if defined(HAVE_SSE2)
    if (blr_cpu_sse2()) {
      t_kernels(cm_bit_scalar, cm_bit_sse2, lr, "SSE2 mixer kernel");
      t_plain_kernel(cm_bit_scalar, cm_plain_sse2, lr, "SSE2 plain kernel");
    }
#endif
#if defined(HAVE_AVX2)
    if (blr_cpu_avx2()) {
      t_kernels(cm_bit_scalar, cm_bit_avx2, lr, "AVX2 mixer kernel");
      t_plain_kernel(cm_bit_scalar, cm_plain_avx2, lr, "AVX2 plain kernel");
    }
#endif
  }
  t_zvec();
#if defined(HAVE_SSE2)
  if (blr_cpu_sse2()) t_xl_kernel(&vbx_lkern_sse2, "SSE2 vorbis kernel");
#endif
#if defined(HAVE_AVX2)
  if (blr_cpu_avx2()) {
    t_acm_kernels();
    t_xl_kernel(&vbx_lkern_avx2, "AVX2 vorbis kernel");
  }
#endif
}

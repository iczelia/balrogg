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

/*  The BLR frame format the 7-Zip codec writes: a mixed stream of the
    test files and other bytes, coded with one and with several threads,
    must give the same bytes and decode back, and damaged frames must be
    refused.  With arguments it is a filter: t_frame e|d IN OUT [THREADS]
    [LEVEL].  */

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif
#include "../plugin/frame.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, checks;

#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; \
  fprintf(stderr, "FAIL [frame] "); fprintf(stderr, __VA_ARGS__); \
  fputc('\n', stderr); } } while (0)

typedef struct { unsigned char * b;  size_t n, cap; } buf;

static int put(buf * o, const void * p, size_t n) {
  if (o->n + n > o->cap) {
    size_t c = o->cap ? o->cap : 1 << 16;
    unsigned char * nb;
    while (c < o->n + n) c *= 2;
    if (!(nb = realloc(o->b, c))) return 1;
    o->b = nb;  o->cap = c;
  }
  if (n) memcpy(o->b + o->n, p, n);
  o->n += n;
  return 0;
}

static int sink(void * ctx, const void * p, size_t n) { return put(ctx, p, n); }

static buf load(const char * path) {
  buf r = { NULL, 0, 0 };
  FILE * f = fopen(path, "rb");
  unsigned char t[65536];
  size_t k;
  if (!f) return r;
  while ((k = fread(t, 1, sizeof t, f)) > 0) put(&r, t, k);
  fclose(f);
  return r;
}

/*  Code a buffer, feeding it in pieces of step bytes.  */
static unsigned long n_coded, n_raw, n_again;
static size_t mem_mib;  /* the budget, 0 for the default */
static size_t res_kib;  /* what every job reserves, 0 for the measured figure */

static int code(int enc, const buf * in, buf * out, int threads, int level,
                size_t step, char * msg) {
  blrf_options o;
  blrf * f;
  size_t at = 0;
  int e = BLRF_OK;
  blrf_options_default(&o);
  o.threads = threads;  o.level = level;  o.memory_mib = mem_mib;
  o.reserve_kib = res_kib;
  out->n = 0;
  if (!(f = blrf_new(enc, &o, sink, out))) return BLRF_EMEM;
  while (at < in->n && e == BLRF_OK) {
    size_t k = in->n - at < step ? in->n - at : step;
    e = blrf_put(f, in->b + at, k);
    at += k;
  }
  if (e == BLRF_OK) e = blrf_end(f);
  if (msg) strcpy(msg, blrf_message(f));
  blrf_stats(f, NULL, NULL, &n_coded, &n_raw);
  n_again = blrf_again(f);
  blrf_free(f);
  return e;
}

static const char * const NAMES[] = {
  "tiny.ogg", "cbr128_tags.mp3", "chain3.ogg", "silence_st_64k.opus",
  "lsf22_mono.mp3", "surround51.opus", "short_m25_ape.mp3", "sweep.ogg",
  "free_32k.mp3", "vbr_v4.mp3", "hyb_mono_40k.opus"
};

static uint64_t rng = 12345;
static unsigned rnd(void) {
  rng = rng * 6364136223846793005ULL + 1442695040888963407ULL;
  return (unsigned) (rng >> 33);
}

static void t_mixed(const char * data) {
  buf in = { NULL, 0, 0 }, a = { NULL, 0, 0 }, b = { NULL, 0, 0 };
  buf c = { NULL, 0, 0 };
  char path[4096], msg[256];
  size_t i, k;
  int e;
  for (i = 0; i < sizeof NAMES / sizeof *NAMES; i++) {
    buf f;
    snprintf(path, sizeof path, "%s/%s", data, NAMES[i]);
    f = load(path);
    CHECK(f.b != NULL, "%s loads", NAMES[i]);
    /* junk between files, and a file cut short once */
    for (k = rnd() % 3000; k; k--) { unsigned char x = (unsigned char) rnd();  put(&in, &x, 1); }
    put(&in, f.b, i == 3 ? f.n / 2 : f.n);
    free(f.b);
  }
  put(&in, "OggS\0\2tail", 10);
  e = code(1, &in, &a, 1, 2, 65536, msg);
  CHECK(e == BLRF_OK, "a mixed stream encodes: %s", msg);
  CHECK(a.n < in.n, "the stream shrinks: %lu to %lu", (unsigned long) in.n,
        (unsigned long) a.n);
  e = code(1, &in, &b, 4, 2, 4093, msg);
  CHECK(e == BLRF_OK && b.n == a.n && !memcmp(a.b, b.b, a.n),
        "four threads and odd pieces give the same frame");
  e = code(0, &a, &c, 1, 2, 7, msg);
  CHECK(e == BLRF_OK && c.n == in.n && !memcmp(c.b, in.b, in.n),
        "the frame decodes: %s", msg);
  e = code(0, &a, &c, 4, 2, 1 << 20, msg);
  CHECK(e == BLRF_OK && c.n == in.n && !memcmp(c.b, in.b, in.n),
        "the frame decodes on four threads: %s", msg);
  /* damage */
  for (k = 1; k < a.n; k += a.n / 7 + 1) {
    buf t = { NULL, 0, 0 };
    put(&t, a.b, k);
    CHECK(code(0, &t, &c, 2, 2, 1000, msg) == BLRF_EDATA,
          "a frame cut to %lu bytes is refused", (unsigned long) k);
    free(t.b);
  }
  for (k = 5; k < a.n; k += a.n / 11 + 1) {
    a.b[k] ^= 0x04;
    e = code(0, &a, &c, 2, 2, 1 << 16, msg);
    CHECK(e == BLRF_EDATA || (e == BLRF_OK && c.n == in.n &&
                              !memcmp(c.b, in.b, in.n)),
          "a flipped bit at %lu is refused: %d", (unsigned long) k, e);
    a.b[k] ^= 0x04;
  }
  a.b[5] = 0x33;
  CHECK(code(0, &a, &c, 1, 2, 1 << 16, msg) == BLRF_EDATA,
        "a reserved tag is refused");
  free(in.b);  free(a.b);  free(b.b);  free(c.b);
}

static void t_edges(void) {
  buf in = { NULL, 0, 0 }, a = { NULL, 0, 0 }, c = { NULL, 0, 0 };
  size_t i;
  CHECK(code(1, &in, &a, 1, 2, 1, NULL) == BLRF_OK && a.n == 5 + 1 + 1 + 4,
        "an empty stream is a header and an end");
  CHECK(code(0, &a, &c, 1, 2, 1, NULL) == BLRF_OK && c.n == 0,
        "and decodes to nothing");
  for (i = 0; i < 3000000; i++) { unsigned char x = (unsigned char) rnd();  put(&in, &x, 1); }
  CHECK(code(1, &in, &a, 3, 2, 100000, NULL) == BLRF_OK &&
        a.n > in.n && a.n < in.n + 64, "random bytes stay raw, in pieces");
  CHECK(code(0, &a, &c, 3, 2, 99999, NULL) == BLRF_OK && c.n == in.n &&
        !memcmp(c.b, in.b, in.n), "and come back");
  free(in.b);  free(a.b);  free(c.b);
}

static unsigned long crc32c_bits(unsigned long c, const unsigned char * p,
                                 size_t n) {
  int k;
  c = ~c & 0xFFFFFFFFUL;
  while (n--) {
    c ^= *p++;
    for (k = 0; k < 8; k++) c = c >> 1 ^ (0x82F63B78UL & (0UL - (c & 1)));
  }
  return ~c & 0xFFFFFFFFUL;
}

static void put_le(buf * o, unsigned long v, int n) {
  int k;
  for (k = 0; k < n; k++) { unsigned char x = (unsigned char) (v >> 8 * k);  put(o, &x, 1); }
}

static void put_var(buf * o, size_t v) {
  unsigned char x;
  while (v >= 128) { x = (unsigned char) (v | 128);  put(o, &x, 1);  v >>= 7; }
  x = (unsigned char) v;  put(o, &x, 1);
}

/*  A coded record may hold any balrogg archive, a stored one too.  */
static void t_stored(const char * data) {
  char path[4096];
  buf in, fr = { NULL, 0, 0 }, out = { NULL, 0, 0 };
  unsigned long crc;
  size_t first;
  snprintf(path, sizeof path, "%s/tiny.ogg", data);
  in = load(path);
  if (!in.b) { CHECK(0, "stored set up");  return; }
  crc = crc32c_bits(0, in.b, in.n);
  { unsigned char v = BLRF_VERSION;
    put(&fr, "BLRF", 4);  put(&fr, &v, 1); }
  put(&fr, "\2", 1);  put_var(&fr, in.n);  put_var(&fr, in.n + 22);
  put_var(&fr, 1);
  put(&fr, "BALROGG\0\x81\0", 10);
  put_le(&fr, (unsigned long) in.n, 4);  put_le(&fr, 0, 4);
  put_le(&fr, crc, 4);
  first = fr.n;
  put(&fr, in.b, in.n);
  put(&fr, "\0", 1);  put_var(&fr, in.n);  put_le(&fr, crc, 4);
  CHECK(code(0, &fr, &out, 2, 2, 7, NULL) == BLRF_OK && out.n == in.n &&
        !memcmp(out.b, in.b, in.n), "a stored archive in a coded record");
  fr.b[first] ^= 1;
  CHECK(code(0, &fr, &out, 2, 2, 7, NULL) != BLRF_OK,
        "a damaged stored archive in a coded record fails");
  free(in.b);  free(fr.b);  free(out.b);
}

static size_t vint_len(unsigned char c) {
  size_t w = 1;
  while (w <= 8 && !(c & (0x80 >> (w - 1)))) w++;
  return w;
}

static size_t find4(const buf * b, size_t from, const char * id) {
  size_t j;
  for (j = from; j + 4 <= b->n; j++) if (!memcmp(b->b + j, id, 4)) return j;
  return b->n;
}

/*  A long Matroska file: the clusters of a small one three times over, in
    a segment of unknown size, between two Void elements of 10 MiB of
    noise, which leaves the pieces' bytes fresh.  */
static void long_mkv(const buf * m, buf * o) {
  static const unsigned char UNK[8] = { 1, 255, 255, 255, 255, 255, 255, 255 };
  size_t seg = find4(m, 0, "\x18\x53\x80\x67"), body, c0, j, vn = (size_t) 10 << 20;
  int r;
  body = seg + 4 + vint_len(m->b[seg + 4]);
  c0 = find4(m, body, "\x1F\x43\xB6\x75");
  put(o, m->b, seg + 4);  put(o, UNK, 8);
  put(o, m->b + body, c0 - body);
  for (r = 0; r < 3; r++) {
    put(o, m->b + c0, m->n - c0);
    if (r == 2) break;
    put(o, "\xEC\x01\0\0\0", 5);
    for (j = 0; j < 4; j++) { unsigned char x = (unsigned char) (vn >> (8 * (3 - j)));  put(o, &x, 1); }
    for (j = 0; j < vn; j++) {
      unsigned char x = (unsigned char) rnd();
      put(o, &x, 1);
    }
  }
}

/*  Matroska and WebM files among other bytes: found, coded in pieces,
    the same for any feeding and thread count, and back byte for byte.  */
static void t_matroska(const char * data) {
  static const char * const MK[] = {
    "mkv_vorbis.mka", "opus_speech.webm", "av_ffv1.mkv", "opus_live51.webm"
  };
  buf in = { NULL, 0, 0 }, a = { NULL, 0, 0 }, b = { NULL, 0, 0 };
  buf c = { NULL, 0, 0 };
  char path[4096], msg[256];
  size_t i, k;
  int e;
  for (i = 0; i < 6; i++) {
    buf f;
    snprintf(path, sizeof path, "%s/%s", data,
             i < 4 ? MK[i] : i == 4 ? "mkv_vorbis.mka" : "tiny.ogg");
    f = load(path);
    if (!f.b) { CHECK(0, "%s loads", path);  return; }
    for (k = rnd() % 3000; k; k--) { unsigned char x = (unsigned char) rnd();  put(&in, &x, 1); }
    if (i == 4) long_mkv(&f, &in);
    else put(&in, f.b, i == 3 ? f.n * 2 / 3 : f.n);
    free(f.b);
  }
  e = code(1, &in, &a, 1, 2, 65536, msg);
  CHECK(e == BLRF_OK && a.n < in.n, "a stream with Matroska encodes: %s", msg);
  CHECK(n_coded >= 6, "its Matroska files are coded, in pieces (%lu)", n_coded);
  e = code(1, &in, &b, 4, 2, 3 << 20, msg);
  CHECK(e == BLRF_OK && b.n == a.n && !memcmp(a.b, b.b, a.n),
        "four threads and other pieces give the same frame");
  e = code(1, &in, &b, 3, 2, 777, msg);
  CHECK(e == BLRF_OK && b.n == a.n && !memcmp(a.b, b.b, a.n),
        "and small pieces too");
  e = code(0, &a, &c, 3, 2, 1 << 16, msg);
  CHECK(e == BLRF_OK && c.n == in.n && !memcmp(c.b, in.b, in.n),
        "the frame decodes: %s", msg);
  free(in.b);  free(a.b);  free(b.b);  free(c.b);
}

/*  A budget given rules what is coded, the same on any thread count; a
    frame decodes under any budget.  */
static void t_budget(const char * data) {
  buf in = { NULL, 0, 0 }, a = { NULL, 0, 0 }, b = { NULL, 0, 0 };
  buf c = { NULL, 0, 0 };
  char path[4096], msg[256];
  size_t i;
  int e;
  for (i = 0; i < sizeof NAMES / sizeof *NAMES; i++) {
    buf f;
    snprintf(path, sizeof path, "%s/%s", data, NAMES[i]);
    f = load(path);
    if (!f.b) { CHECK(0, "%s loads", NAMES[i]);  return; }
    put(&in, f.b, f.n);
    free(f.b);
  }
  mem_mib = 16;
  e = code(1, &in, &a, 1, 2, 65536, msg);
  CHECK(e == BLRF_OK, "a budget of 16 MiB encodes: %s", msg);
  e = code(1, &in, &b, 4, 2, 4093, msg);
  CHECK(e == BLRF_OK && b.n == a.n && !memcmp(a.b, b.b, a.n),
        "the same on four threads");
  e = code(0, &a, &c, 4, 2, 1 << 16, msg);
  CHECK(e == BLRF_OK && c.n == in.n && !memcmp(c.b, in.b, in.n),
        "and decodes: %s", msg);
  mem_mib = 0;
  e = code(1, &in, &a, 4, 12, 65536, msg);
  CHECK(e == BLRF_OK, "the default budget encodes: %s", msg);
  mem_mib = 16;
  e = code(0, &a, &c, 4, 12, 1 << 16, msg);
  CHECK(e == BLRF_OK && c.n == in.n && !memcmp(c.b, in.b, in.n),
        "and decodes within 16 MiB: %s", msg);
  mem_mib = 0;
  free(in.b);  free(a.b);  free(b.b);  free(c.b);
}

/*  A job that takes more than it reserved runs again alone, with the
    most one file may take: with every reservation far too small, the
    frame is the one a single thread makes, under the default budget and
    under 256 MiB, and it decodes with every record reserving too little.  */
static void t_reserve(const char * data) {
  static const char * const F[] = {
    "mkv_vorbis.mka", "chain3.ogg", "opus_speech.webm", "vbr_v4.mp3",
    "silence_st_64k.opus"
  };
  buf in = { NULL, 0, 0 }, a = { NULL, 0, 0 }, b = { NULL, 0, 0 };
  buf c = { NULL, 0, 0 };
  char path[4096], msg[256];
  size_t i, k;
  int e, m;
  for (i = 0; i < sizeof F / sizeof *F; i++) {
    buf f;
    snprintf(path, sizeof path, "%s/%s", data, F[i]);
    f = load(path);
    if (!f.b) { CHECK(0, "%s loads", path);  return; }
    for (k = rnd() % 3000; k; k--) { unsigned char x = (unsigned char) rnd();  put(&in, &x, 1); }
    if (!i) long_mkv(&f, &in);
    else put(&in, f.b, f.n);
    free(f.b);
  }
  for (m = 0; m < 2; m++) {
    unsigned long coded;
    mem_mib = m ? 256 : 0;
    e = code(1, &in, &a, 1, 2, 65536, msg);
    coded = n_coded;
    CHECK(e == BLRF_OK && coded >= 6, "%s budget: the reference encodes "
          "(%lu coded): %s", m ? "a 256 MiB" : "the default", coded, msg);
    res_kib = 64;
    e = code(1, &in, &b, 4, 2, 1 << 20, msg);
    CHECK(e == BLRF_OK && b.n == a.n && !memcmp(a.b, b.b, a.n),
          "jobs over their reservations give the same frame: %s", msg);
#ifdef BLR_THREADS
    CHECK(n_again >= coded, "every coded job ran again alone (%lu of %lu)",
          n_again, coded);
#else
    CHECK(!n_again, "without threads no job runs again (%lu)", n_again);
#endif
    e = code(0, &a, &c, 4, 2, 1 << 16, msg);
    CHECK(e == BLRF_OK && c.n == in.n && !memcmp(c.b, in.b, in.n),
          "and it decodes reserving too little: %s", msg);
    res_kib = 0;
  }
  mem_mib = 0;
  free(in.b);  free(a.b);  free(b.b);  free(c.b);
}

int main(int argc, char ** argv) {
  const char * data = getenv("BLR_TEST_DATA");
  if (argc >= 4) {
    buf in = load(argv[2]), out = { NULL, 0, 0 };
    char msg[256];
    int e;
    FILE * f;
    if (!in.b && in.n) return 3;
    mem_mib = argc > 6 ? (size_t) atoi(argv[6]) : 0;
    e = code(argv[1][0] == 'e', &in, &out, argc > 4 ? atoi(argv[4]) : 1,
             argc > 5 ? atoi(argv[5]) : 8, 1 << 20, msg);
    if (getenv("BLR_FRAME_STATS"))
      fprintf(stderr, "t_frame: %lu bytes to %lu, %lu candidates, %lu raw\n",
              (unsigned long) in.n, (unsigned long) out.n, n_coded, n_raw);
    if (e) { fprintf(stderr, "t_frame: %s\n", msg);  return 1; }
    if (!(f = fopen(argv[3], "wb")) || fwrite(out.b, 1, out.n, f) != out.n ||
        fclose(f)) return 3;
    free(in.b);  free(out.b);
    return 0;
  }
  if (!data || !*data) {
    fprintf(stderr, "t_frame: BLR_TEST_DATA must be set\n");
    return 1;
  }
  t_mixed(data);
  t_edges();
  t_stored(data);
  t_matroska(data);
  t_budget(data);
  t_reserve(data);
  printf("t_frame: %d checks, %d failed\n", checks, fails);
  return fails != 0;
}

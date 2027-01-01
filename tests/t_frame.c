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

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif
#include "../plugin/frame.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef BLR_THREADS
#include <pthread.h>
#endif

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

static unsigned long n_coded, n_raw, n_again;
static size_t mem_mib;
static size_t res_kib;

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
        "four threads and odd input sizes give the same frame");
  e = code(0, &a, &c, 1, 2, 7, msg);
  CHECK(e == BLRF_OK && c.n == in.n && !memcmp(c.b, in.b, in.n),
        "the frame decodes: %s", msg);
  e = code(0, &a, &c, 4, 2, 1 << 20, msg);
  CHECK(e == BLRF_OK && c.n == in.n && !memcmp(c.b, in.b, in.n),
        "the frame decodes on four threads: %s", msg);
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
        "an empty stream decodes to nothing");
  for (i = 0; i < 3000000; i++) { unsigned char x = (unsigned char) rnd();  put(&in, &x, 1); }
  CHECK(code(1, &in, &a, 3, 2, 100000, NULL) == BLRF_OK &&
        a.n > in.n && a.n < in.n + 64, "random bytes stay raw, in pieces");
  CHECK(code(0, &a, &c, 3, 2, 99999, NULL) == BLRF_OK && c.n == in.n &&
        !memcmp(c.b, in.b, in.n), "random bytes round-trip");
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
  put(&fr, "\2", 1);  put_var(&fr, in.n);  put_var(&fr, in.n + 24);
  put_var(&fr, 1);
  put(&fr, "BALROGG\0\1\0\0\0", 12);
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
  CHECK(n_coded >= 6, "Matroska files are coded in pieces (%lu)", n_coded);
  e = code(1, &in, &b, 4, 2, 3 << 20, msg);
  CHECK(e == BLRF_OK && b.n == a.n && !memcmp(a.b, b.b, a.n),
        "four threads and large inputs give the same frame");
  e = code(1, &in, &b, 3, 2, 777, msg);
  CHECK(e == BLRF_OK && b.n == a.n && !memcmp(a.b, b.b, a.n),
        "small inputs give the same frame");
  e = code(0, &a, &c, 3, 2, 1 << 16, msg);
  CHECK(e == BLRF_OK && c.n == in.n && !memcmp(c.b, in.b, in.n),
        "the frame decodes: %s", msg);
  free(in.b);  free(a.b);  free(b.b);  free(c.b);
}

static void t_wwise(const char * data) {
  static const char * const W[] = { "wwpack.pck", "ww62x.wem", "wwop6.wem" };
  buf in = { NULL, 0, 0 }, a = { NULL, 0, 0 }, b = { NULL, 0, 0 };
  buf c = { NULL, 0, 0 };
  char path[4096], msg[256];
  size_t i, k;
  int e;
  for (i = 0; i < sizeof W / sizeof *W; i++) {
    buf f;
    snprintf(path, sizeof path, "%s/%s", data, W[i]);
    f = load(path);
    if (!f.b) { CHECK(0, "%s loads", path);  return; }
    for (k = rnd() % 3000; k; k--) { unsigned char x = (unsigned char) rnd();  put(&in, &x, 1); }
    put(&in, f.b, f.n);
    free(f.b);
  }
  e = code(1, &in, &a, 1, 2, 65536, msg);
  CHECK(e == BLRF_OK && a.n < in.n, "a stream with Wwise files encodes: %s",
        msg);
  CHECK(n_coded == 5, "the Wwise files in a package are coded (%lu)", n_coded);
  e = code(1, &in, &b, 4, 2, 999, msg);
  CHECK(e == BLRF_OK && b.n == a.n && !memcmp(a.b, b.b, a.n),
        "four threads and small inputs give the same Wwise frame");
  e = code(0, &a, &c, 3, 2, 1 << 16, msg);
  CHECK(e == BLRF_OK && c.n == in.n && !memcmp(c.b, in.b, in.n),
        "the Wwise frame decodes: %s", msg);
  free(in.b);  free(a.b);  free(b.b);  free(c.b);
}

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
        "four threads give the same frame within 16 MiB");
  e = code(0, &a, &c, 4, 2, 1 << 16, msg);
  CHECK(e == BLRF_OK && c.n == in.n && !memcmp(c.b, in.b, in.n),
        "and decodes: %s", msg);
  mem_mib = 0;
  e = code(1, &in, &a, 4, 12, 65536, msg);
  CHECK(e == BLRF_OK, "the default budget encodes: %s", msg);
  mem_mib = 16;
  e = code(0, &a, &c, 4, 12, 1 << 16, msg);
  CHECK(e == BLRF_OK && c.n == in.n && !memcmp(c.b, in.b, in.n),
        "the frame decodes within 16 MiB: %s", msg);
  mem_mib = 0;
  free(in.b);  free(a.b);  free(b.b);  free(c.b);
}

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
          "jobs that exceed their reservations give the same frame: %s", msg);
#ifdef BLR_THREADS
    CHECK(n_again >= coded, "every coded job ran again alone (%lu of %lu)",
          n_again, coded);
#else
    CHECK(!n_again, "without threads no job runs again (%lu)", n_again);
#endif
    e = code(0, &a, &c, 4, 2, 1 << 16, msg);
    CHECK(e == BLRF_OK && c.n == in.n && !memcmp(c.b, in.b, in.n),
          "the frame decodes with low reservations: %s", msg);
    res_kib = 0;
  }
  mem_mib = 0;
  free(in.b);  free(a.b);  free(b.b);  free(c.b);
}

static void junk(buf * o, size_t n) {
  while (n--) { unsigned char x = (unsigned char) rnd();  put(o, &x, 1); }
}

static void mp3_frames(buf * o, const unsigned char * z, int n) {
  static const unsigned char H[4] = { 0xFF, 0xFB, 0xE8, 0x00 };
  while (n--) { put(o, H, 4);  put(o, z, 1436); }
}

static int same(const buf * a, const buf * b) {
  return a->b && b->b && a->n == b->n && !memcmp(a->b, b->b, a->n);
}

static void t_golden(const char * data, const char * regress) {
  static const char * const F[] = {
    "tiny.ogg", "cbr128_tags.mp3", "silence_st_64k.opus", "gold.mod",
    "gold.xm", "mkv_vorbis.mka", "opus_speech.webm", "sp_nb.spx"
  };
  buf in = { NULL, 0, 0 }, a = { NULL, 0, 0 }, b = { NULL, 0, 0 };
  buf c = { NULL, 0, 0 }, g;
  unsigned char * z = calloc(6000, 1);
  const char * w = getenv("BLR_FRAME_WRITE");
  char path[4096], msg[256];
  size_t i;
  FILE * f;
  if (!z || !regress || !*regress) {
    CHECK(0, "golden frame set up");  free(z);  return;
  }
  rng = 4242;
  for (i = 0; i < sizeof F / sizeof *F; i++) {
    buf s;
    snprintf(path, sizeof path, "%s/%s", data, F[i]);
    s = load(path);
    CHECK(s.b != NULL, "%s loads", F[i]);
    junk(&in, rnd() % 3000);
    put(&in, s.b, s.n);
    free(s.b);
  }
  junk(&in, 2000);  mp3_frames(&in, z, 8);  put(&in, z, 1000);
  mp3_frames(&in, z, 8);  junk(&in, 2000);  mp3_frames(&in, z, 8);
  put(&in, "APETAGEX", 8);  put_le(&in, 2000, 4);  put_le(&in, 5968, 4);
  put(&in, z, 5984);  put(&in, "TAG", 3);  put(&in, z, 125);
  junk(&in, 2000);
  CHECK(code(1, &in, &a, 1, 2, 65536, msg) == BLRF_OK,
        "the golden stream encodes: %s", msg);
  if (w && *w) {
    CHECK((f = fopen(w, "wb")) && fwrite(a.b, 1, a.n, f) == a.n && !fclose(f),
          "the golden frame is written to %s", w);
  } else {
    snprintf(path, sizeof path, "%s/frame.blf", regress);
    g = load(path);
    CHECK(same(&a, &g), "the frame is the golden frame byte for byte");
    CHECK(code(0, &g, &c, 2, 2, 1 << 16, msg) == BLRF_OK && same(&c, &in),
          "the golden frame decodes: %s", msg);
    free(g.b);
  }
  CHECK(code(1, &in, &b, 4, 2, 4093, msg) == BLRF_OK && same(&a, &b),
        "four threads and 4093-byte writes give the same frame");
  CHECK(code(1, &in, &b, 1, 2, 1, msg) == BLRF_OK && same(&a, &b),
        "one-byte writes give the same frame");
  free(z);  free(in.b);  free(a.b);  free(b.b);  free(c.b);
}

#ifdef BLR_THREADS
#define COLD 4

typedef struct { const buf * in;  buf out;  int e; } cold;

static void * cold_run(void * p) {
  cold * c = p;
  blrf_options o;
  blrf * f;
  blrf_options_default(&o);
  o.level = 2;
  if (!(f = blrf_new(1, &o, sink, &c->out))) return NULL;
  c->e = blrf_put(f, c->in->b, c->in->n);
  if (c->e == BLRF_OK) c->e = blrf_end(f);
  blrf_free(f);
  return NULL;
}

static void t_cold(const char * data) {
  pthread_t t[COLD];
  cold c[COLD];
  char path[4096];
  buf in;
  int i, made[COLD];
  snprintf(path, sizeof path, "%s/cbr128_tags.mp3", data);
  in = load(path);
  CHECK(in.b != NULL, "cbr128_tags.mp3 loads");
  for (i = 0; i < COLD; i++) {
    memset(&c[i], 0, sizeof c[i]);
    c[i].in = &in;  c[i].e = BLRF_EMEM;
    made[i] = in.b && !pthread_create(&t[i], NULL, cold_run, &c[i]);
  }
  for (i = 0; i < COLD; i++) if (made[i]) pthread_join(t[i], NULL);
  for (i = 0; i < COLD; i++)
    CHECK(made[i] && c[i].e == BLRF_OK && same(&c[i].out, &c[0].out),
          "first encoders on %d threads: encoder %d gives encoder 0's frame",
          COLD, i);
  for (i = 0; i < COLD; i++) free(c[i].out.b);
  free(in.b);
}
#else
static void t_cold(const char * data) { (void) data; }
#endif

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
    if (e) { fprintf(stderr, "t_frame: %s\n", msg);  e = 1; }
    else if (!(f = fopen(argv[3], "wb"))) e = 3;
    else {
      if (fwrite(out.b, 1, out.n, f) != out.n) e = 3;
      if (fclose(f)) e = 3;
    }
    free(in.b);  free(out.b);
    return e;
  }
  if (!data || !*data) {
    fprintf(stderr, "t_frame: BLR_TEST_DATA must be set\n");
    return 1;
  }
  t_cold(data);
  t_mixed(data);
  t_edges();
  t_stored(data);
  t_matroska(data);
  t_wwise(data);
  t_budget(data);
  t_reserve(data);
  t_golden(data, getenv("BLR_TEST_REGRESS"));
  printf("t_frame: %d checks, %d failed\n", checks, fails);
  return fails != 0;
}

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

/*  The library: its calls against the command's archives, several threads
    at once, and its errors, which must come back without leaks or exits.  */

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif
#include "balrogg.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef BLR_THREADS
#include <pthread.h>
#endif

static int fails, checks;

#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; \
  fprintf(stderr, "FAIL [api] "); fprintf(stderr, __VA_ARGS__); \
  fputc('\n', stderr); } } while (0)

static const char * const NAMES[] = {
  "tiny.ogg", "chain3.ogg", "surround51.ogg", "silence_st_64k.opus",
  "silk_mono_16k.opus", "hyb_mono_40k.opus", "surround51.opus",
  "cbr128_tags.mp3", "lsf22_mono.mp3", "free_32k.mp3", "short_m25_ape.mp3",
  /* SILK, a multiplexed file, cut files, leading junk and Matroska */
  "silk_st_fec_40ms.opus", "silk_speech_12k.opus", "theora_vorbis.ogv",
  "vorbis_cut.ogg", "opus_cut.opus", "id3:sweep.ogg", "mkv_vorbis.mka",
  /* interleaved streams: two Vorbis, a chain of Vorbis with Opus, and
     Theora, Vorbis and Opus */
  "mux_vv.ogg", "mux_vo_chain.ogg", "theora_vorbis_opus.ogv",
  /* FLAC: native, behind ID3v2 tags, and in Ogg */
  "mono8_ff12.flac", "id3_tags_st.flac", "id3:ms_ff.flac", "st_ogg.oga"
};
#define N (sizeof NAMES / sizeof *NAMES)

typedef struct { unsigned char * b;  size_t n; } buf;

static buf in[N], arc[N];

/*  "id3:NAME" is NAME behind an ID3v2 tag of 256 zero bytes.  */
#define ID3_PAD 256

static buf load(const char * dir, const char * name) {
  char path[4096];
  buf r = { NULL, 0 };
  FILE * f;
  long n;
  size_t pre = 0;
  if (!strncmp(name, "id3:", 4)) { name += 4;  pre = 10 + ID3_PAD; }
  snprintf(path, sizeof path, "%s/%s", dir, name);
  if (!(f = fopen(path, "rb"))) return r;
  if (fseek(f, 0, SEEK_END) || (n = ftell(f)) < 0 || fseek(f, 0, SEEK_SET)) {
    fclose(f);  return r;
  }
  r.b = malloc(pre + (size_t) n + 1);
  if (r.b && fread(r.b + pre, 1, (size_t) n, f) == (size_t) n)
    r.n = pre + (size_t) n;
  else { free(r.b);  r.b = NULL; }
  fclose(f);
  if (r.b && pre) {
    memset(r.b, 0, pre);
    memcpy(r.b, "ID3\3\0\0", 6);
    r.b[8] = ID3_PAD >> 7;  r.b[9] = ID3_PAD & 127;
  }
  return r;
}

/*  cmd.exe drops the first and the last quote of a command that holds more
    than two, so the whole command goes in one more pair there.  */
static int run_cmd(const char * cmd) {
#ifdef _WIN32
  char w[8320];
  snprintf(w, sizeof w, "\"%s\"", cmd);
  return system(w);
#else
  return system(cmd);
#endif
}

static int spew(const char * path, const buf * b) {
  FILE * f = fopen(path, "wb");
  int bad = !f || fwrite(b->b, 1, b->n, f) != b->n;
  if (f && fclose(f)) bad = 1;
  return !bad;
}

static int same(const void * a, size_t an, const buf * b) {
  return an == b->n && (!an || !memcmp(a, b->b, an));
}

/*  Encode and decode every file with one handle, and check the archives
    against the ones the command writes.  */
static void t_single(const char * data, const char * bin) {
  blr * h = blr_new(NULL);
  blr_options o;
  size_t i;
  blr_options_default(&o);
  o.level = 2;
  blr_free(h);
  h = blr_new(&o);
  CHECK(h != NULL, "a handle");
  if (!h) return;
  for (i = 0; i < N; i++) {
    void * out = NULL;
    size_t n = 0;
    int rc;
    in[i] = load(data, NAMES[i]);
    if (!in[i].b) { CHECK(0, "%s: load", NAMES[i]);  continue; }
    CHECK(blr_detect(in[i].b, in[i].n) != BLR_KIND_UNKNOWN,
          "%s: detected", NAMES[i]);
    rc = blr_encode(h, in[i].b, in[i].n, &out, &n);
    CHECK(rc == BLR_OK && !*blr_message(h), "%s: encodes (%d %s)", NAMES[i],
          rc, blr_message(h));
    if (rc) continue;
    arc[i].b = out;  arc[i].n = n;
    CHECK(blr_detect(out, n) == BLR_KIND_ARCHIVE, "%s: archive detected",
          NAMES[i]);
    rc = blr_decode(h, out, n, &out, &n);
    CHECK(rc == BLR_OK && same(out, n, &in[i]), "%s: decodes (%d %s)",
          NAMES[i], rc, blr_message(h));
    if (!rc) blr_release(out);
    if (bin) {
      char cmd[8192], tmp[64], src[64];
      buf c;
      sprintf(tmp, "t_api-%u.blr", (unsigned) i);
      sprintf(src, "t_api-%u.in", (unsigned) i);
      remove(tmp);
      CHECK(spew(src, &in[i]), "%s: a copy for the command", NAMES[i]);
      snprintf(cmd, sizeof cmd, "\"%s\" -2 e %s %s", bin, src, tmp);
      CHECK(run_cmd(cmd) == 0, "%s: the command encodes", NAMES[i]);
      c = load(".", tmp);
      CHECK(c.b && same(c.b, c.n, &arc[i]),
            "%s: the library writes the command's archive", NAMES[i]);
      free(c.b);  remove(tmp);  remove(src);
    }
  }
  blr_free(h);
}

#define ROUNDS 2
#define THREADS 8

typedef struct { int id, bad; } worker;

static void * work(void * p) {
  worker * w = p;
  blr_options o;
  blr * h;
  int r;
  size_t k;
  blr_options_default(&o);
  o.level = 2;
  if (!(h = blr_new(&o))) { w->bad++;  return NULL; }
  for (r = 0; r < ROUNDS; r++)
    for (k = 0; k < N; k++) {
      size_t i = (k + (size_t) w->id) % N, n;
      void * out;
      if (!arc[i].b) continue;
      if ((k + (size_t) w->id + (size_t) r) & 1) {
        if (blr_encode(h, in[i].b, in[i].n, &out, &n) ||
            !same(out, n, &arc[i])) w->bad++;
      } else if (blr_decode(h, arc[i].b, arc[i].n, &out, &n) ||
                 !same(out, n, &in[i])) w->bad++;
      blr_release(out);
    }
  blr_free(h);
  return NULL;
}

static void t_threads(void) {
#ifdef BLR_THREADS
  pthread_t t[THREADS];
  worker w[THREADS];
  int i, made[THREADS];
  for (i = 0; i < THREADS; i++) {
    w[i].id = i;  w[i].bad = 0;
    made[i] = !pthread_create(&t[i], NULL, work, &w[i]);
    CHECK(made[i], "thread %d starts", i);
  }
  for (i = 0; i < THREADS; i++)
    if (made[i]) {
      pthread_join(t[i], NULL);
      CHECK(!w[i].bad, "thread %d: %d results differ from one thread's", i,
            w[i].bad);
    }
#else
  worker w;
  w.id = 3;  w.bad = 0;
  work(&w);
  CHECK(!w.bad, "repeated calls: %d results differ", w.bad);
#endif
}

typedef struct { const buf * b;  size_t at, step;  int fail_at; } src;

static long rd(void * ctx, void * p, size_t n) {
  src * s = ctx;
  size_t k = s->b->n - s->at;
  if (s->fail_at >= 0 && s->at >= (size_t) s->fail_at) return -1;
  if (k > n) k = n;
  if (k > s->step) k = s->step;
  memcpy(p, s->b->b + s->at, k);
  s->at += k;
  return (long) k;
}

typedef struct { buf b;  size_t cap;  int fail; } sink;

static int wr(void * ctx, const void * p, size_t n) {
  sink * s = ctx;
  if (s->fail) return 1;
  if (s->b.n + n > s->cap) {
    s->cap = (s->b.n + n) * 2;
    s->b.b = realloc(s->b.b, s->cap);
    if (!s->b.b) return 1;
  }
  memcpy(s->b.b + s->b.n, p, n);
  s->b.n += n;
  return 0;
}

static void t_callbacks(void) {
  blr * h = blr_new(NULL);
  size_t i = 7;
  src s;
  sink k;
  if (!h || !in[i].b || !arc[i].b) { CHECK(0, "callback set up");  return; }
  blr_free(h);
  { blr_options o;  blr_options_default(&o);  o.level = 2;  h = blr_new(&o); }
  s.b = &in[i];  s.at = 0;  s.step = 1000;  s.fail_at = -1;
  memset(&k, 0, sizeof k);
  CHECK(blr_encode_cb(h, rd, &s, wr, &k) == BLR_OK &&
        same(k.b.b, k.b.n, &arc[i]), "callbacks encode in pieces");
  free(k.b.b);  memset(&k, 0, sizeof k);
  s.b = &arc[i];  s.at = 0;
  CHECK(blr_decode_cb(h, rd, &s, wr, &k) == BLR_OK &&
        same(k.b.b, k.b.n, &in[i]), "callbacks decode in pieces");
  free(k.b.b);  memset(&k, 0, sizeof k);
  s.at = 0;  s.fail_at = 100;
  CHECK(blr_decode_cb(h, rd, &s, wr, &k) == BLR_E_IO && *blr_message(h),
        "a failing read callback stops the call: %s", blr_message(h));
  free(k.b.b);  memset(&k, 0, sizeof k);
  s.at = 0;  s.fail_at = -1;  k.fail = 1;
  CHECK(blr_decode_cb(h, rd, &s, wr, &k) == BLR_E_IO,
        "a failing write callback stops the call");
  free(k.b.b);
  for (i = 0; i < N; i++) {
    if (!arc[i].b) continue;
    memset(&k, 0, sizeof k);
    s.b = &arc[i];  s.at = 0;  s.step = 777;  s.fail_at = -1;
    CHECK(blr_decode_cb(h, rd, &s, wr, &k) == BLR_OK &&
          same(k.b.b, k.b.n, &in[i]), "%s: decodes to a write callback (%s)",
          NAMES[i], blr_message(h));
    free(k.b.b);
  }
  blr_free(h);
}

/*  Damaged and hostile inputs, and a budget too small to work in.  */
static void t_errors(void) {
  blr_options o;
  blr * h;
  void * out = NULL;
  size_t n = 0, i, cut;
  int rc;
  unsigned char junk[4096];
  blr_options_default(&o);
  o.level = 2;
  h = blr_new(&o);
  if (!h) { CHECK(0, "a handle");  return; }
  for (i = 0; i < sizeof junk; i++) junk[i] = (unsigned char) (i * 7 + 3);
  rc = blr_encode(h, junk, sizeof junk, &out, &n);
  CHECK(rc == BLR_E_REFUSED && strstr(blr_message(h), "is not") && !out,
        "unknown data is refused: %d %s", rc, blr_message(h));
  rc = blr_decode(h, junk, sizeof junk, &out, &n);
  CHECK(rc != BLR_OK && *blr_message(h) && !out,
        "junk does not decode: %d %s", rc, blr_message(h));
  rc = blr_encode(h, NULL, 0, &out, &n);
  CHECK(rc == BLR_E_REFUSED, "an empty input is refused: %d", rc);
  for (i = 0; i < N; i++) {
    if (!arc[i].b) continue;
    for (cut = 1; cut < arc[i].n; cut += arc[i].n / 5 + 1) {
      rc = blr_decode(h, arc[i].b, cut, &out, &n);
      CHECK(rc != BLR_OK && *blr_message(h),
            "%s cut to %lu bytes fails: %d", NAMES[i], (unsigned long) cut, rc);
      if (!rc) blr_release(out);
    }
    { unsigned char * b = malloc(arc[i].n);
      size_t at;
      for (at = arc[i].n / 3; at < arc[i].n; at += arc[i].n / 3 + 1) {
        memcpy(b, arc[i].b, arc[i].n);
        b[at] ^= 0x10;
        rc = blr_decode(h, b, arc[i].n, &out, &n);
        CHECK(rc != BLR_OK || same(out, n, &in[i]),
              "%s with a flipped bit fails or decodes right", NAMES[i]);
        if (!rc) blr_release(out);
      }
      free(b); }
  }
  blr_free(h);
  o.memory_mib = 1;
  h = blr_new(&o);
  if (!h) { CHECK(0, "a small handle");  return; }
  cut = 0;
  for (i = 0; i < N; i++) {
    if (!in[i].b) continue;
    rc = blr_encode(h, in[i].b, in[i].n, &out, &n);
    CHECK(rc == BLR_E_MEMORY || (rc == BLR_OK && same(out, n, &arc[i])),
          "%s in 1 MiB: %d %s", NAMES[i], rc, blr_message(h));
    if (rc == BLR_E_MEMORY && strstr(blr_message(h), "cap")) cut++;
    if (!rc) blr_release(out);
  }
  CHECK(cut > 0, "a 1 MiB budget stops some encodes");
  blr_free(h);
  o.memory_mib = 2048;  o.level = 0;
  CHECK(blr_new(&o) == NULL, "level 0 is refused");
  o.level = 21;
  CHECK(blr_new(&o) == NULL, "level 21 is refused");
}

static void t_verify(void) {
  blr_options o;
  blr * h;
  void * out;
  size_t n;
  blr_options_default(&o);
  o.level = 2;  o.verify = 1;
  h = blr_new(&o);
  if (!h || !in[0].b || !arc[0].b) { CHECK(0, "verify set up");  return; }
  CHECK(blr_encode(h, in[0].b, in[0].n, &out, &n) == BLR_OK &&
        same(out, n, &arc[0]), "a verified encode writes the same archive");
  blr_release(out);
  blr_free(h);
}

/*  A file whose archive would be larger than itself is stored, and a
    stored archive decodes through the library like any other.  */
static void t_stored(const char * data, const char * bin) {
  blr_options o;
  blr * h;
  buf x = load(data, "short_4fr_lsf.mp3"), a;
  void * out = NULL, * dec = NULL;
  size_t n = 0, m = 0;
  blr_options_default(&o);
  o.level = 1;
  h = blr_new(&o);
  if (!h || !x.b) { CHECK(0, "stored set up");  blr_free(h);  free(x.b);  return; }
  CHECK(blr_encode(h, x.b, x.n, &out, &n) == BLR_OK && n == x.n + 22 &&
        ((unsigned char *) out)[8] == 0x81,
        "a file that does not shrink is stored (%lu of %lu bytes)",
        (unsigned long) n, (unsigned long) x.n);
  a.b = out;  a.n = n;
  CHECK(out && blr_detect(out, n) == BLR_KIND_ARCHIVE,
        "a stored archive is detected");
  CHECK(out && blr_decode(h, out, n, &dec, &m) == BLR_OK && same(dec, m, &x),
        "a stored archive decodes");
  blr_release(dec);  dec = NULL;
  if (out) {
    src s;
    sink k;
    s.b = &a;  s.at = 0;  s.step = 333;  s.fail_at = -1;
    memset(&k, 0, sizeof k);
    CHECK(blr_decode_cb(h, rd, &s, wr, &k) == BLR_OK && same(k.b.b, k.b.n, &x),
          "a stored archive decodes to a write callback");
    free(k.b.b);
  }
  if (out && n > 23) {
    ((unsigned char *) out)[n - 1] ^= 1;
    CHECK(blr_decode(h, out, n, &dec, &m) != BLR_OK && !dec,
          "a damaged stored archive is refused: %s", blr_message(h));
    ((unsigned char *) out)[n - 1] ^= 1;
    CHECK(blr_decode(h, out, n - 1, &dec, &m) != BLR_OK && !dec,
          "a cut stored archive is refused");
  }
  if (bin && out) {
    char cmd[8192];
    buf c;
    remove("t_api-st.blr");
    snprintf(cmd, sizeof cmd,
             "\"%s\" -1 e \"%s/short_4fr_lsf.mp3\" t_api-st.blr", bin, data);
    CHECK(run_cmd(cmd) == 0, "the command stores it too");
    c = load(".", "t_api-st.blr");
    CHECK(c.b && same(c.b, c.n, &a),
          "the library writes the command's stored archive");
    free(c.b);  remove("t_api-st.blr");
  }
  blr_release(out);  blr_free(h);  free(x.b);
}

int main(void) {
  const char * data = getenv("BLR_TEST_DATA"), * bin = getenv("BLR");
  size_t i;
  if (!data || !*data) {
    fprintf(stderr, "t_api: BLR_TEST_DATA must be set\n");
    return 1;
  }
  t_single(data, bin && *bin ? bin : NULL);
  t_threads();
  t_callbacks();
  t_errors();
  t_verify();
  t_stored(data, bin && *bin ? bin : NULL);
  for (i = 0; i < N; i++) { free(in[i].b);  blr_release(arc[i].b); }
  printf("t_api: %d checks, %d failed\n", checks, fails);
  return fails != 0;
}

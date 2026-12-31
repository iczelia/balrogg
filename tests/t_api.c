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
  "silk_st_fec_40ms.opus", "silk_speech_12k.opus", "theora_vorbis.ogv",
  "vorbis_cut.ogg", "opus_cut.opus", "id3:sweep.ogg", "mkv_vorbis.mka",
  "mux_vv.ogg", "mux_vo_chain.ogg", "theora_vorbis_opus.ogv",
  "mono8_ff12.flac", "id3_tags_st.flac", "id3:ms_ff.flac", "st_ogg.oga",
  "th_420.ogv", "th_flac.ogv",
  "sp_nb.spx", "sp_vbr.spx", "mux_vs.ogg", "th_speex.ogv", "ww62.wem",
  "wwop2.wem", "wwbank.bnk"
};
#define N (sizeof NAMES / sizeof *NAMES)

typedef struct { unsigned char * b;  size_t n; } buf;

static buf in[N], arc[N];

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

static int run_cmd(const char * cmd) {
#if defined(_WIN32)
  char w[8320];
  snprintf(w, sizeof w, "\"%s\"", cmd);
  return system(w);
#elif defined(HAVE_SYSTEM)
  return system(cmd);
#else
  (void) cmd;
  return -1;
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
      snprintf(tmp, sizeof tmp, "t_api-%u.blr", (unsigned) i);
      snprintf(src, sizeof src, "t_api-%u.in", (unsigned) i);
      remove(tmp);
      CHECK(spew(src, &in[i]), "%s: a copy for the command", NAMES[i]);
      snprintf(cmd, sizeof cmd, "\"%s\" -n -2 e %s %s", bin, src, tmp);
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

#ifdef BLR_THREADS
#define COLD_LEVEL 17

typedef struct { const buf * b;  void * out;  size_t n;  int rc; } cold;

static void * cold_work(void * p) {
  cold * c = p;
  blr_options o;
  blr * h;
  blr_options_default(&o);
  o.level = COLD_LEVEL;
  if (!(h = blr_new(&o))) return NULL;
  c->rc = blr_encode(h, c->b->b, c->b->n, &c->out, &c->n);
  blr_free(h);
  return NULL;
}

static void t_cold(const char * data) {
  pthread_t t[THREADS];
  cold c[THREADS];
  buf b = load(data, "tiny.ogg"), a;
  blr * h;
  void * out = NULL;
  size_t n = 0;
  int i, made[THREADS];
  CHECK(b.b != NULL, "tiny.ogg: load");
  for (i = 0; i < THREADS; i++) {
    c[i].b = &b;  c[i].out = NULL;  c[i].n = 0;  c[i].rc = BLR_E_MEMORY;
    made[i] = b.b && !pthread_create(&t[i], NULL, cold_work, &c[i]);
  }
  for (i = 0; i < THREADS; i++) if (made[i]) pthread_join(t[i], NULL);
  a.b = c[0].out;  a.n = c[0].n;
  for (i = 0; i < THREADS; i++) {
    CHECK(made[i] && c[i].rc == BLR_OK && same(c[i].out, c[i].n, &a),
          "first calls on %d threads: thread %d gives thread 0's archive",
          THREADS, i);
    if (i) blr_release(c[i].out);
  }
  h = blr_new(NULL);
  CHECK(h && a.b && !blr_decode(h, a.b, a.n, &out, &n) && same(out, n, &b),
        "first calls on %d threads: the archive decodes", THREADS);
  blr_release(out);  blr_release(a.b);  blr_free(h);  free(b.b);
}
#else
static void t_cold(const char * data) { (void) data; }
#endif

typedef struct { const buf * b;  size_t at, step;  int fail_at; } src;

static int rd(void * ctx, void * p, size_t n, size_t * got) {
  src * s = ctx;
  size_t k = s->b->n - s->at;
  if (s->fail_at >= 0 && s->at >= (size_t) s->fail_at) return 1;
  if (k > n) k = n;
  if (k > s->step) k = s->step;
  memcpy(p, s->b->b + s->at, k);
  s->at += k;  *got = k;
  return 0;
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
  o.level = 2;  o.size = 0;
  CHECK(blr_new(&o) == NULL, "options without a size are refused");
}

static void t_meta(void) {
  blr_options o;
  blr * h;
  blr_meta m, g;
  void * out = NULL, * back = NULL;
  size_t n = 0, bn = 0;
  blr_options_default(&o);  o.level = 2;
  h = blr_new(&o);
  if (!h || !in[0].b) { CHECK(0, "meta set up");  blr_free(h);  return; }
  memset(&m, 0, sizeof m);
  m.has = BLR_META_TIME | BLR_META_MODE | BLR_META_OWNER;
  m.sec = -86401;  m.nsec = 999999999;  m.mode = 04755;  m.uid = 7;  m.gid = 9;
  CHECK(blr_set_meta(h, &m) == BLR_OK, "valid details are accepted");
  CHECK(blr_encode(h, in[0].b, in[0].n, &out, &n) == BLR_OK &&
        blr_decode(h, out, n, &back, &bn) == BLR_OK && same(back, bn, &in[0]),
        "an archive with details round trips");
  blr_get_meta(h, &g);
  CHECK(g.has == m.has && g.sec == m.sec && g.nsec == m.nsec &&
        g.mode == m.mode && g.uid == m.uid && g.gid == m.gid,
        "decoding returns the stored details");
  blr_release(out);  blr_release(back);
  m.nsec = 1000000000u;
  CHECK(blr_set_meta(h, &m) == BLR_E_USAGE, "a nanosecond count of 1e9 is refused");
  m.nsec = 0;  m.mode = 010000;
  CHECK(blr_set_meta(h, &m) == BLR_E_USAGE, "mode bits above 07777 are refused");
  CHECK(blr_set_meta(h, NULL) == BLR_OK &&
        blr_encode(h, in[0].b, in[0].n, &out, &n) == BLR_OK &&
        same(out, n, &arc[0]), "without details the archive is unchanged");
  blr_release(out);
  CHECK(blr_decode(h, arc[0].b, arc[0].n, &back, &bn) == BLR_OK, "plain decode");
  blr_get_meta(h, &g);
  CHECK(!g.has, "an archive without details returns none");
  blr_release(back);
  blr_free(h);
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

static int enc_cap(size_t i, size_t mib, size_t * peak) {
  blr_options o;
  blr * h;
  void * out = NULL;
  size_t n = 0;
  int rc;
  blr_options_default(&o);
  o.level = 2;  o.memory_mib = mib;  o.verify = 1;
  if (!(h = blr_new(&o))) return -1;
  rc = blr_encode(h, in[i].b, in[i].n, &out, &n);
  if (peak) *peak = blr_peak(h);
  if (!rc && !same(out, n, &arc[i])) rc = -2;
  blr_release(out);  blr_free(h);
  return rc;
}

static void t_caps(void) {
  size_t i, k, mib, peak;
  int rc;
  for (i = 0; i < N; i++) {
    if (!arc[i].b) continue;
    rc = enc_cap(i, 0, &peak);
    CHECK(rc == BLR_OK, "%s: a verified encode without a cap (%d)", NAMES[i],
          rc);
    rc = enc_cap(i, (peak >> 20) + 1, NULL);
    CHECK(rc == BLR_OK, "%s: a cap of the reported peak %lu holds a verified "
          "encode (%d)", NAMES[i], (unsigned long) peak, rc);
    if (!strstr(NAMES[i], ".ogv")) continue;
    for (k = 1; k < 8; k++) {
      mib = (peak >> 20) * k / 8;
      rc = enc_cap(i, mib ? mib : 1, NULL);
      CHECK(rc == BLR_OK || rc == BLR_E_MEMORY, "%s: %lu MiB gives the "
            "archive or fails for memory (%d)", NAMES[i], (unsigned long) mib,
            rc);
    }
  }
}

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
  CHECK(blr_encode(h, x.b, x.n, &out, &n) == BLR_OK && n == x.n + 24 &&
        ((unsigned char *) out)[8] == 1,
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
  if (out && n > 25) {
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
             "\"%s\" -n -1 e \"%s/short_4fr_lsf.mp3\" t_api-st.blr", bin, data);
    CHECK(run_cmd(cmd) == 0, "the command stores it too");
    c = load(".", "t_api-st.blr");
    CHECK(c.b && same(c.b, c.n, &a),
          "the library writes the command's stored archive");
    free(c.b);  remove("t_api-st.blr");
  }
  blr_release(out);  blr_free(h);  free(x.b);
}

#define PAGE_HEAD 27

typedef struct { unsigned char * d;  size_t n, np, * len; } pkts;

static size_t total(const size_t * len, size_t n) {
  size_t s = 0;
  while (n--) s += len[n];
  return s;
}

static int unogg(const buf * f, pkts * p) {
  size_t at = 0, cur = 0;
  memset(p, 0, sizeof *p);
  p->d = malloc(f->n + 1);  p->len = malloc((f->n + 1) * sizeof *p->len);
  if (!p->d || !p->len) return 0;
  while (f->n - at >= PAGE_HEAD && !memcmp(f->b + at, "OggS", 4)) {
    const unsigned char * lace = f->b + at + PAGE_HEAD;
    size_t i, segs = f->b[at + PAGE_HEAD - 1];
    if (f->n - at - PAGE_HEAD < segs) return 0;
    at += PAGE_HEAD + segs;
    for (i = 0; i < segs; i++) {
      if (lace[i] > f->n - at) return 0;
      memcpy(p->d + p->n, f->b + at, lace[i]);
      p->n += lace[i];  at += lace[i];  cur += lace[i];
      if (lace[i] < 255) { p->len[p->np++] = cur;  cur = 0; }
    }
  }
  return at == f->n && !cur;
}

static void part(const pkts * p, size_t from, size_t np, pkts * r) {
  r->d = p->d + total(p->len, from);  r->len = p->len + from;
  r->np = np;  r->n = total(r->len, np);
}

static int split(const pkts * p, int kind, pkts * hd, pkts * au) {
  size_t nh = kind == BLR_KIND_OPUS ? 1 : 3, skip = kind == BLR_KIND_OPUS ? 2 : 3;
  if (p->np < skip) return 0;
  part(p, 0, nh, hd);  part(p, skip, p->np - skip, au);
  return 1;
}

static int equal(const void * d, const size_t * len, size_t np, const pkts * p) {
  return np == p->np && (!np || !memcmp(len, p->len, np * sizeof *len)) &&
         (!p->n || !memcmp(d, p->d, p->n));
}

static int enc_pk(blr * h, int kind, const pkts * hd, const pkts * au, buf * a) {
  size_t n = 1;
  void * out = &n;
  int rc = blr_encode_packets(h, kind, hd->d, hd->len, hd->np, au->d, au->len,
                              au->np, &out, &n);
  CHECK(rc ? !out && !n : out && n, "packet encoder output (%d)", rc);
  a->b = out;  a->n = n;
  return rc;
}

static int dec_pk(blr * h, const buf * a, int kind, const pkts * hd,
                  const pkts * au) {
  void * d[2] = { d, d };
  size_t * len[2], n[2] = { 1, 1 };
  int k = -1, rc;
  len[0] = len[1] = n;
  rc = blr_decode_packets(h, a->b, a->n, &k, &d[0], &len[0], &n[0], &d[1],
                          &len[1], &n[1]);
  if (rc) {
    CHECK(!d[0] && !d[1] && !len[0] && !len[1] && !n[0] && !n[1] &&
          k == BLR_KIND_UNKNOWN, "a failed packet decode leaves no output");
    return rc;
  }
  if (hd)
    CHECK(k == kind && equal(d[0], len[0], n[0], hd) &&
          equal(d[1], len[1], n[1], au), "%lu packets come back the same",
          (unsigned long) au->np);
  blr_release(d[0]);  blr_release(d[1]);
  blr_release(len[0]);  blr_release(len[1]);
  return rc;
}

static void trip(blr * h, const char * what, int kind, const pkts * hd,
                 const pkts * au) {
  buf a, ogg, b;
  pkts p, ph, pa;
  void * out = NULL;
  size_t n = 0;
  int rc = enc_pk(h, kind, hd, au, &a);
  CHECK(rc == BLR_OK, "%s: packets encode (%d %s)", what, rc, blr_message(h));
  if (rc) return;
  rc = dec_pk(h, &a, kind, hd, au);
  CHECK(rc == BLR_OK, "%s: packets decode (%d %s)", what, rc, blr_message(h));
  rc = blr_decode(h, a.b, a.n, &out, &n);
  ogg.b = out;  ogg.n = n;
  CHECK(rc == BLR_OK && blr_detect(out, n) == kind, "%s: decodes to Ogg (%d)",
        what, rc);
  if (!rc) {
    CHECK(unogg(&ogg, &p) && split(&p, kind, &ph, &pa) &&
          equal(ph.d, ph.len, ph.np, hd) && equal(pa.d, pa.len, pa.np, au),
          "%s: the Ogg file has the same packets", what);
    free(p.d);  free(p.len);
    rc = blr_encode(h, ogg.b, ogg.n, &out, &n);
    b.b = out;  b.n = n;
    CHECK(rc == BLR_OK && same(b.b, b.n, &a), "%s: the archive is of that file",
          what);
    blr_release(b.b);
  }
  blr_release(ogg.b);  blr_release(a.b);
}

static void t_packet_cli(blr * h, const char * bin, int kind, const pkts * hd,
                         const pkts * au) {
  char cmd[8192];
  buf a, c;
  void * out = NULL;
  size_t n = 0;
  if (enc_pk(h, kind, hd, au, &a)) { CHECK(0, "a packet archive");  return; }
  remove("t_api-pk.ogg");
  CHECK(spew("t_api-pk.blr", &a), "a packet archive for the command");
  snprintf(cmd, sizeof cmd, "\"%s\" d t_api-pk.blr t_api-pk.ogg", bin);
  CHECK(run_cmd(cmd) == 0, "the command decodes a packet archive");
  c = load(".", "t_api-pk.ogg");
  CHECK(blr_decode(h, a.b, a.n, &out, &n) == BLR_OK && c.b && same(out, n, &c),
        "the command writes the same Ogg file");
  blr_release(out);  blr_release(a.b);  free(c.b);
  remove("t_api-pk.blr");  remove("t_api-pk.ogg");
}

static void t_form(blr * h, int kind, const void * ogg, size_t n) {
  buf c;
  void * out = NULL;
  int rc = blr_encode(h, ogg, n, &out, &n);
  c.b = out;  c.n = n;
  CHECK(rc == BLR_OK && dec_pk(h, &c, kind, NULL, NULL) == BLR_E_REFUSED,
        "an Ogg file of another form is refused");
  blr_release(out);
}

#define PAGE_FULL 8192
#define OPUS_MAX 61440

static const size_t LENS[] = {
  0, 1, 0, 0, 3, 254, 255, 256, 509, 510, 511, 8191, 8192, 8193, 61439, OPUS_MAX,
  65024, 65025, 65026, 65279, 65280, 65281, 130049, 130050, 130051, 200000, 0
};
#define NLENS (sizeof LENS / sizeof *LENS)
#define MANY 40000

static void opus_fill(unsigned char * d, size_t n) {
  size_t i, k;
  memset(d, 0, n);
  d[0] = 0xF8;
  if (n < 3) return;
  k = (n - 3) / 255;
  d[0] |= 3;  d[1] = 0x41;
  for (i = 0; i < k; i++) d[2 + i] = 255;
  d[2 + k] = (unsigned char) ((n - 3) % 255);
}

static void t_lengths(blr * h, int kind, const pkts * hd) {
  pkts p;
  buf a;
  void * out = NULL;
  size_t i, j, sum = 0, n = 0;
  p.d = malloc(total(LENS, NLENS) + 1);  p.len = malloc(MANY * sizeof *p.len);
  if (!p.d || !p.len) { CHECK(0, "length set up");  free(p.d);  free(p.len);  return; }
  for (i = p.np = 0; i < NLENS; i++) {
    unsigned char * d = p.d + sum;
    size_t k = LENS[i], one = p.np;
    pkts q;
    if (kind == BLR_KIND_OPUS && (!k || k > OPUS_MAX)) continue;
    if (kind == BLR_KIND_OPUS) opus_fill(d, k);
    else for (j = 0; j < k; j++) d[j] = (unsigned char) (j * j >> 7 & 0xFE);
    p.len[p.np++] = k;  sum += k;
    q.d = d;  q.len = p.len + one;  q.np = 1;  q.n = k;
    trip(h, "one length", kind, hd, &q);
  }
  p.n = sum;
  trip(h, "all lengths", kind, hd, &p);
  memset(p.d, 0, MANY);
  for (i = 0; i < MANY; i++) p.len[i] = kind == BLR_KIND_OPUS || i % 3;
  for (i = sum = 0; i < MANY; i++) sum += p.len[i] = p.len[i] != 0;
  p.np = MANY;  p.n = sum;
  trip(h, "many packets", kind, hd, &p);
  p.np = 1;  p.n = p.len[0] = PAGE_FULL;
  opus_fill(p.d, p.n);
  if (kind == BLR_KIND_VORBIS) p.d[0] = 0;
  if (!enc_pk(h, kind, hd, &p, &a)) {
    CHECK(blr_decode(h, a.b, a.n, &out, &n) == BLR_OK, "a full page decodes");
    if (out) {
      memcpy(p.d, out, n);  memcpy(p.d + n, p.d + n - PAGE_HEAD, PAGE_HEAD);
      t_form(h, kind, p.d, n - PAGE_HEAD);
      t_form(h, kind, p.d, n + PAGE_HEAD);
    }
    blr_release(out);  blr_release(a.b);
  }
  if (kind == BLR_KIND_OPUS) {
    p.np = 1;  p.n = p.len[0] = OPUS_MAX + 1;
    opus_fill(p.d, p.n);
    CHECK(enc_pk(h, kind, hd, &p, &a) == BLR_E_REFUSED,
          "an Opus packet over the limit is refused");
    p.n = p.len[0] = 0;
    CHECK(enc_pk(h, kind, hd, &p, &a) == BLR_E_REFUSED,
          "an empty Opus packet is refused");
  }
  free(p.d);  free(p.len);
}

static void t_packet_refusals(blr * h, int kind, const pkts * hd,
                              const pkts * au) {
  const int other = kind == BLR_KIND_OPUS ? BLR_KIND_VORBIS : BLR_KIND_OPUS;
  static const int KINDS[] = { -1, BLR_KIND_UNKNOWN, BLR_KIND_MP3,
                               BLR_KIND_MATROSKA, BLR_KIND_ARCHIVE };
  size_t i, n = 0, huge[3], cut, * len[2];
  pkts x = *hd, zero;
  buf a;
  void * out = NULL, * d[2];
  int k, rc;
  memset(&zero, 0, sizeof zero);
  for (i = 0; i < sizeof KINDS / sizeof *KINDS; i++)
    CHECK(enc_pk(h, KINDS[i], hd, au, &a) == BLR_E_USAGE, "kind %d is refused",
          KINDS[i]);
  CHECK(enc_pk(h, other, hd, au, &a) == BLR_E_USAGE, "another kind is refused");
  for (x.np = 0; x.np < 5; x.np++)
    if (x.np != hd->np)
      CHECK(enc_pk(h, kind, &x, au, &a) == BLR_E_USAGE, "%lu headers are refused",
            (unsigned long) x.np);
  x = *hd;  x.d = NULL;
  CHECK(enc_pk(h, kind, &x, au, &a) == BLR_E_USAGE, "NULL headers");
  x = *hd;  x.len = NULL;
  CHECK(enc_pk(h, kind, &x, au, &a) == BLR_E_USAGE, "NULL header lengths");
  x = *au;  x.d = NULL;
  CHECK(enc_pk(h, kind, hd, &x, &a) == BLR_E_USAGE, "NULL packets");
  x = *au;  x.len = NULL;
  CHECK(enc_pk(h, kind, hd, &x, &a) == BLR_E_USAGE, "NULL packet lengths");
  huge[0] = huge[1] = huge[2] = (size_t) -1 / 2;
  x = *au;  x.len = huge;  x.np = 3;
  CHECK(enc_pk(h, kind, hd, &x, &a) == BLR_E_USAGE, "a length overflow");
  CHECK(enc_pk(NULL, kind, hd, au, &a) == BLR_E_USAGE, "a NULL handle");
  CHECK(blr_encode_packets(h, kind, hd->d, hd->len, hd->np, au->d, au->len,
                           au->np, NULL, &n) == BLR_E_USAGE &&
        blr_encode_packets(h, kind, hd->d, hd->len, hd->np, au->d, au->len,
                           au->np, &out, NULL) == BLR_E_USAGE, "NULL outputs");
  x = *hd;  x.d = au->d;
  if (total(hd->len, hd->np) <= au->n)
    CHECK(enc_pk(h, kind, &x, au, &a) == BLR_E_REFUSED,
          "headers of another kind of packet are refused");
  x = *hd;  x.len = huge;
  for (i = 0; i < hd->np; i++) huge[i] = i ? 1 : 7;
  CHECK(enc_pk(h, kind, &x, au, &a) == BLR_E_REFUSED, "short headers are refused");

  rc = enc_pk(h, kind, hd, &zero, &a);
  CHECK(rc == BLR_OK, "no packets and NULL encode: %d %s", rc, blr_message(h));
  blr_release(a.b);
  if (enc_pk(h, kind, hd, au, &a)) { CHECK(0, "a packet archive");  return; }
  CHECK(dec_pk(NULL, &a, 0, NULL, NULL) == BLR_E_USAGE, "decoding: a NULL handle");
  CHECK(blr_decode_packets(h, a.b, a.n, NULL, &d[0], &len[0], &n, &d[1], &len[1],
                           &n) == BLR_E_USAGE &&
        blr_decode_packets(h, a.b, a.n, &k, NULL, &len[0], &n, &d[1], &len[1],
                           &n) == BLR_E_USAGE &&
        blr_decode_packets(h, a.b, a.n, &k, &d[0], &len[0], &n, &d[1], NULL,
                           &n) == BLR_E_USAGE &&
        blr_decode_packets(h, a.b, a.n, &k, &d[0], &len[0], &n, &d[1], &len[1],
                           NULL) == BLR_E_USAGE, "decoding: NULL outputs");
  for (cut = 0; cut < a.n; cut += a.n / 7 + 1) {
    buf c = a;
    c.n = cut;
    CHECK(dec_pk(h, &c, kind, NULL, NULL) != BLR_OK, "a cut packet archive fails");
    a.b[cut] ^= 0x10;
    dec_pk(h, &a, kind, hd, au);
    a.b[cut] ^= 0x10;
  }
  if (blr_decode(h, a.b, a.n, &out, &n) == BLR_OK) {
    unsigned char * b = out;
    for (i = n - PAGE_HEAD; memcmp(b + i, "OggS", 4); i--) ;
    b[i + 6] ^= 1;
    t_form(h, kind, b, n);
    blr_release(b);
  } else CHECK(0, "a packet archive decodes");
  blr_release(a.b);
}

static void t_packets(const char * bin) {
  static const char * const PK[] = {
    "tiny.ogg", "surround51.ogg", "silk_mono_16k.opus", "surround51.opus",
    "silk_st_fec_40ms.opus"
  };
  blr_options o;
  blr * h, * small, * ver;
  size_t i, j, low = 0;
  blr_options_default(&o);
  o.level = 2;  h = blr_new(&o);
  o.verify = 1;  ver = blr_new(&o);
  o.verify = 0;  o.memory_mib = 1;  small = blr_new(&o);
  if (!h || !small || !ver) { CHECK(0, "packet set up");  return; }
  for (i = 0; i < sizeof PK / sizeof *PK; i++) {
    pkts p, hd, au, few;
    buf a;
    int kind, rc;
    for (j = 0; strcmp(NAMES[j], PK[i]); j++) ;
    if (!in[j].b) continue;
    kind = blr_detect(in[j].b, in[j].n);
    if (!unogg(&in[j], &p) || !split(&p, kind, &hd, &au)) {
      CHECK(0, "%s: packets", PK[i]);  free(p.d);  free(p.len);  continue;
    }
    trip(h, PK[i], kind, &hd, &au);
    trip(ver, PK[i], kind, &hd, &au);
    part(&au, 0, 1, &few);
    trip(h, "one packet", kind, &hd, &few);
    part(&au, 0, 0, &few);
    trip(h, "no packets", kind, &hd, &few);
    if (i == 0 || i == 2) {
      t_lengths(h, kind, &hd);
      t_packet_refusals(h, kind, &hd, &au);
      if (bin) t_packet_cli(h, bin, kind, &hd, &au);
    }
    CHECK(dec_pk(h, &arc[j], kind, NULL, NULL) == BLR_E_REFUSED,
          "%s: the archive of a file is no packet archive", PK[i]);
    rc = enc_pk(small, kind, &hd, &au, &a);
    CHECK((rc == BLR_OK || rc == BLR_E_MEMORY) && blr_peak(small) <= 1 << 20,
          "%s: packets encode in 1 MiB or fail (%d)", PK[i], rc);
    low += rc == BLR_E_MEMORY;  blr_release(a.b);
    if (!enc_pk(h, kind, &hd, &au, &a)) {
      rc = dec_pk(small, &a, kind, &hd, &au);
      CHECK((rc == BLR_OK || rc == BLR_E_MEMORY) && blr_peak(small) <= 1 << 20,
            "%s: packets decode in 1 MiB or fail (%d)", PK[i], rc);
      low += rc == BLR_E_MEMORY;  blr_release(a.b);
    }
    free(p.d);  free(p.len);
  }
  CHECK(low > 0, "a 1 MiB budget stops some packet calls");
  for (i = 0; i < N; i++)
    if (!strstr(NAMES[i], ".og") && !strstr(NAMES[i], ".opus") && arc[i].b)
      CHECK(dec_pk(h, &arc[i], 0, NULL, NULL) == BLR_E_REFUSED,
            "%s: no packet archive", NAMES[i]);
  blr_free(h);  blr_free(small);  blr_free(ver);
}

int main(void) {
  const char * data = getenv("BLR_TEST_DATA"), * bin = getenv("BLR");
  size_t i;
  if (!data || !*data) {
    fprintf(stderr, "t_api: BLR_TEST_DATA must be set\n");
    return 1;
  }
#if !defined(_WIN32) && !defined(HAVE_SYSTEM)
  bin = NULL;
#endif
  t_cold(data);
  t_single(data, bin && *bin ? bin : NULL);
  t_threads();
  t_callbacks();
  t_errors();
  t_verify();
  t_caps();
  t_meta();
  t_stored(data, bin && *bin ? bin : NULL);
  t_packets(bin && *bin ? bin : NULL);
  for (i = 0; i < N; i++) { free(in[i].b);  blr_release(arc[i].b); }
  printf("t_api: %d checks, %d failed\n", checks, fails);
  return fails != 0;
}

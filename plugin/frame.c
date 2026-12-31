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
#define BLR_ALLOW_FREE 1
#include "frame.h"
#include "balrogg.h"
#include "thr.h"
#include "sys/common.h"
#include "sys/op.h"
#include "sys/crc.h"
#include "fmt/ogg.h"
#include "fmt/mkv.h"
#include "fmt/wem.h"
#include "mod/mod.h"
#include "dispatch.h"

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#if defined(_WIN32)
#include <windows.h>
#else
#include <unistd.h>
#endif
#if defined(__GLIBC__)
#include <malloc.h>
#define BIG_MAPPED() mallopt(M_MMAP_THRESHOLD, 1 << 20)
#else
#define BIG_MAPPED() ((void) 0)
#endif

#define RAWMAX ((size_t) 1 << 20)
#define CANDMAX ((size_t) 256 << 20)
#define CANDMIN ((size_t) 512)
#define LOOK 1084
#define FLIGHT ((size_t) 512 << 20)
#define ARCMAX ((uint64_t) CANDMAX + (CANDMAX >> 3) + (1 << 20))
#define MIB ((size_t) 1 << 20)
#define JOBMAX (sizeof (size_t) < 8 ? (size_t) 768 << 20 : (size_t) 1 << 30)
#define NEEDMAX ((uint64_t) 1 << 40)

enum { T_END = 0, T_RAW = 1, T_CODED = 2 };
enum { K_NONE, K_OGG, K_MP3, K_MOD, K_IT, K_S3M, K_XM, K_MKV, K_VORBIS, K_OPUS,
       K_SPEEX, K_WEM, K_N };

typedef struct {
  mkv_track t;
  mkv_pkt * pk;  size_t np;
  uint64_t start;
} mkvjob;

typedef struct item {
  struct item * next, * qnext;
  unsigned char * in;  size_t n;
  unsigned char * out;  size_t outn;
  uint64_t orig;
  size_t held;
  size_t need;
  int job, done, err, coded, lossy;
  int kind;
  mkvjob * mk;
  char msg[160];
} item;

struct blrf {
  int enc, err, level, nthr;
  size_t budget, jobmax, candmax, flightcap, resv, wcap, fixed;
  int running, excl;
  size_t seen[K_N], pseen[K_N];
  unsigned long again;
  blrf_write_fn wr;  void * wctx;
  char msg[256];
  uint64_t tin, tout;
  u32 crc;
  unsigned long ncoded, nraw;
  item * head, * tail, * qhead, * qtail;
  size_t flight;  int nflight;
  int stop;
  thr_mutex mu;  thr_cond cv;
  thr_t thr[64];  int nlive;
  unsigned char * b;  size_t cap, len;
  uint64_t base, pos, raw;
  int eof, started;
  int wkind;  uint64_t wstart, wat, wend;  u32 wkey;  int wopen;
  u32 wser[16];
  int st;  unsigned char hdr[5];  int nhdr;
  uint64_t v[3];  int nv, vshift, vcount;
  uint64_t left;  item * cur;
  unsigned char crcb[4];  int ncrc;
  int tag;
  mkv_walk mw;  int mkv, mkend;  uint64_t mks;
  int okind;
};

static const unsigned char ANC[256] = {
  [0x1A] = 1, ['!'] = 4, ['.'] = 4, ['0'] = 6, ['1'] = 6, ['2'] = 6,
  ['3'] = 6, ['4'] = 6, ['5'] = 6, ['6'] = 6, ['7'] = 6, ['8'] = 6, ['9'] = 6,
  ['A'] = 4, ['C'] = 2, ['D'] = 4, ['E'] = 1, ['F'] = 2, ['H'] = 4, ['I'] = 1,
  ['L'] = 2, ['M'] = 2, ['N'] = 6, ['O'] = 3, ['R'] = 1, ['S'] = 4, ['T'] = 6,
  [0xFF] = 1
};

void blrf_options_default(blrf_options * o) {
  o->level = 8;  o->threads = 1;  o->memory_mib = 0;  o->reserve_kib = 0;
}

static uint64_t phys_mem(void) {
#if defined(_WIN32)
  MEMORYSTATUS m;
  m.dwLength = sizeof m;
  GlobalMemoryStatus(&m);
  if (m.dwTotalPhys) return (uint64_t) m.dwTotalPhys;
#elif defined(_SC_PHYS_PAGES) && defined(_SC_PAGESIZE)
  long p = sysconf(_SC_PHYS_PAGES), z = sysconf(_SC_PAGESIZE);
  if (p > 0 && z > 0) return (uint64_t) p * (uint64_t) z;
#endif
  return (uint64_t) 4 << 30;
}

static void plan(blrf * f, size_t mib) {
  uint64_t b, lim = sizeof (size_t) < 8 ? (uint64_t) 1 << 30 : (uint64_t) 1 << 40;
  if (mib) {
    b = (uint64_t) (mib < 16 ? 16 : mib) << 20;
    if (b > lim) b = lim;
    f->budget = (size_t) b;
    f->jobmax = f->budget / 4 * 3;
    f->candmax = f->budget / 8 < CANDMAX ? f->budget / 8 : CANDMAX;
  } else {
    uint64_t ph = phys_mem() / 2;
    b = (uint64_t) f->nthr * 192 * MIB;
    if (b < 512 * (uint64_t) MIB) b = 512 * (uint64_t) MIB;
    if (b > ((uint64_t) 8 << 30)) b = (uint64_t) 8 << 30;
    if (b > ph) b = ph;
    if (b < 256 * (uint64_t) MIB) b = 256 * (uint64_t) MIB;
    if (b > lim) b = lim;
    f->budget = (size_t) b;
    f->jobmax = JOBMAX;  f->candmax = CANDMAX;
  }
  f->flightcap = f->budget / 4 < FLIGHT ? f->budget / 4 : FLIGHT;
}

size_t blrf_budget(const blrf * f) { return f ? f->budget : 0; }

static void fail(blrf * f, int e, const char * m) {
  if (f->err) return;
  f->err = e;
  snprintf(f->msg, sizeof f->msg, "%s", m);
}

static u32 rd32l(const unsigned char * p) {
  return (u32) p[0] | (u32) p[1] << 8 | (u32) p[2] << 16 | (u32) p[3] << 24;
}
static u32 rd16l(const unsigned char * p) { return (u32) p[0] | (u32) p[1] << 8; }
static u32 rd32b(const unsigned char * p) {
  return (u32) p[0] << 24 | (u32) p[1] << 16 | (u32) p[2] << 8 | (u32) p[3];
}

static size_t put_var(unsigned char * p, uint64_t v) {
  size_t n = 0;
  while (v >= 128) { p[n++] = (unsigned char) (v | 128);  v >>= 7; }
  p[n++] = (unsigned char) v;
  return n;
}

static size_t var_len(uint64_t v) {
  size_t n = 1;
  while (v >= 128) { v >>= 7;  n++; }
  return n;
}

static void emit(blrf * f, const void * p, size_t n) {
  if (f->err || !n) return;
  if (!f->enc) f->crc = crc32c(f->crc, p, n);
  f->tout += n;
  if (f->wr(f->wctx, p, n)) fail(f, BLRF_EWRITE, "cannot write the output");
}

static void drain(blrf * f, int wait);

static void mkvjob_free(mkvjob * m) {
  if (!m) return;
  free(m->t.hdr);  free(m->pk);  free(m);
}

static void item_free(item * it) {
  free(it->in);  free(it->out);  mkvjob_free(it->mk);  free(it);
}

static void finish(blrf * f, item * it) {
  f->flight -= it->held;
  it->held = it->outn;
  f->flight += it->held;
  it->done = 1;
}

static void drain_all(blrf * f) {
  while (f->head && !f->err) drain(f, 1);
}

static void drain(blrf * f, int wait) {
  for (;;) {
    item * it = f->head;
    if (!it) return;
    if (!it->done) {
      if (!wait || f->err) return;
      thr_wait(&f->cv, &f->mu);
      continue;
    }
    wait = 0;
    f->head = it->next;
    if (!f->head) f->tail = NULL;
    f->flight -= it->held;  f->nflight--;
    if (it->err) {
      if (!f->err) {
        f->err = it->err;
        snprintf(f->msg, sizeof f->msg, "%s", it->msg);
      }
    } else {
      if (it->coded) f->ncoded++;
      else if (f->enc && it->outn && it->out[0] == T_RAW) f->nraw++;
      thr_unlock(&f->mu);
      emit(f, it->out, it->outn);
      thr_lock(&f->mu);
    }
    item_free(it);
  }
}

#define REP_BITS 16
static size_t fresh(const unsigned char * p, size_t n) {
  u32 * tab = calloc((size_t) 1 << REP_BITS, sizeof *tab);
  size_t i = 0, left = n;
  if (!tab || n < 64 || n >= 0xFFFFFFFFu) { free(tab);  return n; }
  while (i + 32 <= n) {
    u32 h = (rd32l(p + i) * 2654435761u ^ rd32l(p + i + 4) * 2246822519u) >>
            (32 - REP_BITS);
    u32 c = tab[h];
    if (c && !memcmp(p + c - 1, p + i, 32)) {
      size_t e = i + 32;
      while (e < n && p[e] == p[e - i + c - 1]) e++;
      left -= e - i;
      for (; i < e; i++) if (!(i & 7) && i + 32 <= n) {
        u32 g = (rd32l(p + i) * 2654435761u ^ rd32l(p + i + 4) * 2246822519u) >>
                (32 - REP_BITS);
        tab[g] = (u32) i + 1;
      }
      continue;
    }
    if (!(i & 7)) tab[h] = (u32) i + 1;
    i++;
  }
  free(tab);
  return left;
}

static size_t model_mib(int kind, int level) {
  int hi = level > 12, mid = level > 8;
  switch (kind) {
  case K_VORBIS: case K_OGG: case K_MKV: case K_WEM: return hi ? 260 : 120;
  case K_OPUS: return hi ? 160 : mid ? 64 : 24;
  case K_MP3: case K_SPEEX: return 24;
  default: return hi ? 160 : 96;
  }
}

static blr * new_handle(blrf * f, size_t cap) {
  blr_options o;
  blr_options_default(&o);
  o.level = f->level;
  o.memory_mib = cap ? (cap >> 20 ? cap >> 20 : 1) : 0;
  return blr_new(&o);
}

static int job_enc(blrf * f, item * it, size_t cap) {
  void * a = NULL;
  size_t an = 0, rawn = 1 + var_len(it->n) + it->n, needk;
  size_t keep = it->lossy ? fresh(it->in, it->n) : it->n;
  blr * h = new_handle(f, cap);
  int rc = !h ? BLR_E_MEMORY
         : it->mk ? blr_encode_piece(h, it->in, it->n, it->mk->start,
                                     &it->mk->t, it->mk->pk, it->mk->np,
                                     &a, &an)
         : blr_encode(h, it->in, it->n, &a, &an);
  size_t peak = h ? blr_peak(h) : 0;
  blr_free(h);
  if (rc == BLR_E_MEMORY && cap < f->jobmax) { blr_release(a);  return 1; }
  needk = (model_mib(it->kind, f->level) * MIB + 3 * it->n + an + 1023) >> 10;
  thr_lock(&f->mu);
  {
    size_t * s = it->mk ? f->pseen : f->seen, v = peak;
    if (it->mk) v = peak > it->n ? peak - it->n : 1;
    if (v > s[it->kind]) s[it->kind] = v;
  }
  thr_unlock(&f->mu);
  if (rc == BLR_OK &&
      1 + var_len(it->n) + var_len(an) + var_len(needk) + an < rawn &&
      an < keep) {
    size_t k = 0;
    it->out = malloc(1 + 3 * 10 + an);
    if (it->out) {
      it->out[k++] = T_CODED;
      k += put_var(it->out + k, it->n);
      k += put_var(it->out + k, an);
      k += put_var(it->out + k, needk);
      memcpy(it->out + k, a, an);
      it->outn = k + an;  it->coded = 1;
    }
  }
  blr_release(a);
  if (!it->out) {
    size_t k = 0;
    it->out = malloc(1 + 10 + it->n);
    if (!it->out) { it->err = BLRF_EMEM;  strcpy(it->msg, "out of memory");  return 0; }
    it->out[k++] = T_RAW;
    k += put_var(it->out + k, it->n);
    memcpy(it->out + k, it->in, it->n);
    it->outn = k + it->n;
  }
  free(it->in);  it->in = NULL;  it->n = 0;
  mkvjob_free(it->mk);  it->mk = NULL;
  return 0;
}

static void job_dec(blrf * f, item * it) {
  void * o = NULL;
  size_t on = 0;
  blr * h = new_handle(f, 0);
  int rc = h ? blr_decode(h, it->in, it->n, &o, &on) : BLR_E_MEMORY;
  if (rc != BLR_OK || on != it->orig) {
    blr_release(o);
    it->err = rc == BLR_E_MEMORY ? BLRF_EMEM : BLRF_EDATA;
    snprintf(it->msg, sizeof it->msg, "cannot decode a record: %s",
             rc ? blr_message(h) : "wrong length");
  } else { it->out = o;  it->outn = on; }
  blr_free(h);
  free(it->in);  it->in = NULL;  it->n = 0;
}

static size_t reserve(blrf * f, const item * it) {
  size_t r, s = it->mk ? f->pseen[it->kind] : 0;
  if (!f->enc) {
    if (f->fixed) return f->fixed;
    s = 2 * (size_t) it->orig + (size_t) it->orig / 8;
    r = it->need > it->n ? it->need - it->n : 0;
    r = MAX(r, s);
    return MIN(r, f->budget);
  }
  if (f->fixed) r = f->fixed;
  else if (s) {
    r = s + it->n;
    r += r / 8;
    if (r < 2 * it->n + it->n / 8) r = 2 * it->n + it->n / 8;
  } else {
    r = f->seen[it->kind] ? f->seen[it->kind] + f->seen[it->kind] / 4
                          : model_mib(it->kind, f->level) * MIB;
    r += 3 * it->n;
  }
  return r < f->jobmax ? r : f->jobmax;
}

static void run_job(blrf * f, item * it) {
  size_t r;
  while (r = reserve(f, it), f->excl ||
         (f->running && f->resv + r + f->flight + f->wcap > f->budget))
    thr_wait(&f->cv, &f->mu);
  f->resv += r;  f->running++;
  thr_unlock(&f->mu);
  if (!f->enc) job_dec(f, it);
  else if (job_enc(f, it, f->nlive > 1 ? r : f->jobmax)) {
    thr_lock(&f->mu);
    f->resv -= r;  f->running--;
    f->excl++;  f->again++;
    while (f->running) thr_wait(&f->cv, &f->mu);
    f->resv += f->jobmax;  f->running++;
    r = f->jobmax;
    thr_unlock(&f->mu);
    job_enc(f, it, f->jobmax);
    thr_lock(&f->mu);
    f->excl--;
    thr_unlock(&f->mu);
  }
  thr_lock(&f->mu);
  f->resv -= r;  f->running--;
  thr_wake(&f->cv);
}

static void worker(void * p) {
  blrf * f = p;
  thr_lock(&f->mu);
  for (;;) {
    item * it;
    while (!f->qhead && !f->stop) thr_wait(&f->cv, &f->mu);
    if (f->stop) break;
    it = f->qhead;  f->qhead = it->qnext;
    if (!f->qhead) f->qtail = NULL;
    run_job(f, it);
    finish(f, it);
    thr_wake(&f->cv);
  }
  thr_unlock(&f->mu);
}

static void submit(blrf * f, item * it) {
  thr_lock(&f->mu);
  drain(f, 0);
  while (!f->err && f->head &&
         (f->flight + it->n > f->flightcap || f->nflight >= 4 * f->nthr + 4))
    drain(f, 1);
  if (f->err) { thr_unlock(&f->mu);  item_free(it);  return; }
  if (f->tail) f->tail->next = it;
  else f->head = it;
  f->tail = it;
  it->held = it->n + it->outn;
  f->flight += it->held;  f->nflight++;
  if (it->job && f->nlive) {
    if (f->qtail) f->qtail->qnext = it;
    else f->qhead = it;
    f->qtail = it;
    thr_wake(&f->cv);
    thr_unlock(&f->mu);
    return;
  }
  if (it->job) {
    run_job(f, it);
    finish(f, it);
  }
  drain(f, 0);
  thr_unlock(&f->mu);
}

static item * new_item(blrf * f) {
  item * it = calloc(1, sizeof *it);
  if (!it) fail(f, BLRF_EMEM, "out of memory");
  return it;
}

blrf * blrf_new(int enc, const blrf_options * o, blrf_write_fn wr, void * ctx) {
  blrf_options d;
  blrf * f;
  int i;
  if (!o) { blrf_options_default(&d);  o = &d; }
  if (!wr || o->level < 1 || o->level > 20) return NULL;
  blr_init();
  BIG_MAPPED();
  if (!(f = calloc(1, sizeof *f))) return NULL;
  f->enc = enc;  f->level = o->level;
  f->wr = wr;  f->wctx = ctx;
  f->nthr = o->threads < 1 ? 1 : o->threads > 64 ? 64 : o->threads;
  if (!THR_ON) f->nthr = 1;
  plan(f, o->memory_mib);
  f->fixed = o->reserve_kib > f->budget >> 10 ? f->budget : o->reserve_kib << 10;
  thr_mutex_init(&f->mu);  thr_cond_init(&f->cv);
  if (f->nthr > 1)
    for (i = 0; i < f->nthr; i++)
      if (thr_create(&f->thr[f->nlive], worker, f)) f->nlive++;
  return f;
}

void blrf_free(blrf * f) {
  int i;
  if (!f) return;
  thr_lock(&f->mu);
  f->stop = 1;
  thr_wake(&f->cv);
  thr_unlock(&f->mu);
  for (i = 0; i < f->nlive; i++) thr_join(f->thr[i]);
  while (f->head) { item * it = f->head;  f->head = it->next;  item_free(it); }
  if (f->cur) item_free(f->cur);
  if (f->mkv) mkv_walk_free(&f->mw);
  thr_cond_free(&f->cv);  thr_mutex_free(&f->mu);
  free(f->b);  free(f);
}

const char * blrf_message(const blrf * f) { return f ? f->msg : ""; }

void blrf_stats(const blrf * f, uint64_t * in, uint64_t * out,
              unsigned long * coded, unsigned long * raw) {
  if (in) *in = f->tin;
  if (out) *out = f->tout;
  if (coded) *coded = f->ncoded;
  if (raw) *raw = f->nraw;
}

unsigned long blrf_again(const blrf * f) { return f ? f->again : 0; }


enum { P_NO, P_YES, P_NEED, P_MKV };

static int page_at(const unsigned char * p, size_t avail, size_t * size) {
  size_t n, i, body = 0;
  if (avail < 27) return -1;
  if (memcmp(p, "OggS", 4) || p[4] || (p[5] & ~7)) return 0;
  n = 27 + (size_t) p[26];
  if (avail < n) return -1;
  for (i = 27; i < n; i++) body += p[i];
  if (avail < n + body) return -1;
  if (ogg_crc_page(p, n + body) != rd32l(p + 22)) return 0;
  *size = n + body;
  return 1;
}

static size_t mpa_frame(u32 h, u32 * key) {
  static const u16 BR[2][16] = {
    { 0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160, 0 },
    { 0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0 }
  };
  static const u32 SR[3] = { 44100, 48000, 32000 };
  u32 ver = h >> 19 & 3, br = h >> 12 & 15, sr = h >> 10 & 3, rate;
  if ((h & 0xFFE00000u) != 0xFFE00000u || ver == 1 || (h >> 17 & 3) != 1 ||
      !br || br == 15 || sr == 3 || (h & 3) == 2) return 0;
  rate = SR[sr] >> (ver == 3 ? 0 : ver == 2 ? 1 : 2);
  *key = h & 0xFFFE0C00u;
  return (size_t) (ver == 3 ? 144000 : 72000) * BR[ver == 3][br] / rate +
         (h >> 9 & 1);
}

static int mpa_run(const unsigned char * p, size_t avail, u32 key, int want,
                   size_t * end) {
  size_t at = 0;
  int n = 0;
  while (n < want) {
    u32 k = 0;
    size_t len;
    if (at + 4 > avail) return -1;
    len = mpa_frame(rd32b(p + at), &k);
    if (!len || (key && k != key)) break;
    key = k;  at += len;  n++;
  }
  *end = at;
  return n;
}

static int id3_tag(const unsigned char * p, size_t avail, size_t * size) {
  if (avail < 10) return -1;
  if (memcmp(p, "ID3", 3) || p[3] < 2 || p[3] > 4 || p[4] == 0xFF ||
      ((p[6] | p[7] | p[8] | p[9]) & 0x80)) return 0;
  *size = 10 + ((size_t) p[6] << 21 | (size_t) p[7] << 14 |
                (size_t) p[8] << 7 | p[9]) + (p[5] & 0x10 ? 10 : 0);
  return 1;
}

static int64_t it_size(const unsigned char * p, size_t avail) {
  size_t on, inn, sn, pn, tab, i, end;
  if (avail < 0xC0) return -1;
  on = rd16l(p + 0x20);  inn = rd16l(p + 0x22);
  sn = rd16l(p + 0x24);  pn = rd16l(p + 0x26);
  if (on > 256 || inn > 99 || sn > 4000 || pn > 256) return 0;
  tab = 0xC0 + on + 4 * (inn + sn + pn);
  if (avail < tab) return -1;
  end = tab;
  if (p[0x2E] & 1) {
    size_t mo = rd32l(p + 0x38), ml = rd16l(p + 0x36);
    if (mo + ml > end) end = mo + ml;
  }
  for (i = 0; i < inn; i++) {
    size_t o = rd32l(p + 0xC0 + on + 4 * i);
    if (o && o + 554 > end) end = o + 554;
  }
  for (i = 0; i < pn; i++) {
    size_t o = rd32l(p + 0xC0 + on + 4 * (inn + sn + i));
    if (!o) continue;
    if (o > CANDMAX) return 0;
    if (avail < o + 8) return -1;
    if (o + 8 + rd16l(p + o) > end) end = o + 8 + rd16l(p + o);
  }
  for (i = 0; i < sn; i++) {
    size_t o = rd32l(p + 0xC0 + on + 4 * (inn + i)), len, at;
    const unsigned char * s;
    if (!o) continue;
    if (o > CANDMAX) return 0;
    if (avail < o + 80) return -1;
    s = p + o;
    if (o + 80 > end) end = o + 80;
    if (!(s[18] & 1) || !rd32l(s + 48)) continue;
    len = rd32l(s + 48);  at = rd32l(s + 72);
    if (len > CANDMAX || at > CANDMAX) return 0;
    if (s[18] & 8) {
      size_t per = s[18] & 2 ? 0x4000 : 0x8000, nb, b;
      nb = (len + per - 1) / per * (s[18] & 4 ? 2 : 1);
      for (b = 0; b < nb; b++) {
        if (avail < at + 2) return -1;
        at += 2 + rd16l(p + at);
        if (at > CANDMAX) return 0;
      }
      if (at > end) end = at;
    } else {
      len *= (size_t) (s[18] & 2 ? 2 : 1) * (s[18] & 4 ? 2 : 1);
      if (at + len > end) end = at + len;
    }
  }
  return (int64_t) end;
}

static int64_t s3m_size(const unsigned char * p, size_t avail) {
  size_t on, sn, pn, tab, i, end;
  if (avail < 0x60) return -1;
  on = rd16l(p + 0x20);  sn = rd16l(p + 0x22);  pn = rd16l(p + 0x24);
  if (on > 256 || sn > 256 || pn > 256) return 0;
  tab = 0x60 + on + 2 * (sn + pn) + (p[0x35] == 0xFC ? 32 : 0);
  if (avail < tab) return -1;
  end = tab;
  for (i = 0; i < sn; i++) {
    size_t o = (size_t) rd16l(p + 0x60 + on + 2 * i) << 4, at, len;
    const unsigned char * s;
    if (!o) continue;
    if (avail < o + 0x50) return -1;
    s = p + o;
    if (o + 0x50 > end) end = o + 0x50;
    if (s[0] != 1) continue;
    at = ((size_t) s[0x0D] << 16 | rd16l(s + 0x0E)) << 4;
    len = rd32l(s + 0x10);
    if (len > CANDMAX) return 0;
    len *= (size_t) (s[0x1F] & 4 ? 2 : 1) * (s[0x1F] & 2 ? 2 : 1);
    if (at + len > end) end = at + len;
  }
  for (i = 0; i < pn; i++) {
    size_t o = (size_t) rd16l(p + 0x60 + on + 2 * (sn + i)) << 4;
    if (!o) continue;
    if (avail < o + 2) return -1;
    if (o + rd16l(p + o) > end) end = o + rd16l(p + o);
  }
  return (int64_t) end;
}

static int64_t xm_size(const unsigned char * p, size_t avail) {
  size_t at, np, ni, i, j;
  if (avail < 80) return -1;
  if (p[37] != 0x1A) return 0;
  np = rd16l(p + 70);  ni = rd16l(p + 72);
  if (np > 256 || ni > 128) return 0;
  at = 60 + (size_t) rd32l(p + 60);
  if (at > CANDMAX) return 0;
  for (i = 0; i < np; i++) {
    if (avail < at + 9) return -1;
    at += rd32l(p + at) + rd16l(p + at + 7);
    if (at > CANDMAX) return 0;
  }
  for (i = 0; i < ni; i++) {
    size_t hs, ns, ss, data = 0;
    if (avail < at + 29) return -1;
    hs = rd32l(p + at);  ns = rd16l(p + at + 27);
    if (hs > 4096 || ns > 16) return 0;
    if (!ns) { at += hs;  continue; }
    if (avail < at + 33) return -1;
    ss = rd32l(p + at + 29);
    if (ss > 256) return 0;
    at += hs;
    for (j = 0; j < ns; j++) {
      if (avail < at + 4) return -1;
      data += rd32l(p + at);
      at += ss;
    }
    at += data;
    if (data > CANDMAX || at > CANDMAX) return 0;
  }
  return (int64_t) at;
}

static int64_t mod_size(const unsigned char * p, size_t avail) {
  int ch, i, np = 0;
  size_t end;
  if (avail < 1084) return -1;
  if (!(ch = mod_tag_ch(p + 1080)) || p[950] < 1 || p[950] > 128) return 0;
  for (i = 0; i < 128; i++) {
    if (p[952 + i] > 127) return 0;
    if (p[952 + i] >= np) np = p[952 + i] + 1;
  }
  end = 1084 + (size_t) np * 256 * (size_t) ch;
  for (i = 0; i < 31; i++) end += 2 * (size_t) rd16be(p + 42 + 30 * i);
  return (int64_t) end;
}

static int64_t wem_size(const unsigned char * p, size_t avail) {
  if (!wem_sniff(p, avail)) return 0;
  return (int64_t) (p[3] == 'X' ? rd32b(p + 4) : rd32l(p + 4)) + 8;
}

static int anchor(const unsigned char * p, size_t avail, int eof) {
  if (avail < LOOK && !eof) return -1;
  if (avail >= 4) {
    if (p[0] == 'O' && !memcmp(p, "OggS", 4)) return K_OGG;
    if (p[0] == 'I' && (!memcmp(p, "ID3", 3))) return K_MP3;
    if (p[0] == 0xFF && (p[1] & 0xE6) == 0xE2) return K_MP3;
    if (p[0] == 'I' && !memcmp(p, "IMPM", 4)) return K_IT;
    if (p[0] == 0x1A && p[1] == 0x45 && p[2] == 0xDF && p[3] == 0xA3)
      return K_MKV;
    if (p[0] == 'R' && (!memcmp(p, "RIFF", 4) || !memcmp(p, "RIFX", 4)))
      return K_WEM;
  }
  if (avail >= 17 && p[0] == 'E' && !memcmp(p, "Extended Module: ", 17))
    return K_XM;
  if (avail >= 0x30 && p[0x2C] == 'S' && !memcmp(p + 0x2C, "SCRM", 4) &&
      p[0x1D] == 16) return K_S3M;
  if (avail >= 1084 && mod_tag_ch(p + 1080)) return K_MOD;
  return 0;
}

static u32 ogg_codec(const unsigned char * p, size_t size) {
  size_t at = 27 + (size_t) p[26];
  if (!p[26] || size < at + 8) return 0;
  if (!memcmp(p + at, "\001vorbis", 7)) return 1;
  if (!memcmp(p + at, "OpusHead", 8)) return 2;
  if (!memcmp(p + at, "Speex   ", 8)) return 3;
  return 0;
}

static int walk_ogg(blrf * f, uint64_t * end) {
  for (;;) {
    size_t at = (size_t) (f->wat - f->base), size = 0, i;
    const unsigned char * p = f->b + at;
    int r = page_at(p, f->len - at, &size), k = -1;
    u32 ser;
    if (r < 0 && !f->eof) return P_NEED;
    if (r <= 0) break;
    ser = rd32l(p + 14);
    for (i = 0; i < (size_t) f->wopen; i++) if (f->wser[i] == ser) k = (int) i;
    if (p[5] & 2) {
      if (k >= 0) break;
      if (f->wat > f->wstart && !f->wopen && ogg_codec(p, size) != f->wkey)
        break;
      if (f->wopen == 16) break;
      f->wser[f->wopen++] = ser;  k = f->wopen - 1;
    } else if (k < 0) break;
    if (p[5] & 4) f->wser[k] = f->wser[--f->wopen];
    f->wat += size;
    if (f->wat - f->wstart > f->candmax) {
      if (f->wend == f->wstart) return P_NO;
      f->wat = f->wend;
      break;
    }
    if (!f->wopen) f->wend = f->wat;
  }
  *end = f->wat;
  return P_YES;
}

static int walk_mp3(blrf * f, uint64_t * end) {
  if (f->wat - f->wstart > f->candmax) return P_NO;
  for (;;) {
    size_t at = (size_t) (f->wat - f->base), avail = f->len - at, len, g;
    u32 k = 0;
    if (avail < 4) {
      if (!f->eof) return P_NEED;
      break;
    }
    len = mpa_frame(rd32b(f->b + at), &k);
    if (len && k == f->wkey) {
      if (len > avail) {
        if (!f->eof) return P_NEED;
        len = avail;
      }
      if (f->wat + len - f->wstart > f->candmax) break;
      f->wat += len;
      continue;
    }
    if (avail < 1024 + 4096 && !f->eof) return P_NEED;
    for (g = 1; g < 1024 && g + 4 <= avail; g++) {
      size_t e;
      int r;
      if (f->b[at + g] == 'I' && !memcmp(f->b + at + g, "ID3", 3)) {
        g = 1024;  break;
      }
      if (f->b[at + g] != 0xFF) continue;
      r = mpa_run(f->b + at + g, avail - g, f->wkey, 3, &e);
      if (r < 0 && !f->eof) return P_NEED;
      if (r >= 3) break;
    }
    if (g < 1024 && g + 4 <= avail &&
        f->wat + g - f->wstart <= f->candmax) {
      f->wat += g;  continue;
    }
    break;
  }
  {
    size_t at = (size_t) (f->wat - f->base), avail = f->len - at;
    uint64_t room = f->candmax - (f->wat - f->wstart);
    if (avail < 160 && !f->eof) return P_NEED;
    if (avail >= 32 && !memcmp(f->b + at, "APETAGEX", 8)) {
      uint64_t tl = (uint64_t) rd32l(f->b + at + 12) + 32;
      if (tl <= room && tl + 128 > avail && !f->eof) return P_NEED;
      if (tl <= avail && tl <= room) {
        f->wat += tl;  at += (size_t) tl;  avail -= (size_t) tl;  room -= tl;
      }
    }
    if (avail >= 128 && room >= 128 && !memcmp(f->b + at, "TAG", 3))
      f->wat += 128;
  }
  *end = f->wat;
  return P_YES;
}

#define MKV_FIND (2 * MKV_PIECE)

static int mkv_go(blrf * f, uint64_t stop, uint64_t lim) {
  uint64_t from = f->base > f->mks ? f->base : f->mks, rel = from - f->mks;
  size_t at = (size_t) (from - f->base), n = f->len - at;
  int eof = f->eof, r;
  if (rel + n > lim) { n = lim > rel ? (size_t) (lim - rel) : 0;  eof = 0; }
  r = mkv_walk_step(&f->mw, f->b + at, rel, n, eof, stop);
  if (f->mw.oom) fail(f, BLRF_EMEM, "out of memory");
  return r;
}

static void mkv_stop(blrf * f) {
  mkv_walk_free(&f->mw);
  f->mkv = 0;
}

static int mkv_find(blrf * f) {
  int r = mkv_go(f, 0, MKV_FIND);
  if (r == MKV_W_NEED && f->mw.need_at + f->mw.need_n <= MKV_FIND)
    return P_NEED;
  if (f->err || r == MKV_W_NEED || r == MKV_W_BAD || !f->mw.ready) {
    mkv_stop(f);
    return P_NO;
  }
  f->mkv = 2;
  f->mkend = r == MKV_W_END;
  return P_MKV;
}

static int mkv_piece(blrf * f) {
  mkv_walk * w = &f->mw;
  uint64_t ps = f->raw - f->mks, have = f->base + f->len - f->mks, end, c;
  size_t np, i, hn = 0;
  item * it;
  mkvjob * m = NULL;
  int r = f->mkend ? MKV_W_END : mkv_go(f, ps + MKV_PIECE, (uint64_t) -1);
  if (f->err) return 0;
  if (r == MKV_W_NEED) return 0;
  if (r == MKV_W_BAD) w->end = w->pos;
  if (r != MKV_W_MORE) f->mkend = 1;
  end = r == MKV_W_MORE ? (uint64_t) -1 : w->end;
  if (end > have && f->mkend) {
    if (!f->eof) return 0;
    end = have;
  }
  c = mkv_cut(w, ps, end, &np);
  if (c > have) {
    if (!f->eof) return 0;
    c = have;
  }
  if (c <= ps) {
    f->pos = f->raw = f->mks + (end > ps ? ps : end);
    mkv_stop(f);
    return 1;
  }
  for (i = 0; i < (size_t) w->t.nh; i++) hn += w->t.hlen[i];
  if (!(it = new_item(f)) || !(m = calloc(1, sizeof *m)) ||
      !(it->in = malloc((size_t) (c - ps))) ||
      !(m->t.hdr = malloc(hn + 1)) ||
      !(m->pk = malloc((np + 1) * sizeof *m->pk))) {
    if (it) { mkvjob_free(m);  item_free(it); }
    fail(f, BLRF_EMEM, "out of memory");
    return 0;
  }
  {
    u8 * h = m->t.hdr;
    m->t = w->t;  m->t.hdr = h;
    memcpy(h, w->t.hdr, hn);
  }
  memcpy(m->pk, w->pk, np * sizeof *m->pk);
  m->np = np;  m->start = ps;
  memcpy(it->in, f->b + (size_t) (f->mks + ps - f->base), (size_t) (c - ps));
  it->n = (size_t) (c - ps);  it->job = 1;  it->lossy = 1;  it->mk = m;
  it->kind = w->t.codec == MKV_OPUS ? K_OPUS : K_VORBIS;
  mkv_walk_drop(w, np);
  f->pos = f->raw = f->mks + c;
  if (f->mkend && c >= end) mkv_stop(f);
  submit(f, it);
  return 1;
}

static int probe(blrf * f, uint64_t * end, int * kind) {
  size_t at = (size_t) (f->pos - f->base), avail = f->len - at, n;
  const unsigned char * p = f->b + at;
  int k, r;
  int64_t s;
  if (f->mkv == 1) return mkv_find(f);
  if (f->wkind && f->wstart == f->pos) k = f->wkind;
  else {
    f->wkind = 0;
    k = anchor(p, avail, f->eof);
    if (k < 0) return P_NEED;
    if (!k) return P_NO;
  }
  *kind = k;
  switch (k) {
  case K_OGG:
    if (!f->wkind) {
      r = page_at(p, avail, &n);
      if (r < 0) return f->eof ? P_NO : P_NEED;
      if (!r || !(p[5] & 2) || !ogg_codec(p, n)) return P_NO;
      f->wkind = k;  f->wstart = f->wat = f->wend = f->pos;  f->wopen = 0;
      f->wkey = ogg_codec(p, n);
      f->okind = f->wkey == 2 ? K_OPUS : f->wkey == 3 ? K_SPEEX : K_VORBIS;
    }
    r = walk_ogg(f, end);
    if (r != P_NEED) f->wkind = 0;
    return r;
  case K_MP3:
    if (!f->wkind) {
      size_t start = 0, e;
      u32 key = 0;
      r = id3_tag(p, avail, &n);
      if (r < 0) return f->eof ? P_NO : P_NEED;
      if (r) {
        size_t g;
        if (avail < n + 4096 + 4 * 1441 && !f->eof) return P_NEED;
        for (g = n; g < n + 4096 && g + 4 <= avail; g++)
          if (p[g] == 0xFF && mpa_run(p + g, avail - g, 0, 3, &e) >= 3) break;
        if (g >= n + 4096 || g + 4 > avail) return P_NO;
        start = g;
      } else {
        r = mpa_run(p, avail, 0, 6, &e);
        if (r < 0) return f->eof ? P_NO : P_NEED;
        if (r < 6) return P_NO;
      }
      mpa_frame(rd32b(p + start), &key);
      f->wkind = k;  f->wstart = f->pos;  f->wat = f->pos + start;
      f->wkey = key;
    }
    r = walk_mp3(f, end);
    if (r != P_NEED) f->wkind = 0;
    return r;
  case K_MKV:
    if (f->candmax < MKV_FIND) return P_NO;
    mkv_walk_init(&f->mw, 0);
    f->mw.re = realloc;  f->mw.fr = free;
    f->mkv = 1;  f->mkend = 0;  f->mks = f->pos;
    return mkv_find(f);
  case K_IT: s = it_size(p, avail);  break;
  case K_S3M: s = s3m_size(p, avail);  break;
  case K_XM: s = xm_size(p, avail);  break;
  case K_WEM: s = wem_size(p, avail);  break;
  default: s = mod_size(p, avail);  break;
  }
  if (s < 0) {
    if (!f->eof) return P_NEED;
    s = (int64_t) avail;
  }
  if (!s || (uint64_t) s > f->candmax) return P_NO;
  if ((uint64_t) s > avail) {
    if (!f->eof) return P_NEED;
    s = (int64_t) avail;
  }
  *end = f->pos + (uint64_t) s;
  return P_YES;
}

static void raw_item(blrf * f, uint64_t from, size_t n) {
  item * it;
  size_t k = 0;
  if (!n || f->err || !(it = new_item(f))) return;
  it->out = malloc(1 + 10 + n);
  if (!it->out) { free(it);  fail(f, BLRF_EMEM, "out of memory");  return; }
  it->out[k++] = T_RAW;
  k += put_var(it->out + k, n);
  memcpy(it->out + k, f->b + (size_t) (from - f->base), n);
  it->outn = k + n;  it->done = 1;
  submit(f, it);
}

static void cand_item(blrf * f, uint64_t from, size_t n, int lossy, int kind) {
  item * it;
  if (f->err || !(it = new_item(f))) return;
  if (!(it->in = malloc(n))) {
    free(it);  fail(f, BLRF_EMEM, "out of memory");  return;
  }
  memcpy(it->in, f->b + (size_t) (from - f->base), n);
  it->n = n;  it->job = 1;  it->lossy = lossy;  it->kind = kind;
  submit(f, it);
}

static void skip(blrf * f) {
  const unsigned char * b = f->b;
  size_t at = (size_t) (f->pos - f->base), lim;
  uint64_t rl = f->raw + RAWMAX - f->base;
  if (f->len < LOOK) return;
  lim = f->len - LOOK + 1;
  if (lim > rl) lim = (size_t) rl;
  while (at < lim && !(ANC[b[at]] & 1) &&
         !(b[at + 0x2C] == 'S' && b[at + 0x2D] == 'C') &&
         !((ANC[b[at + 1080]] & 2) && (ANC[b[at + 1083]] & 4)))
    at++;
  f->pos = f->base + at;
}

static void scan(blrf * f) {
  while (!f->err) {
    uint64_t end = f->base + f->len, cend = 0;
    int r, kind = 0;
    if (f->mkv == 2) {
      if (!mkv_piece(f)) return;
      continue;
    }
    if (!f->wkind && !f->mkv) skip(f);
    if (f->pos - f->raw >= RAWMAX) {
      raw_item(f, f->raw, RAWMAX);  f->raw += RAWMAX;
      continue;
    }
    if (f->pos >= end) {
      if (f->eof && f->raw < f->pos) {
        raw_item(f, f->raw, (size_t) (f->pos - f->raw));  f->raw = f->pos;
      }
      return;
    }
    r = probe(f, &cend, &kind);
    if (r == P_NEED) return;
    if (r == P_MKV) {
      if (f->raw < f->pos) raw_item(f, f->raw, (size_t) (f->pos - f->raw));
      f->raw = f->pos;
      continue;
    }
    if (r == P_YES && cend > end) cend = end;
    if (r == P_YES && cend - f->pos >= CANDMIN) {
      if (f->raw < f->pos) raw_item(f, f->raw, (size_t) (f->pos - f->raw));
      cand_item(f, f->pos, (size_t) (cend - f->pos),
                kind == K_OGG || kind == K_MP3 || kind == K_WEM,
                kind == K_OGG ? f->okind : kind);
      f->pos = f->raw = cend;
    } else f->pos++;
  }
}

static int enc_put(blrf * f, const unsigned char * p, size_t n) {
  if (!f->started) {
    static const unsigned char H[5] = { 'B', 'L', 'R', 'F', BLRF_VERSION };
    item * it = new_item(f);
    f->started = 1;
    if (!it || !(it->out = malloc(5))) {
      free(it);  fail(f, BLRF_EMEM, "out of memory");  return f->err;
    }
    memcpy(it->out, H, 5);  it->outn = 5;  it->done = 1;
    submit(f, it);
  }
  f->crc = crc32c(f->crc, p, n);
  f->tin += n;
  while (n && !f->err) {
    size_t keep = (size_t) (f->base + f->len - f->raw), take;
    if (f->raw > f->base) {
      memmove(f->b, f->b + (size_t) (f->raw - f->base), keep);
      f->len = keep;  f->base = f->raw;
    }
    if (f->len == f->cap) {
      size_t nc = f->cap ? f->cap * 2 : (size_t) 4 << 20;
      unsigned char * nb = realloc(f->b, nc);
      if (!nb) { fail(f, BLRF_EMEM, "out of memory");  break; }
      f->b = nb;  f->cap = nc;
      thr_lock(&f->mu);
      f->wcap = nc;
      thr_unlock(&f->mu);
    }
    take = n < f->cap - f->len ? n : f->cap - f->len;
    memcpy(f->b + f->len, p, take);
    f->len += take;  p += take;  n -= take;
    scan(f);
  }
  return f->err;
}

static int enc_end(blrf * f) {
  unsigned char t[1 + 10 + 4];
  size_t k = 0;
  item * it;
  if (!f->started) enc_put(f, NULL, 0);
  f->eof = 1;
  scan(f);
  if (f->err) return f->err;
  t[k++] = T_END;
  k += put_var(t + k, f->tin);
  wr32le(t + k, f->crc);  k += 4;
  if ((it = new_item(f)) && (it->out = malloc(k))) {
    memcpy(it->out, t, k);  it->outn = k;  it->done = 1;
    submit(f, it);
  } else { free(it);  fail(f, BLRF_EMEM, "out of memory"); }
  thr_lock(&f->mu);
  drain_all(f);
  thr_unlock(&f->mu);
  return f->err;
}

enum { S_MAGIC, S_TAG, S_VAR, S_RAW, S_ARC, S_SKIP, S_CRC, S_DONE };

static void dec_ready(blrf * f, const unsigned char * p, size_t n) {
  item * it;
  thr_lock(&f->mu);
  drain(f, 0);
  if (!f->head) {
    thr_unlock(&f->mu);
    emit(f, p, n);
    return;
  }
  thr_unlock(&f->mu);
  if (!(it = new_item(f))) return;
  if (!(it->out = malloc(n))) { free(it);  fail(f, BLRF_EMEM, "out of memory");  return; }
  memcpy(it->out, p, n);  it->outn = n;  it->done = 1;
  submit(f, it);
}

static void dec_record(blrf * f) {
  if (f->tag == T_RAW) {
    if (!f->v[0]) { fail(f, BLRF_EDATA, "empty raw record");  return; }
    f->left = f->v[0];  f->st = S_RAW;
  } else if (f->tag == T_CODED) {
    if (!f->v[0] || f->v[0] > CANDMAX || !f->v[1] || f->v[1] > ARCMAX ||
        f->v[2] > (NEEDMAX >> 10)) {
      fail(f, BLRF_EDATA, "invalid record size");  return;
    }
    if (!(f->cur = new_item(f))) return;
    if (!(f->cur->in = malloc((size_t) f->v[1]))) {
      fail(f, BLRF_EMEM, "out of memory");  return;
    }
    f->cur->orig = f->v[0];  f->cur->job = 1;
    f->cur->need = f->v[2] << 10 > (uint64_t) (size_t) -1 ? (size_t) -1
                 : (size_t) (f->v[2] << 10);
    f->left = f->v[1];  f->st = S_ARC;
  } else if (f->tag == T_END) {
    f->ncrc = 0;  f->st = S_CRC;
  } else {
    f->left = f->v[0];  f->st = f->left ? S_SKIP : S_TAG;
  }
}

static int dec_put(blrf * f, const unsigned char * p, size_t n) {
  while (n && !f->err) {
    switch (f->st) {
    case S_MAGIC:
      f->hdr[f->nhdr++] = *p++;  n--;
      if (f->nhdr == 5) {
        if (memcmp(f->hdr, "BLRF", 4))
          fail(f, BLRF_EDATA, "not a BLR frame stream");
        else if (f->hdr[4] != BLRF_VERSION)
          fail(f, BLRF_EDATA, "unsupported BLR frame version");
        f->st = S_TAG;
      }
      break;
    case S_TAG:
      f->tag = *p++;  n--;
      if (f->tag > T_CODED && f->tag < 0x80) {
        fail(f, BLRF_EDATA, "unsupported record type");  break;
      }
      f->nv = 0;  f->vcount = f->tag == T_CODED ? 3 : 1;
      f->v[0] = f->v[1] = f->v[2] = 0;  f->vshift = 0;  f->st = S_VAR;
      break;
    case S_VAR:
      { unsigned c = *p++;
        n--;
        if (f->vshift > 63 || (f->vshift == 63 && (c & 0x7E))) {
          fail(f, BLRF_EDATA, "invalid number");  break;
        }
        f->v[f->nv] |= (uint64_t) (c & 127) << f->vshift;
        f->vshift += 7;
        if (c & 128) break;
        f->vshift = 0;
        if (++f->nv == f->vcount) dec_record(f); }
      break;
    case S_RAW:
      { size_t k = f->left < n ? (size_t) f->left : n;
        dec_ready(f, p, k);
        p += k;  n -= k;  f->left -= k;
        if (!f->left) f->st = S_TAG; }
      break;
    case S_ARC:
      { size_t k = f->left < n ? (size_t) f->left : n;
        item * it = f->cur;
        memcpy(it->in + it->n, p, k);
        it->n += k;  p += k;  n -= k;  f->left -= k;
        if (!f->left) { f->cur = NULL;  f->st = S_TAG;  submit(f, it); } }
      break;
    case S_SKIP:
      { size_t k = f->left < n ? (size_t) f->left : n;
        p += k;  n -= k;  f->left -= k;
        if (!f->left) f->st = S_TAG; }
      break;
    case S_CRC:
      f->crcb[f->ncrc++] = *p++;  n--;
      if (f->ncrc == 4) f->st = S_DONE;
      break;
    case S_DONE:
      fail(f, BLRF_EDATA, "data after the end record");
      break;
    }
  }
  return f->err;
}

static int dec_end(blrf * f) {
  if (!f->err && f->st != S_DONE)
    fail(f, BLRF_EDATA, "truncated stream");
  thr_lock(&f->mu);
  drain_all(f);
  thr_unlock(&f->mu);
  if (!f->err && (f->tout != f->v[0] || f->crc != rd32l(f->crcb)))
    fail(f, BLRF_EDATA, "length or CRC-32C mismatch");
  return f->err;
}

int blrf_put(blrf * f, const void * p, size_t n) {
  if (!f) return BLRF_EUSAGE;
  if (f->err) return f->err;
  return f->enc ? enc_put(f, p, n) : dec_put(f, p, n);
}

int blrf_end(blrf * f) {
  if (!f) return BLRF_EUSAGE;
  if (f->err) return f->err;
  return f->enc ? enc_end(f) : dec_end(f);
}

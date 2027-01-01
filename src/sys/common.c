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

#define BLR_ALLOW_FREE 1
#include "sys/common.h"
#include "sys/file.h"
#include "sys/op.h"

#include <errno.h>
#include <stdarg.h>
#include <time.h>
#if !defined(BLR_WIN32) && !defined(BLR_DOS)
#include <sys/types.h>
#endif
#ifdef BLR_WIN32
#include "sys/win32.h"
#elif defined(HAVE_SYS_TIME_H)
#include <sys/time.h>
#endif

int blr_progress_enabled, blr_progress_eta;
static BLR_TLS const char * progress_path, * progress_phase;
static BLR_TLS sz progress_total, progress_done;
static BLR_TLS int progress_last = -1, progress_live;
static BLR_TLS u32 progress_t0;

u32 blr_msec(void) {
#if defined(BLR_WIN32)
  return (u32) GetTickCount();
#elif defined(HAVE_CLOCK_GETTIME) && defined(CLOCK_MONOTONIC)
  struct timespec t;
  if (clock_gettime(CLOCK_MONOTONIC, &t)) return 0;
  return (u32) t.tv_sec * 1000u + (u32) (t.tv_nsec / 1000000);
#elif defined(HAVE_GETTIMEOFDAY) && defined(HAVE_SYS_TIME_H)
  struct timeval t;
  if (gettimeofday(&t, NULL)) return 0;
  return (u32) t.tv_sec * 1000u + (u32) (t.tv_usec / 1000);
#else
  return (u32) ((uint64_t) clock() * 1000 / CLOCKS_PER_SEC);
#endif
}

char * blr_hms(char * b, sz n, uint64_t ms) {
  uint64_t s = ms / 1000;
  if (s < 60)
    snprintf(b, n, "%u.%u s", (unsigned) s, (unsigned) (ms % 1000 / 100));
  else if (s < 3600)
    snprintf(b, n, "%u:%02u", (unsigned) (s / 60), (unsigned) (s % 60));
  else
    snprintf(b, n, "%llu:%02u:%02u", (unsigned long long) (s / 3600),
             (unsigned) (s / 60 % 60), (unsigned) (s % 60));
  return b;
}

static void progress_left(char * b, sz n, int percent) {
  uint64_t ms = (u32) (blr_msec() - progress_t0), r, d, s;
  *b = 0;
  if (!blr_progress_eta || percent < 1 || percent > 99 || !progress_done ||
      progress_done >= progress_total || ms < 1000)
    return;
  r = progress_total - progress_done;  d = progress_done;
  while (r >> 31) { r >>= 1;  d >>= 1; }
  if (!d) return;
  s = (ms * r / d + 999) / 1000;
  if (s < 3600)
    snprintf(b, n, " %u:%02u left", (unsigned) (s / 60), (unsigned) (s % 60));
  else
    snprintf(b, n, " %llu:%02u:%02u left", (unsigned long long) (s / 3600),
             (unsigned) (s / 60 % 60), (unsigned) (s % 60));
}

static void progress_draw(int percent) {
  char bar[21], left[48];
  int i;
  if (!blr_progress_enabled || !progress_live || percent == progress_last)
    return;
  if (blr_progress_enabled == 2 && percent < 100 &&
      percent / 5 == progress_last / 5 && progress_last >= 0) return;
  Fi(20, bar[i] = i < percent / 5 ? '#' : '-');
  bar[20] = 0;
  progress_left(left, sizeof left, percent);
  fprintf(stderr, "%sbalrogg: %s: %s [%s] %3d%%%-*s%s",
          blr_progress_enabled == 1 ? "\r" : "", progress_path, progress_phase,
          bar, percent, blr_progress_eta && blr_progress_enabled == 1 ? 16 : 0,
          left,
          blr_progress_enabled == 2 || percent == 100 ? "\n" : "");
  fflush(stderr);
  progress_last = percent;
}

void blr_progress_cancel(void) {
  if (progress_live && blr_progress_enabled == 1) fputc('\n', stderr);
  progress_live = 0;
}

void blr_progress_begin(const char * path, const char * phase, sz total) {
  blr_progress_cancel();
  if (!blr_progress_enabled) return;
  progress_path = path;  progress_phase = phase;  progress_total = total;
  progress_last = -1;  progress_live = 1;  progress_done = 0;
  progress_t0 = blr_msec();
  progress_draw(0);
}

void blr_progress_update(sz done) {
  int percent;
  if (!blr_progress_enabled || !progress_live) return;
  progress_done = done;
  percent = !progress_total || done >= progress_total ? 99
          : (int) (progress_total <= (sz) -1 / 100
                     ? done * 100 / progress_total
                     : done / (progress_total / 100));
  if (percent > 99) percent = 99;
  progress_draw(percent);
}

void blr_progress_end(void) {
  progress_draw(100);
  progress_live = 0;
}

static void message(const char * fmt, va_list ap) BLR_PRINTF(1, 0);

static void message(const char * fmt, va_list ap) {
  char b[BLR_MSGLEN];
  blr_progress_cancel();
  vsnprintf(b, sizeof b, fmt, ap);
  fprintf(stderr, "balrogg: %s\n", b);
}

static NORETURN void die(int code) {
  bf_doomed_remove();
  exit(code);
}

static NORETURN void fail(int code, const char * fmt, va_list ap)
  BLR_PRINTF(2, 0);

static NORETURN void fail(int code, const char * fmt, va_list ap) {
  blr_op * o = blr_cur_op;
  char b[BLR_MSGLEN];
  if (!o->jb) { message(fmt, ap);  die(code); }
  vsnprintf(b, sizeof b, fmt, ap);
  if (!o->code) {
    o->code = code;
    if (!o->msg[0]) strcpy(o->msg, b);
  }
  if (o->say) o->say(o->sayc, b);
  BLR_LONGJMP(*o->jb);
}

NORETURN void blr_fatal(const char * fmt, ...) {
  va_list ap;
  va_start(ap, fmt);  fail(BLR_EXIT_REFUSED, fmt, ap);
}

NORETURN void blr_fatal_code(int code, const char * fmt, ...) {
  va_list ap;
  va_start(ap, fmt);  fail(code, fmt, ap);
}

void blr_fatal_unless(int cond, const char * fmt, ...) {
  va_list ap;
  if (cond) return;
  va_start(ap, fmt);  fail(BLR_EXIT_REFUSED, fmt, ap);
}

int blr_memcap_parse(const char * e, sz * cap) {
  unsigned long mb = BLR_MEMCAP_MB;
  sz lim = SIZE_MAX >> 20;
  if (e && *e) {
    char * end;
    errno = 0;
    mb = strtoul(e, &end, 10);
    if (*e < '0' || *e > '9' || errno || end == e || *end) return 0;
  }
  *cap = mb > lim ? 0 : (sz) mb << 20;
  return 1;
}

void blr_memcap(void) {
  const char * e = getenv("BLR_MEMCAP");
  sz cap;
  if (!blr_memcap_parse(e, &cap))
    FATAL_CODE(BLR_EXIT_USAGE, "invalid BLR_MEMCAP value '%s'", e);
  blr_op0.cap = cap;
}

struct blr_xh { blr_xh * prev, * next;  sz n, pad; };
#define XH ((sz) sizeof (blr_xh))

static void * xh_new(sz n, int zero) {
  blr_op * o = blr_cur_op;
  blr_xh * h;
  if (n > SIZE_MAX - XH) blr_oom(n);
  blr_charge(n + XH);
  h = zero ? calloc(1, n + XH) : malloc(n + XH);
  if (UNLIKELY(h == NULL)) { blr_refund(n + XH);  blr_oom(n); }
  h->n = n;  h->prev = NULL;  h->next = o->heap;
  if (o->heap) o->heap->prev = h;
  o->heap = h;
  return h + 1;
}

static void xh_unlink(blr_op * o, blr_xh * h) {
  if (h->prev) h->prev->next = h->next;
  else o->heap = h->next;
  if (h->next) h->next->prev = h->prev;
}

static void xh_free(void * p) {
  blr_op * o = blr_cur_op;
  blr_xh * h = (blr_xh *) p - 1;
  xh_unlink(o, h);
  blr_refund(h->n + XH);
  free(h);
}

static void * xh_resize(void * p, sz n) {
  blr_op * o = blr_cur_op;
  blr_xh * h = (blr_xh *) p - 1, * q;
  sz was = h->n;
  if (n > SIZE_MAX - XH) blr_oom(n);
  if (n > was) blr_charge(n - was);
  q = realloc(h, n + XH);
  if (UNLIKELY(q == NULL)) {
    if (n > was) blr_refund(n - was);
    blr_oom(n);
  }
  if (n < was) blr_refund(was - n);
  q->n = n;
  if (q->prev) q->prev->next = q;
  else o->heap = q;
  if (q->next) q->next->prev = q;
  return q + 1;
}

void xheap_release(blr_op * o);
void xheap_release(blr_op * o) {
  while (o->heap) {
    blr_xh * h = o->heap;
    o->heap = h->next;  free(h);
  }
}

#define X_RGMIN ((sz) 1 << 10)
#define X_RGGROW ((sz) 256 << 10)
#define X_RG(n) ((n) >= X_RGMIN && (n) <= RG_MAX && !blr_no_mmap)

void * xmalloc(sz n) {
  void * p = X_RG(n) ? rg_take(n, 0) : NULL;
  return p ? p : xh_new(n, 0);
}

void * xcalloc(sz n, sz size) {
  void * p;
  if (size && n > SIZE_MAX / size) blr_oom(SIZE_MAX);
  p = X_RG(n * size) ? rg_take(n * size, 1) : NULL;
  return p ? p : xh_new(n * size, 1);
}

void * xrealloc(void * p, sz n) {
  void * q;
  if (!p) return xmalloc(n);
  if (rg_owns(p)) {
    sz have = rg_size(p);
    if (rg_grow(p, n)) return p;
    q = n > X_RGGROW ? xh_new(n, 0) : xmalloc(n);
    memcpy(q, p, MIN(have, n));  rg_give(p);
    return q;
  }
  return xh_resize(p, n);
}

void * xgrow(void * p, sz * cap, sz need, sz size, sz init) {
  sz c = *cap ? *cap : init;
  if (need <= *cap) return p;
  while (c < need) {
    if (c > SIZE_MAX / 2 / size) blr_oom(SIZE_MAX);
    c *= 2;
  }
  *cap = c;
  return xrealloc(p, c * size);
}

void xfree(void * p) {
  if (!p) return;
  if (rg_owns(p)) rg_give(p);
  else xh_free(p);
}

struct ar_chunk { ar_chunk * next; };

#define AR_ALIGN ((sz) 16)
#define AR_CHUNK0 ((sz) 64 << 10)
#define AR_CHUNK1 ((sz) 1 << 20)

void * ar_take(blr_arena * a, sz n) {
  ar_chunk * c;
  u8 * p;
  if (n > SIZE_MAX - 2 * AR_ALIGN) blr_oom(n);
  n = n ? (n + AR_ALIGN - 1) & ~(AR_ALIGN - 1) : AR_ALIGN;
  if (n <= a->left) { p = a->at;  a->at += n;  a->left -= n;  return p; }
  if (!a->cap) a->cap = AR_CHUNK0;
  if (n > a->cap / 4) {
    c = xmalloc(AR_ALIGN + n);
    if (a->head) { c->next = a->head->next;  a->head->next = c; }
    else { c->next = NULL;  a->head = c; }
    return (u8 *) c + AR_ALIGN;
  }
  c = xmalloc(a->cap);
  c->next = a->head;  a->head = c;
  p = (u8 *) c + AR_ALIGN;
  a->at = p + n;  a->left = a->cap - AR_ALIGN - n;
  if (a->cap < AR_CHUNK1) a->cap *= 2;
  return p;
}

void ar_free(blr_arena * a) {
  while (a->head) { ar_chunk * c = a->head;  a->head = c->next;  xfree(c); }
  a->at = NULL;  a->left = a->cap = 0;
}

int blr_same(const void * a, const void * b, sz n) {
  const u8 * p = a, * q = b;
  uint64_t x[4], y[4], d = 0;
  for (; n >= sizeof x; n -= sizeof x, p += sizeof x, q += sizeof x) {
    memcpy(x, p, sizeof x);  memcpy(y, q, sizeof y);
    if ((x[0] ^ y[0]) | (x[1] ^ y[1]) | (x[2] ^ y[2]) | (x[3] ^ y[3])) return 0;
  }
  for (; n; n--) d |= (uint64_t) (*p++ ^ *q++);
  return !d;
}

u8 * slurp(const char * path, sz * len) {
  blr_vfile * v = blr_vfind(path);
  FILE * f;
  sz cap = 1 << 16, n = 0, got;
  u8 * b;
  int bad;
  if (v) {
    b = xmalloc(v->len ? v->len : 1);
    if (v->len) memcpy(b, v->data, v->len);
    *len = v->len;  return b;
  }
  f = blr_fopen(path, "rb");
  if (!f) FATAL_CODE(BLR_EXIT_IO, "cannot open %s", path);
  b = xmalloc(cap);
  for (;;) {
    if (n == cap) {
      sz add = MIN(cap, BLR_IO_CHUNK);
      if (cap > SIZE_MAX - add)
        FATAL_CODE(BLR_EXIT_IO, "%s is too large", path);
      cap += add;  b = xrealloc(b, cap);
    }
    got = fread(b + n, 1, MIN(cap - n, BLR_IO_CHUNK), f);
    if (!got) break;
    n += got;
  }
  bad = ferror(f);
  if (blr_fclose(f)) bad = 1;
  if (bad) FATAL_CODE(BLR_EXIT_IO, "read error on %s", path);
  if (n < cap) b = xrealloc(b, n ? n : 1);
  *len = n;  return b;
}

void spew(const char * path, const u8 * data, sz len) {
  blr_vfile * v = blr_vfind(path);
  FILE * f;
  sz at = 0;
  int bad = 0;
  if (v) {
    u8 * b;
    FATAL_UNLESS(v->out, "cannot create %s", path);
    b = xmalloc(len ? len : 1);
    if (len) memcpy(b, data, len);
    blr_vset(v, b, len);  return;
  }
  f = blr_fopen(path, "wb");
  if (!f) FATAL_CODE(BLR_EXIT_IO, "cannot create %s", path);
  while (at < len) {
    sz n = MIN(len - at, BLR_IO_CHUNK);
    if (fwrite(data + at, 1, n, f) != n) { bad = 1;  break; }
    at += n;
  }
  if (blr_fclose(f)) bad = 1;
  if (bad)
    FATAL_CODE(BLR_EXIT_IO, "write error on %s", path);
}

#if defined(BLR_WIN32)
int blr_fseek(FILE * f, int64_t at, int whence) {
  return _fseeki64(f, at, whence);
}
int64_t blr_ftell(FILE * f) { return _ftelli64(f); }
#elif defined(BLR_DOS)
int blr_fseek(FILE * f, int64_t at, int whence) {
  if (at != (long) at) { errno = EINVAL;  return -1; }
  return fseek(f, (long) at, whence);
}
int64_t blr_ftell(FILE * f) { return ftell(f); }
#else
int blr_fseek(FILE * f, int64_t at, int whence) {
  if (at != (off_t) at) { errno = EINVAL;  return -1; }
  return fseeko(f, (off_t) at, whence);
}
int64_t blr_ftell(FILE * f) { return ftello(f); }
#endif

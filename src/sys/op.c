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

#define BLR_ALLOW_FREE 1
#include "sys/op.h"
#include "sys/map.h"
#include "sys/file.h"
#include "sys/cpu.h"
#include "sys/crc.h"
#include "fmt/ogg.h"
#include "coder/rc.h"
#include "coder/cm.h"
#include "coder/acm.h"
#include "vorbis/vb.h"
#include "vorbis/zc.h"
#include "mod/lstm.h"
#include "mp3/mp3.h"
#include "opus/opus.h"

#include <stdarg.h>
#if defined(BLR_THREADS) && !defined(_WIN32)
#include <pthread.h>
#endif
#ifdef BLR_WIN32
#include "sys/win32.h"
#elif !defined(BLR_NO_MMAP) && defined(HAVE_SYS_MMAN_H) && defined(HAVE_MUNMAP)
#include <sys/mman.h>
#define OP_MUNMAP 1
#endif

blr_op blr_op0;
BLR_TLS blr_op * blr_cur_op = &blr_op0;

void blr_op_init(blr_op * o, sz cap) {
  memset(o, 0, sizeof *o);
  o->cap = cap;  o->no_mmap = blr_op0.no_mmap;
}

static void res_close(const blr_res * r) {
  switch (r->kind) {
  case BR_MAP: case BR_AMAP:
#if defined(BLR_WIN32) && !defined(BLR_NO_MMAP)
    UnmapViewOfFile(r->p);
#elif defined(OP_MUNMAP)
    munmap(r->p, r->n);
#endif
    break;
  case BR_FILE:
#ifdef BLR_WIN32
    CloseHandle((HANDLE) r->p);
#else
    fclose((FILE *) r->p);
#endif
    break;
  case BR_STDIO:
    fclose((FILE *) r->p);
    break;
  }
}

void blr_res_add(int kind, void * p, sz n) {
  blr_op * o = blr_cur_op;
  if (o->nres == o->cres) {
    sz c = o->cres ? 2 * o->cres : 16;
    blr_res * q = c < SIZE_MAX / sizeof *q ? realloc(o->res, c * sizeof *q)
                                           : NULL;
    if (!q) {
      blr_res r;
      r.kind = kind;  r.p = p;  r.n = n;  res_close(&r);
      blr_oom(c * sizeof *q);
    }
    o->res = q;  o->cres = c;
  }
  o->res[o->nres].kind = kind;  o->res[o->nres].p = p;
  o->res[o->nres++].n = n;
}

int blr_res_del(int kind, void * p) {
  blr_op * o = blr_cur_op;
  sz i = o->nres;
  while (i--)
    if (o->res[i].p == p && o->res[i].kind == kind) {
      o->res[i] = o->res[--o->nres];
      return 1;
    }
  return 0;
}

void blr_res_sweep(blr_op * o) {
  while (o->nres) res_close(&o->res[--o->nres]);
}

void blr_charge(sz n) {
  blr_op * o = blr_cur_op;
  if (o->cap && (n > o->cap || o->used > o->cap - n)) blr_oom(n);
  o->used += n;
  if (o->used > o->peak) o->peak = o->used;
}

void blr_refund(sz n) {
  blr_op * o = blr_cur_op;
  o->used = n < o->used ? o->used - n : 0;
}

NORETURN void blr_oom(sz n) {
  blr_op * o = blr_cur_op;
  o->oom = 1;
  if (o->cap)
    FATAL("allocation of %lu bytes exceeds the %lu MiB cap",
          (unsigned long) n, (unsigned long) (o->cap >> 20));
  FATAL("out of memory (%lu bytes)", (unsigned long) n);
}

void * blr_st(int k, sz n, void (* init)(void *)) {
  blr_op * o = blr_cur_op;
  if (!o->st[k]) {
    o->st[k] = xcalloc(1, n);
    if (init) init(o->st[k]);
  }
  return o->st[k];
}

void blr_say(const char * fmt, ...) {
  blr_op * o = blr_cur_op;
  char b[BLR_MSGLEN];
  va_list ap;
  va_start(ap, fmt);  vsnprintf(b, sizeof b, fmt, ap);  va_end(ap);
  if (o != &blr_op0 && !o->msg[0]) strcpy(o->msg, b);
  if (o->say) o->say(o->sayc, b);
  else {
    blr_progress_cancel();
    fprintf(stderr, "balrogg: %s\n", b);
  }
}

blr_vfile * blr_vfind(const char * path) {
  blr_op * o = blr_cur_op;
  int i;
  if (!o->nvf || !path) return NULL;
  for (i = 0; i < o->nvf; i++)
    if (!strcmp(o->vf[i].name, path)) return &o->vf[i];
  return NULL;
}

void blr_vset(blr_vfile * v, u8 * owned, sz n) {
  xfree(v->buf);
  v->buf = owned;  v->data = owned;  v->len = n;
}

FILE * blr_fopen(const char * path, const char * mode) {
  FILE * f = fopen(path, mode);
  if (f) blr_res_add(BR_STDIO, f, 0);
  return f;
}

int blr_fclose(FILE * f) {
  blr_res_del(BR_STDIO, f);
  return fclose(f);
}

void xheap_release(blr_op * o);
void rg_release(blr_op * o);

static void release(blr_op * o, int failed) {
  blr_res_sweep(o);
  if (failed) bf_doom_sweep();
  xheap_release(o);  rg_release(o);
  memset(o->st, 0, sizeof o->st);
  free(o->res);  o->res = NULL;  o->cres = 0;
  o->used = 0;
}

/*  Every table the codecs share is built here, once, before any operation
    runs; nothing in it may raise an error, so a problem is kept for the
    caller instead.  */
static const char * init_error;

static void init_all(void) {
  const char * e = blr_cpu_error();
  crc32c_ready();  (void) crc32c_dispatched();
  ogg_crc_init();  rg_setup();
  rc_adapt_init();  cm_prepare();  acm_prepare();
  vbz_prepare();  vb_gate_init();
  if (!vd_prepare()) init_error = "out of memory for the setup dictionary";
  ml_init();  mp3_tables_init();  opus_tables_init();
  if (e) init_error = e;
}

#if defined(BLR_THREADS) && defined(_WIN32)
static INIT_ONCE init_once = INIT_ONCE_STATIC_INIT;

static BOOL CALLBACK init_cb(PINIT_ONCE once, PVOID p, PVOID * ctx) {
  (void) once;  (void) p;  (void) ctx;
  init_all();
  return TRUE;
}

void blr_init(void) { InitOnceExecuteOnce(&init_once, init_cb, NULL, NULL); }
#elif defined(BLR_THREADS)
static pthread_once_t init_once = PTHREAD_ONCE_INIT;

void blr_init(void) { pthread_once(&init_once, init_all); }
#else
static int init_done;

void blr_init(void) {
  if (init_done) return;
  init_all();  init_done = 1;
}
#endif

const char * blr_init_error(void) { blr_init();  return init_error; }

int blr_op_run(blr_op * o, int (* fn)(void *), void * arg) {
  blr_jmp jb;
  int rc;
  const char * e = blr_init_error();
  if (e) {
    o->code = BLR_EXIT_USAGE;  strcpy(o->msg, e);
    if (o->say) o->say(o->sayc, e);
    return BLR_EXIT_USAGE;
  }
  o->code = 0;  o->msg[0] = 0;  o->oom = 0;
  o->up = blr_cur_op;  o->jb = &jb;  blr_cur_op = o;
  if (!BLR_SETJMP(jb)) rc = fn(arg);
  else rc = o->code ? o->code : BLR_EXIT_INTERNAL;
  o->jb = NULL;
  release(o, rc != 0);
  blr_cur_op = o->up;  o->up = NULL;
  return rc;
}

void blr_op_free(blr_op * o) {
  blr_op * up = blr_cur_op;
  blr_cur_op = o;
  release(o, 0);
  blr_cur_op = up;
}

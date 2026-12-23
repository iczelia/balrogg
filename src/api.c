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

/*  The library's calls: each runs the command's dispatcher in an operation
    of its own, on files that live in memory.  */

#define BLR_ALLOW_FREE 1
#include "balrogg.h"
#include "dispatch.h"
#include "sys/op.h"
#include "sys/file.h"
#include "fmt/arc.h"

#include <stdlib.h>

struct blr {
  blr_options o;
  int code;
  sz peak;
  char msg[BLR_MSGLEN];
};

#define IN_NAME "input"
#define OUT_NAME "output"

void blr_options_default(blr_options * opt) {
  memset(opt, 0, sizeof *opt);
  opt->level = 8;  opt->memory_mib = BLR_MEMCAP_MB;
}

blr * blr_new(const blr_options * opt) {
  blr * h;
  blr_options d;
  if (!opt) { blr_options_default(&d);  opt = &d; }
  if (opt->level < 1 || opt->level > BLR_NLEV ||
      opt->memory_mib > (SIZE_MAX >> 20)) return NULL;
  blr_init();
  if (!(h = calloc(1, sizeof *h))) return NULL;
  h->o = *opt;
  return h;
}

void blr_free(blr * h) { free(h); }

void blr_release(void * p) { free(p); }

const char * blr_message(const blr * h) { return h ? h->msg : ""; }

size_t blr_peak(const blr * h) { return h ? h->peak : 0; }

const char * blr_version(void) { return PACKAGE_VERSION; }

/*  Errors are kept, not printed.  */
static void quiet(void * ctx, const char * msg) { (void) ctx;  (void) msg; }

typedef struct {
  int enc, level;  unsigned flags;
  blr_read_fn rd;  void * rctx;
  blr_write_fn wr;  void * wctx;
  void ** out;  size_t * out_len;
  int wfail;
  const mkv_track * t;  const mkv_pkt * pk;  size_t np;  uint64_t start;
} job;

static int body(void * p) {
  job * j = p;
  blr_op * o = blr_cur_op;
  blr_vfile * in = &o->vf[0], * out = &o->vf[1];
  int rc;
  if (j->rd) {
    sz cap = 1 << 16, n = 0;
    u8 * b = xmalloc(cap);
    for (;;) {
      long got;
      if (n == cap) b = xgrow(b, &cap, n + 1, 1, 1 << 16);
      got = j->rd(j->rctx, b + n, MIN(cap - n, (sz) 1 << 24));
      if (got < 0) FATAL_CODE(BLR_EXIT_IO, "the read callback failed");
      if (!got) break;
      FATAL_UNLESS((sz) got <= MIN(cap - n, (sz) 1 << 24),
                   "the read callback returned too much");
      n += (sz) got;
    }
    in->data = b;  in->len = n;
  }
  rc = j->t ? blr_code_piece(IN_NAME, OUT_NAME, j->level, j->start, j->t,
                             j->pk, j->np)
            : blr_code(j->enc, IN_NAME, OUT_NAME, j->level, j->flags);
  if (rc) return rc;
  if (j->wr) {
    sz at = 0;
    while (at < out->len) {
      sz k = MIN(out->len - at, (sz) 1 << 20);
      if (j->wr(j->wctx, out->data + at, k)) {
        j->wfail = 1;
        FATAL_CODE(BLR_EXIT_IO, "the write callback failed");
      }
      at += k;
    }
    if (!out->len && j->wr(j->wctx, out->data, 0)) {
      j->wfail = 1;
      FATAL_CODE(BLR_EXIT_IO, "the write callback failed");
    }
    return BLR_EXIT_OK;
  }
  *j->out = malloc(out->len ? out->len : 1);
  if (!*j->out) blr_oom(out->len);
  if (out->len) memcpy(*j->out, out->data, out->len);
  *j->out_len = out->len;
  return BLR_EXIT_OK;
}

static int run(blr * h, job * j, const void * in, size_t in_len) {
  blr_op o;
  blr_vfile vf[2];
  int rc;
  if (!h) return BLR_E_USAGE;
  memset(vf, 0, sizeof vf);
  vf[0].name = IN_NAME;  vf[0].data = in;  vf[0].len = in_len;
  vf[1].name = OUT_NAME;  vf[1].out = 1;
  blr_op_init(&o, (sz) h->o.memory_mib << 20);
  o.say = quiet;  o.no_mmap = 0;
  o.vf = vf;  o.nvf = 2;
  j->level = h->o.level;  j->flags = h->o.verify ? BLR_VERIFY : 0;
  rc = blr_op_run(&o, body, j);
  h->peak = o.peak;
  h->code = rc;
  if (rc && o.oom) rc = BLR_E_MEMORY;
  if (rc) {
    memcpy(h->msg, o.msg, sizeof h->msg);
    if (!h->msg[0]) strcpy(h->msg, "failed");
  } else h->msg[0] = 0;
  blr_op_free(&o);
  return rc;
}

static int mem(blr * h, int enc, const void * in, size_t in_len, void ** out,
               size_t * out_len) {
  job j;
  if (!out || !out_len || (!in && in_len)) return BLR_E_USAGE;
  *out = NULL;  *out_len = 0;
  memset(&j, 0, sizeof j);
  j.enc = enc;  j.out = out;  j.out_len = out_len;
  return run(h, &j, in ? in : "", in_len);
}

static int cb(blr * h, int enc, blr_read_fn rd, void * rctx, blr_write_fn wr,
              void * wctx) {
  job j;
  if (!rd || !wr) return BLR_E_USAGE;
  memset(&j, 0, sizeof j);
  j.enc = enc;  j.rd = rd;  j.rctx = rctx;  j.wr = wr;  j.wctx = wctx;
  return run(h, &j, "", 0);
}

int blr_encode(blr * h, const void * in, size_t in_len, void ** out,
               size_t * out_len) {
  return mem(h, 1, in, in_len, out, out_len);
}

int blr_decode(blr * h, const void * in, size_t in_len, void ** out,
               size_t * out_len) {
  return mem(h, 0, in, in_len, out, out_len);
}

int blr_encode_piece(blr * h, const void * in, size_t n, uint64_t start,
                     const mkv_track * t, const mkv_pkt * pk, size_t np,
                     void ** out, size_t * out_len) {
  job j;
  if (!out || !out_len || (!in && n) || !t) return BLR_E_USAGE;
  *out = NULL;  *out_len = 0;
  memset(&j, 0, sizeof j);
  j.enc = 1;  j.out = out;  j.out_len = out_len;
  j.t = t;  j.pk = pk;  j.np = np;  j.start = start;
  return run(h, &j, in ? in : "", n);
}

int blr_encode_cb(blr * h, blr_read_fn rd, void * rctx, blr_write_fn wr,
                  void * wctx) {
  return cb(h, 1, rd, rctx, wr, wctx);
}

int blr_decode_cb(blr * h, blr_read_fn rd, void * rctx, blr_write_fn wr,
                  void * wctx) {
  return cb(h, 0, rd, rctx, wr, wctx);
}

static int detect_body(void * p) {
  int * k = p;
  *k = blr_sniff(IN_NAME);
  return 0;
}

int blr_detect(const void * in, size_t n) {
  blr_op o;
  blr_vfile vf;
  int k = F_UNKNOWN;
  if (!in) return BLR_KIND_UNKNOWN;
  if (arc_is(in, n)) return BLR_KIND_ARCHIVE;
  blr_init();
  memset(&vf, 0, sizeof vf);
  vf.name = IN_NAME;  vf.data = in;  vf.len = n;
  blr_op_init(&o, (sz) 64 << 20);
  o.say = quiet;  o.vf = &vf;  o.nvf = 1;
  if (blr_op_run(&o, detect_body, &k)) k = F_UNKNOWN;
  blr_op_free(&o);
  return k > F_UNKNOWN ? k : BLR_KIND_UNKNOWN;
}

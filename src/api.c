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
#include "balrogg.h"
#include "dispatch.h"
#include "sys/op.h"
#include "sys/file.h"
#include "fmt/arc.h"

#include <stddef.h>
#include <stdlib.h>

struct blr {
  blr_options o;
  int code;
  sz peak;
  fmeta put, got;
  char msg[BLR_MSGLEN];
};

#define IN_NAME "input"
#define OUT_NAME "output"

#define OPT_V1 (offsetof(blr_options, verify) + sizeof (int))

void blr_options_default(blr_options * opt) {
  memset(opt, 0, sizeof *opt);
  opt->size = sizeof *opt;  opt->level = 8;  opt->memory_mib = BLR_MEMCAP_MB;
}

blr * blr_new(const blr_options * opt) {
  blr * h;
  blr_options o;
  blr_options_default(&o);
  if (opt) {
    if (opt->size < OPT_V1) return NULL;
    memcpy(&o, opt, MIN(opt->size, sizeof o));
    o.size = sizeof o;
  }
  if (o.level < 1 || o.level > BLR_NLEV || o.memory_mib > (SIZE_MAX >> 20))
    return NULL;
  blr_init();
  if (!(h = calloc(1, sizeof *h))) return NULL;
  h->o = o;
  return h;
}

int blr_set_meta(blr * h, const blr_meta * m) {
  if (!h) return BLR_E_USAGE;
  memset(&h->put, 0, sizeof h->put);
  if (!m) return BLR_OK;
  if (m->has & ~(unsigned) FM_ALL || m->nsec >= 1000000000u ||
      m->mode > 07777) return BLR_E_USAGE;
  h->put.has = m->has;  h->put.sec = (int64_t) m->sec;  h->put.nsec = m->nsec;
  h->put.mode = m->mode;  h->put.uid = m->uid;  h->put.gid = m->gid;
  return BLR_OK;
}

void blr_get_meta(const blr * h, blr_meta * m) {
  memset(m, 0, sizeof *m);
  if (!h) return;
  m->has = h->got.has;  m->sec = (long long) h->got.sec;  m->nsec = h->got.nsec;
  m->mode = h->got.mode;  m->uid = h->got.uid;  m->gid = h->got.gid;
}

void blr_free(blr * h) { free(h); }

void blr_release(void * p) { free(p); }

const char * blr_message(const blr * h) { return h ? h->msg : ""; }

size_t blr_peak(const blr * h) { return h ? h->peak : 0; }

const char * blr_version(void) { return PACKAGE_VERSION; }

static void quiet(void * ctx, const char * msg) { (void) ctx;  (void) msg; }

typedef struct {
  int kind;
  const void * hdr, * pk;  const size_t * hlen, * plen;  size_t np;
} pkt_in;

typedef struct {
  int * kind;
  void ** hdr, ** pk;  size_t ** hlen, ** plen, * nh, * np;
} pkt_out;

typedef struct {
  int enc, level;  unsigned flags;
  blr_read_fn rd;  void * rctx;
  blr_write_fn wr;  void * wctx;
  void ** out;  size_t * out_len;
  int wfail;
  const mkv_track * t;  const mkv_pkt * pk;  size_t np;  uint64_t start;
  const pkt_in * pi;  const pkt_out * po;
  fmeta got;
} job;

static void * copy(const void * p, sz n) {
  void * q = malloc(n ? n : 1);
  if (!q) blr_oom(n);
  if (n) memcpy(q, p, n);
  return q;
}

#define VORBIS_HEADS 3
#define OPUS_HEADS 1

static sz pkt_heads(int kind) {
  return kind == BLR_KIND_OPUS ? OPUS_HEADS : VORBIS_HEADS;
}

static int pkt_ogg(const pkt_in * q, const u8 ** ogg, sz * n) {
  mkv_track t;
  blr_file * f;
  sz * off, i;
  int ok = 1;
  memset(&t, 0, sizeof t);
  t.codec = q->kind == BLR_KIND_OPUS ? MKV_OPUS : MKV_VORBIS;
  if (!mkv_head_ok(t.codec, q->hdr, q->hlen)) return 0;
  t.nh = (int) pkt_heads(q->kind);  t.hdr = (u8 *) q->hdr;
  Fi((sz) t.nh, t.hlen[i] = q->hlen[i]);
  off = xcalloc(q->np + 1, sizeof *off);
  Fi(q->np, off[i + 1] = off[i] + q->plen[i]);
  f = bf_memory(q->pk, off[q->np]);
  if (*ogg) ok = mkv_ogg_same(&t, f, off, q->plen, q->np, *ogg, *n);
  else *ogg = mkv_ogg(&t, f, off, q->plen, q->np, n);
  bf_close(f);  xfree(off);
  return ok;
}

static void pkt_join(const pkt_in * q, blr_vfile * in) {
  in->data = NULL;
  FATAL_UNLESS(pkt_ogg(q, &in->data, &in->len), "invalid %s headers",
               q->kind == BLR_KIND_OPUS ? "Opus" : "Vorbis");
}

static void pkt_split(const pkt_out * o, const u8 * ogg, sz n) {
  pkt_in q;
  u8 * d;
  sz * len, np, nh, skip, i, hn = 0, at = 0, pn = 0;
  FATAL_UNLESS(mkv_ogg_read(ogg, n, &d, &len, &np), "invalid packet archive");
  q.kind = np && len[0] >= 8 && !memcmp(d, "OpusHead", 8) ? BLR_KIND_OPUS
                                                          : BLR_KIND_VORBIS;
  nh = pkt_heads(q.kind);  skip = nh + (q.kind == BLR_KIND_OPUS);
  FATAL_UNLESS(np >= skip, "invalid packet archive");
  Fi(skip,
    if (i < nh) hn += len[i];
    at += len[i]);
  q.hdr = d;  q.hlen = len;
  q.pk = d + at;  q.plen = len + skip;  q.np = np - skip;
  Fi(q.np, pn += q.plen[i]);
  FATAL_UNLESS(pkt_ogg(&q, &ogg, &n), "invalid packet archive");
  *o->hdr = copy(d, hn);  *o->hlen = copy(len, nh * sizeof *len);
  *o->pk = copy(q.pk, pn);  *o->plen = copy(q.plen, q.np * sizeof *len);
  *o->kind = q.kind;  *o->nh = nh;  *o->np = q.np;
  xfree(d);  xfree(len);
}

static int spool(job * j, const char * t) {
  blr_file * f = bf_open(t, 1);
  u8 * b = xmalloc(BLR_IO_CHUNK);
  for (;;) {
    size_t got = 0;
    if (j->rd(j->rctx, b, BLR_IO_CHUNK, &got))
      FATAL_CODE(BLR_EXIT_IO, "the read callback failed");
    FATAL_UNLESS(got <= BLR_IO_CHUNK,
                 "the read callback returned too many bytes");
    if (!got) break;
    bf_write(f, f->len, b, got);
  }
  xfree(b);  bf_close(f);
  return 1;
}

static void slurp_cb(job * j, blr_vfile * in) {
  sz cap = 1 << 16, n = 0;
  u8 * b = xmalloc(cap);
  for (;;) {
    size_t got = 0;
    if (n == cap) b = xgrow(b, &cap, n + 1, 1, 1 << 16);
    if (j->rd(j->rctx, b + n, MIN(cap - n, (sz) 1 << 24), &got))
      FATAL_CODE(BLR_EXIT_IO, "the read callback failed");
    FATAL_UNLESS(got <= MIN(cap - n, (sz) 1 << 24),
                 "the read callback returned too many bytes");
    if (!got) break;
    n += got;
  }
  in->data = b;  in->len = n;
}

static void put_cb(job * j, const u8 * p, sz n) {
  if (j->wr(j->wctx, p, n)) {
    j->wfail = 1;
    FATAL_CODE(BLR_EXIT_IO, "the write callback failed");
  }
}

static void send_cb(job * j, blr_file * f, const u8 * p, sz n) {
  sz at = 0, k;
  u8 * b = f ? xmalloc(MIN(n, (sz) 1 << 20) + 1) : NULL;
  while (at < n) {
    k = MIN(n - at, (sz) 1 << 20);
    if (f) bf_read(f, at, b, k);
    put_cb(j, f ? b : p + at, k);
    at += k;
  }
  if (!n) put_cb(j, p, 0);
  xfree(b);
}

static int body(void * p) {
  job * j = p;
  blr_op * o = blr_cur_op;
  blr_vfile * in = &o->vf[0], * out = &o->vf[1];
  const char * src = IN_NAME, * dst = OUT_NAME;
  char * ti = NULL, * to = NULL;
  int rc;
  if (j->rd && (ti = bf_temp()) && (to = bf_temp()) && spool(j, ti)) {
    src = ti;  dst = to;
  } else if (j->rd) slurp_cb(j, in);
  if (j->pi) pkt_join(j->pi, in);
  rc = j->t ? blr_code_piece(src, dst, j->level, j->start, j->t, j->pk, j->np)
            : blr_code(j->enc, src, dst, j->level, j->flags);
  if (rc) return rc;
  if (!j->enc) j->got = o->meta;
  if (j->po) { pkt_split(j->po, out->data, out->len);  return BLR_EXIT_OK; }
  if (j->wr && to) {
    blr_file * f = bf_open(to, 0);
    send_cb(j, f, NULL, f->len);
    bf_close(f);
    return BLR_EXIT_OK;
  }
  if (j->wr) { send_cb(j, NULL, out->data, out->len);  return BLR_EXIT_OK; }
  *j->out = copy(out->data, out->len);  *j->out_len = out->len;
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
  o.vf = vf;  o.nvf = 2;  o.meta = h->put;
  j->level = h->o.level;  j->flags = h->o.verify ? BLR_VERIFY : 0;
  memset(&j->got, 0, sizeof j->got);
  rc = blr_op_run(&o, body, j);
  h->got = j->got;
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

#define PKT_MAX (SIZE_MAX / 2)

static int pkt_sum(const size_t * len, size_t n, size_t * sum) {
  size_t i;
  *sum = 0;
  if (n > PKT_MAX / sizeof *len) return 0;
  Fi(n,
    if (len[i] > PKT_MAX - *sum) return 0;
    *sum += len[i]);
  return 1;
}

int blr_encode_packets(blr * h, int kind, const void * headers,
                       const size_t * header_len, size_t nheaders,
                       const void * packets, const size_t * packet_len,
                       size_t npackets, void ** out, size_t * out_len) {
  job j;
  pkt_in q;
  size_t hn, pn;
  if (!out || !out_len) return BLR_E_USAGE;
  *out = NULL;  *out_len = 0;
  if ((kind != BLR_KIND_VORBIS && kind != BLR_KIND_OPUS) ||
      nheaders != pkt_heads(kind) || !headers || !header_len ||
      (!packet_len && npackets) || !pkt_sum(header_len, nheaders, &hn) ||
      !pkt_sum(packet_len, npackets, &pn) || (!packets && pn))
    return BLR_E_USAGE;
  q.kind = kind;  q.hdr = headers;  q.hlen = header_len;
  q.pk = packets ? packets : "";  q.plen = packet_len;  q.np = npackets;
  memset(&j, 0, sizeof j);
  j.enc = 1;  j.out = out;  j.out_len = out_len;  j.pi = &q;
  return run(h, &j, "", 0);
}

static void pkt_none(const pkt_out * o) {
  *o->kind = BLR_KIND_UNKNOWN;  *o->nh = *o->np = 0;
  *o->hdr = *o->pk = NULL;  *o->hlen = *o->plen = NULL;
}

int blr_decode_packets(blr * h, const void * in, size_t in_len, int * kind,
                       void ** headers, size_t ** header_len, size_t * nheaders,
                       void ** packets, size_t ** packet_len,
                       size_t * npackets) {
  job j;
  pkt_out o;
  int rc;
  if (!kind || !headers || !header_len || !nheaders || !packets ||
      !packet_len || !npackets) return BLR_E_USAGE;
  o.kind = kind;  o.hdr = headers;  o.hlen = header_len;  o.nh = nheaders;
  o.pk = packets;  o.plen = packet_len;  o.np = npackets;
  pkt_none(&o);
  if (!in && in_len) return BLR_E_USAGE;
  memset(&j, 0, sizeof j);
  j.po = &o;
  if (!(rc = run(h, &j, in ? in : "", in_len))) return BLR_OK;
  free(*headers);  free(*header_len);  free(*packets);  free(*packet_len);
  pkt_none(&o);
  return rc;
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
  return k == F_BNK ? BLR_KIND_WWISE : k > F_UNKNOWN ? k : BLR_KIND_UNKNOWN;
}

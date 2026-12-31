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

#include "fmt/arc.h"
#include "sys/op.h"

typedef char arc_chunk_ok[ARC_CHUNK == BLR_IO_CHUNK ? 1 : -1];

void arc_sum_set(u32 crc) { blr_cur_op->sum = crc; }

u32 arc_sum_get(void) { return blr_cur_op->sum; }

int arc_is(const u8 * h, sz n) {
  return n > ARC_MAGLEN && !memcmp(h, ARC_MAGIC, ARC_MAGLEN) &&
         h[ARC_MAGLEN] == ARC_VERSION;
}

int arc_kind(const u8 * h, sz n) {
  return n > ARC_AT_KIND && arc_is(h, n) ? h[ARC_AT_KIND] : 0;
}

int arc_is_nest(const u8 * h, sz n) {
  int k = arc_kind(h, n);
  return k == ARC_KMKV || k == ARC_KMKVP || k == ARC_KTHEO || k == ARC_KWEM ||
         k == ARC_KBNK;
}

static sz meta_len(unsigned has) {
  return (has & FM_TIME ? 12 : 0) + (has & FM_MODE ? 4 : 0) +
         (has & FM_OWNER ? 8 : 0);
}

static int meta_get(const u8 * h, fmeta * m) {
  sz at = 0;
  if (m->has & FM_TIME) {
    m->sec = (int64_t) rd64le(h);  m->nsec = rd32le(h + 8);  at = 12;
  }
  if (m->has & FM_MODE) { m->mode = rd32le(h + at);  at += 4; }
  if (m->has & FM_OWNER) { m->uid = rd32le(h + at);  m->gid = rd32le(h + at + 4); }
  return m->nsec < 1000000000u && m->mode <= 07777;
}

int arc_head_get(const u8 * h, sz n, arc_head * r) {
  memset(r, 0, sizeof *r);
  if (n < ARC_MAGLEN || memcmp(h, ARC_MAGIC, ARC_MAGLEN)) return ARC_ENOT;
  if (n == ARC_MAGLEN) return ARC_ETRUNC;
  if (h[ARC_MAGLEN] != ARC_VERSION) return ARC_EVER;
  if (n < ARC_HDRMIN) return ARC_ETRUNC;
  r->kind = h[ARC_AT_KIND];  r->a = h[ARC_AT_A];  r->b = h[ARC_AT_B];
  r->meta.has = h[ARC_AT_META];
  r->size = rd64le(h + ARC_AT_SIZE);  r->crc = rd32le(h + ARC_AT_SUM);
  if (!r->kind || r->kind >= ARC_KN) return ARC_EKIND;
  if (r->meta.has & ~(unsigned) FM_ALL) return ARC_EBAD;
  r->len = ARC_HDRMIN + meta_len(r->meta.has);
  if (n < r->len) return ARC_ETRUNC;
  if (!meta_get(h + ARC_HDRMIN, &r->meta)) return ARC_EBAD;
  if (r->kind == ARC_KSTORE && (r->a || r->b)) return ARC_EBAD;
  if (r->kind == ARC_KOGG && ((r->b & ~ARC_FALL) ||
                              (r->b & ARC_FOPUS && r->b & ARC_FSPEEX)))
    return ARC_EBAD;
  return ARC_OK;
}

int arc_peek(const char * path, arc_head * r) {
  u8 b[ARC_HDRMAX];
  int n = bf_peek(path, b, sizeof b, NULL);
  if (n < 0) { memset(r, 0, sizeof *r);  return ARC_ENOT; }
  return arc_head_get(b, (sz) n, r);
}

static unsigned meta_has(void) {
  return blr_cur_op->nest ? 0 : blr_cur_op->meta.has & FM_ALL;
}

sz arc_head_len(void) { return ARC_HDRMIN + meta_len(meta_has()); }

sz arc_head_put(u8 * h, int kind, int a, int b, uint64_t size, u32 crc) {
  const fmeta * m = &blr_cur_op->meta;
  unsigned has = meta_has();
  sz at = ARC_HDRMIN;
  memcpy(h, ARC_MAGIC, ARC_MAGLEN);
  h[ARC_MAGLEN] = ARC_VERSION;  h[ARC_AT_KIND] = (u8) kind;
  h[ARC_AT_A] = (u8) a;  h[ARC_AT_B] = (u8) b;  h[ARC_AT_META] = (u8) has;
  wr64le(h + ARC_AT_SIZE, size);  wr32le(h + ARC_AT_SUM, crc);
  if (has & FM_TIME) {
    wr64le(h + at, (uint64_t) m->sec);  wr32le(h + at + 8, m->nsec);  at += 12;
  }
  if (has & FM_MODE) { wr32le(h + at, m->mode);  at += 4; }
  if (has & FM_OWNER) { wr32le(h + at, m->uid);  wr32le(h + at + 4, m->gid);  at += 8; }
  return at;
}

void arc_put(const char * out, const u8 * h, sz hn, const u8 * b, sz n) {
  blr_file * o = bf_open(out, 1);
  if (hn) bf_write(o, 0, h, hn);
  if (n) bf_write(o, o->len, b, n);
  bf_close(o);
}

void arc_init(archive * a, int opus, int cfg) {
  a->gaps = a->ext = 0;  a->size = 0;
  a->crc = arc_sum_get();
  a->output = NULL;
  a->speex = 0;  a->opus = opus != 0;  a->cfg = (u8) cfg;  a->n = 0;  a->cap = 4;
  a->s = xmalloc(a->cap * sizeof *a->s);
}

void arc_free(archive * a) {
  sz i;
  Fi(a->n, if (a->s[i].owned) bf_close(a->s[i].file));
  xfree(a->s);  a->s = NULL;  a->n = a->cap = 0;
}

sz arc_size(const archive * a) {
  sz i, n = arc_head_len() + 4;
  Fi(a->n,
    sz len = a->s[i].len, chunks = 1 + (len - 1) / ARC_CHUNK;
    FATAL_UNLESS(len && chunks <= (SIZE_MAX - n) / 8 &&
                 len <= SIZE_MAX - n - 8 * chunks, "archive is too large");
    n += len + 8 * chunks);
  return n;
}

static sz header(const archive * a, u8 * h) {
  return arc_head_put(h, ARC_KOGG, a->cfg,
                      (a->opus ? ARC_FOPUS : 0) | (a->speex ? ARC_FSPEEX : 0) |
                      (a->gaps ? ARC_FGAPS : 0) | (a->ext ? ARC_FEXT : 0),
                      a->size, a->crc);
}

static void arc_slice(archive * a, blr_file * file, sz off, sz len) {
  FATAL_UNLESS(len > 0, "invalid stream length %lu", (unsigned long) len);
  a->s = xgrow(a->s, &a->cap, a->n + 1, sizeof *a->s, 4);
  a->s[a->n].owned = 0;  a->s[a->n].file = file;  a->s[a->n].off = off;  a->s[a->n].len = len;
  a->n++;
}

void arc_begin(archive * a, blr_file * output) {
  u8 h[ARC_HDRMAX];
  sz n;
  arc_size(a);  a->output = output;
  n = header(a, h);
  bf_write(output, output->len, h, n);
}

blr_file * arc_newstream(archive * a) {
  blr_file * f;
  FATAL_UNLESS(a->n < 0xFFFFFFFFUL, "too many archive streams");
  f = bf_stream(a->output, (u32) a->n + 1);
  arc_slice(a, f, 0, 1);  a->s[a->n - 1].owned = 1;
  return f;
}

void arc_finish(archive * a) {
  sz i;
  static const u8 end[4] = { 0, 0, 0, 0 };
  Fi(a->n,
    bf_flush(a->s[i].file);  a->s[i].len = a->s[i].file->len;
    FATAL_UNLESS(a->s[i].len, "empty archive stream"));
  bf_write(a->output, a->output->len, end, sizeof end);
}

static void chunk_read(archive * a, blr_file * file, sz pos) {
  sz i;
  for (;;) {
    u8 h[8];
    u32 id, len;
    sz old;
    FATAL_UNLESS(pos <= file->len && file->len - pos >= 4,
                 "truncated chunk list");
    bf_readmeta(file, pos, h, 4);  pos += 4;
    id = rd32le(h);
    if (!id) break;
    FATAL_UNLESS(id <= file->len / 9 && file->len - pos >= 4,
                 "invalid chunk stream");
    bf_readmeta(file, pos, h + 4, 4);  pos += 4;
    len = rd32le(h + 4);
    FATAL_UNLESS(len && len <= ARC_CHUNK && len <= file->len - pos,
                 "invalid chunk length");
    while (a->n < id) {
      blr_file * f = bf_view(file);
      arc_slice(a, f, 0, 1);  a->s[a->n - 1].owned = 1;
    }
    old = a->s[id - 1].file->len;
    FATAL_UNLESS(old % ARC_CHUNK == 0,
                 "chunk follows a final partial chunk");
    bf_extent_add(a->s[id - 1].file, pos, len);
    a->s[id - 1].len = old + len;
    pos += len;
  }
  FATAL_UNLESS(pos == file->len, "trailing archive bytes");
  Fi(a->n, FATAL_UNLESS(a->s[i].file->len, "missing archive stream"));
}

void arc_read(archive * a, blr_file * file) {
  u8 b[ARC_HDRMAX];
  arc_head h;
  sz n = MIN(file->len, sizeof b);
  bf_read(file, 0, b, n);
  FATAL_UNLESS(!arc_head_get(b, n, &h) && h.kind == ARC_KOGG,
               "not an Ogg archive");
  arc_init(a, h.b & ARC_FOPUS, h.a);
  a->speex = !!(h.b & ARC_FSPEEX);
  a->gaps = !!(h.b & ARC_FGAPS);  a->ext = !!(h.b & ARC_FEXT);
  a->size = h.size;  a->crc = h.crc;
  FATAL_UNLESS((sz) a->size == a->size, "the file is too large for this build");
  chunk_read(a, file, h.len);
}

int arc_store(const char * in, const char * out) {
  blr_file * src = bf_open(in, 0), * dst;
  u8 h[ARC_HDRMAX];
  sz hn = arc_head_put(h, ARC_KSTORE, 0, 0, src->len, arc_sum_get());
  dst = bf_open(out, 1);
  bf_write(dst, 0, h, hn);
  bf_copy(dst, src, 0, src->len);
  bf_close(dst);  bf_close(src);
  return BLR_EXIT_OK;
}

int arc_unstore(const char * in, const char * out) {
  blr_file * src = bf_open(in, 0), * dst;
  u8 b[ARC_HDRMAX];
  arc_head h;
  sz n = MIN(src->len, sizeof b);
  bf_read(src, 0, b, n);
  FATAL_UNLESS(!arc_head_get(b, n, &h) && h.kind == ARC_KSTORE,
               "%s: corrupt stored archive", in);
  FATAL_UNLESS(h.size == src->len - h.len,
               "%s: stored length mismatch: expected %llu bytes, found %lu", in,
               (unsigned long long) h.size, (unsigned long) (src->len - h.len));
  dst = bf_open(out, 1);
  bf_copy(dst, src, h.len, src->len - h.len);
  bf_close(dst);  bf_close(src);
  return BLR_EXIT_OK;
}

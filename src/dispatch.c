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

#include "dispatch.h"
#include "sys/op.h"
#include "sys/file.h"
#include "sys/crc.h"
#include "fmt/arc.h"
#include "fmt/ogg.h"
#include "fmt/oggsec.h"
#include "vorbis/vorbis.h"
#include "opus/opus.h"
#include "speex/speex.h"
#include "mp3/mp3.h"
#include "mp3/l12.h"
#include "mod/mod.h"
#include "it/it.h"
#include "fmt/mkv.h"
#include "flac/flac.h"
#include "theora/theora.h"

static int peek(const char * path, u8 * b, int max) {
  return bf_peek(path, b, (sz) max, NULL);
}

#define BLR_MP3_PEEK (1 << 20)

static int sniff_mp3(const char * path) {
  u8 * b = xmalloc(BLR_MP3_PEEK);
  int n = peek(path, b, BLR_MP3_PEEK), eof = n < BLR_MP3_PEEK, r = F_UNKNOWN;
  if (n > 0 && l12_sniff(b, (sz) n, eof, 0)) r = F_MP2;
  else if (n > 0 && mp3_sniff(b, (sz) n, eof)) r = F_MP3;
  else if (n > 0 && l12_sniff(b, (sz) n, eof, 1)) r = F_MP2;
  xfree(b);
  return r;
}

static sz path_len(const char * path) {
  blr_file * f = bf_open(path, 0);
  sz n = f->len;
  bf_close(f);
  return n;
}

static int sniff_ogg(const char * path) {
  blr_file * f = bf_open(path, 0);
  sz head;
  int k = ogg_probe(f, &head);
  bf_close(f);
  return k == OGG_VORBIS ? F_VORBIS : k == OGG_OPUS ? F_OPUS
       : k == OGG_SPEEX ? F_SPEEX : F_UNKNOWN;
}

int blr_sniff(const char * path) {
  u8 b[512];
  int n = peek(path, b, (int) sizeof b), k;
  if (n < 0) return n;
  if (n >= 4 && rd32be(b) == 0x1A45DFA3u)
    return mkv_sniff(b, (sz) n) ? F_MKV : F_UNKNOWN;
  if (n >= OGG_HDRMIN && !memcmp(b, "OggS", 4))
    return theora_sniff(path) ? F_THEORA
         : flac_kind(b, (sz) n) == FLAC_OGG ? F_FLAC : sniff_ogg(path);
  if (flac_sniff(path)) return F_FLAC;
  k = it_sniff(path);
  if (k) return k == IT_FS3M ? F_S3M : k == IT_FXM ? F_XM : F_IT;
  if (mod_sniff(path)) return F_MOD;
  k = n >= OGG_HDRMIN ? sniff_ogg(path) : F_UNKNOWN;
  return k ? k : sniff_mp3(path);
}

static int arc_stored(const char * path) {
  u8 b[ARC_HDRLEN];
  int n = peek(path, b, (int) sizeof b);
  return n >= (int) ARC_HDRLEN && arc_is_stored(b, (sz) n);
}

static int store_larger(const char * in, const char * out) {
  uint64_t n = 0, m = 0;
  u8 x;
  if (bf_special(out) || bf_special(in)) return BLR_EXIT_OK;
  if (bf_peek(in, &x, 0, &n) < 0) n = 0;
  if (bf_peek(out, &x, 0, &m) < 0) m = 0;
  if (!n || m <= n + ARC_OGGHDR) return BLR_EXIT_OK;
  return arc_store(in, out);
}

int blr_is_opus_archive(const char * path) {
  u8 b[ARC_HDRLEN];
  int n = peek(path, b, (int) sizeof b);
  return n >= (int) ARC_HDRLEN && arc_is(b, (sz) n) &&
         b[ARC_MAGLEN + 1] & ARC_KOPUS;
}

static int check_sum(const char * in, const char * out) {
  u8 h[MAX(ARC_OGGHDR, ARC_MP3HDR + ARC_SUMLEN)];
  u32 want, got;
  int n = peek(in, h, (int) sizeof h), streamed = 0;
  if (n < 0 || !arc_sum_peek(h, (sz) n, &want)) {
    blr_say("%s: the archive header is truncated", in);
    return BLR_EXIT_REFUSED;
  }
  if (!bf_crc_path(out, &got)) {
    if (!bf_crc_output(&got)) {
      blr_say("%s: cannot read the output back", out);
      return BLR_EXIT_IO;
    }
    streamed = 1;
  }
  if (got == want) return BLR_EXIT_OK;
  if (streamed)
    blr_say("%s: checksum mismatch: the data written to %s is wrong",
            in, out);
  else blr_say("%s: checksum mismatch: the archive is damaged", in);
  return BLR_EXIT_REFUSED;
}

static int code_one(int enc, const char * in, const char * out, int level);

int blr_is_mkv_archive(const char * path) {
  u8 b[ARC_HDRLEN];
  int n = peek(path, b, (int) sizeof b);
  return n > 0 && arc_is_mkv(b, (sz) n);
}

static int blr_is_mkv_piece(const char * path) {
  u8 b[ARC_HDRLEN];
  int n = peek(path, b, (int) sizeof b);
  return n > 0 && arc_is_mkv_piece(b, (sz) n);
}

#define MKV_OGG "(Matroska track)"
#define MKV_ARC "(Matroska archive)"
#define MKV_HDR (ARC_MODHDR + ARC_SUMLEN)

typedef struct { blr_vfile * vf;  int nvf; } vsave;

static blr_vfile * vpush(vsave * s, const char * a, const u8 * d, sz n,
                         const char * b) {
  blr_op * o = blr_cur_op;
  blr_vfile * vf = xcalloc((sz) o->nvf + 2, sizeof *vf);
  if (o->nvf) memcpy(vf, o->vf, (sz) o->nvf * sizeof *vf);
  vf[o->nvf].name = a;  vf[o->nvf].data = d;  vf[o->nvf].len = n;
  vf[o->nvf + 1].name = b;  vf[o->nvf + 1].out = 1;
  s->vf = o->vf;  s->nvf = o->nvf;
  o->vf = vf;  o->nvf += 2;
  return vf + s->nvf + 1;
}

static void vpop(vsave * s) {
  blr_op * o = blr_cur_op;
  blr_vfile * vf = o->vf;
  if (s->nvf) memcpy(s->vf, vf, (sz) s->nvf * sizeof *vf);
  o->vf = s->vf;  o->nvf = s->nvf;
  xfree(vf);
}

static void mkv_header(u8 * h, int kind, int codec, uint64_t n, u32 crc) {
  memcpy(h, ARC_MAGIC, ARC_MAGLEN);
  h[ARC_MAGLEN] = ARC_VERSION;  h[ARC_MAGLEN + 1] = (u8) kind;
  h[ARC_MAGLEN + 2] = (u8) codec;  h[ARC_MAGLEN + 3] = 0;
  wr64le(h + ARC_MAGLEN + 4, n);  wr32le(h + ARC_MODHDR, crc);
}

#define MKVP_HDR (MKV_HDR + 17)
#define MKVP_INNER 1
#define MKVP_EXT 2

static int piece_enc(blr_file * f, sz ps, sz pe, uint64_t delta,
                     const mkv_track * t, const mkv_pkt * pk, sz np,
                     int level, blr_file * out) {
  sz at = out->len, i, k = 0, nh, raw, rcn, innern;
  sz * off = xmalloc((np + 4) * sizeof *off), * len = xmalloc((np + 4) * sizeof *len);
  u8 h[MKVP_HDR], * rc, * inner, * ogg;
  u32 crc, sum;
  int hin = np && t->hoff >= delta + ps && t->hend <= delta + pe, flags = 0, r;
  if (hin) {
    sz o = (sz) (t->hoff - delta);
    Fi((sz) t->nh, off[k] = o;  len[k++] = t->hlen[i];  o += t->hlen[i]);
  }
  nh = k;
  Fi(np, off[k] = (sz) (pk[i].off - delta);  len[k++] = pk[i].len);
  memset(h, 0, sizeof h);
  bf_write(out, at, h, MKVP_HDR);
  rc = mkv_skel_enc(f, ps, pe, off, len, k, out, &raw, &crc, &rcn);
  if (rcn) bf_write(out, out->len, rc, rcn);
  xfree(rc);
  if (np) {
    vsave s;
    blr_vfile * v;
    sz oggn;
    ogg = mkv_ogg(t, f, off + nh, len + nh, np, &oggn);
    sum = arc_sum_get();
    v = vpush(&s, MKV_OGG, ogg, oggn, MKV_ARC);
    r = code_one(1, MKV_OGG, MKV_ARC, level);
    inner = v->buf;  innern = v->len;  v->buf = NULL;
    vpop(&s);
    arc_sum_set(sum);
    xfree(ogg);
    if (r) { xfree(inner);  xfree(off);  xfree(len);  return r; }
    if (innern) bf_write(out, out->len, inner, innern);
    xfree(inner);
    flags = MKVP_INNER | (hin ? 0 : MKVP_EXT);
  }
  mkv_header(h, ARC_KMKVP, t->codec, pe - ps, crc);
  h[MKV_HDR] = (u8) flags;
  wr64le(h + MKV_HDR + 1, raw);  wr64le(h + MKV_HDR + 9, rcn);
  bf_write(out, at, h, MKVP_HDR);
  xfree(off);  xfree(len);
  return BLR_EXIT_OK;
}

static int piece_dec(blr_file * f, sz at, sz n, blr_file * out, int level) {
  u8 h[MKVP_HDR], * rc, * data = NULL, * ogg = NULL;
  const u8 ** pd = NULL;
  sz * lens = NULL, * pl = NULL, np = 0, npos = 0, i, k;
  uint64_t len, raw, rcn;
  int codec, flags, r;
  FATAL_UNLESS(n >= MKVP_HDR, "corrupt Matroska archive");
  bf_read(f, at, h, MKVP_HDR);
  codec = h[ARC_MAGLEN + 2];  flags = h[MKV_HDR];
  len = rd64le(h + ARC_MAGLEN + 4);
  raw = rd64le(h + MKV_HDR + 1);  rcn = rd64le(h + MKV_HDR + 9);
  FATAL_UNLESS(arc_is_mkv_piece(h, MKVP_HDR) &&
               (codec == MKV_VORBIS || codec == MKV_OPUS) &&
               !h[ARC_MAGLEN + 3] && !(flags & ~3) &&
               (flags & MKVP_INNER || !(flags & MKVP_EXT)) &&
               raw <= n - MKVP_HDR && rcn <= n - MKVP_HDR - raw &&
               (flags & MKVP_INNER || rcn == n - MKVP_HDR - raw),
               "corrupt Matroska archive");
  rc = xmalloc((sz) rcn + 1);
  bf_read(f, at + MKVP_HDR + (sz) raw, rc, (sz) rcn);
  if (flags & MKVP_INNER) {
    sz innern = n - MKVP_HDR - (sz) raw - (sz) rcn, oggn, nh, skip, o;
    u8 * inner = xmalloc(innern + 1);
    vsave s;
    blr_vfile * v;
    u32 want;
    bf_read(f, at + MKVP_HDR + (sz) raw + (sz) rcn, inner, innern);
    if (!arc_sum_peek(inner, innern, &want) || arc_is_nest(inner, innern)) {
      xfree(inner);  xfree(rc);
      FATAL("corrupt Matroska archive");
    }
    v = vpush(&s, MKV_ARC, inner, innern, MKV_OGG);
    r = code_one(0, MKV_ARC, MKV_OGG, level);
    ogg = v->buf;  oggn = v->len;  v->buf = NULL;
    vpop(&s);
    xfree(inner);
    if (r) { xfree(ogg);  xfree(rc);  return r; }
    if (crc32c(0, ogg, oggn) != want) {
      xfree(ogg);  xfree(rc);
      FATAL("checksum mismatch in the Matroska track");
    }
    if (!mkv_ogg_read(ogg, oggn, &data, &lens, &np)) {
      xfree(ogg);  xfree(rc);
      FATAL("corrupt Matroska track");
    }
    xfree(ogg);
    nh = codec == MKV_OPUS ? 1 : 3;
    skip = codec == MKV_OPUS ? 2 : 3;
    FATAL_UNLESS(np > skip, "corrupt Matroska archive");
    pd = xmalloc(np * sizeof *pd);  pl = xmalloc(np * sizeof *pl);
    for (i = 0, o = 0; i < np; o += lens[i++])
      if (i >= skip || (i < nh && !(flags & MKVP_EXT))) {
        pd[npos] = data + o;  pl[npos++] = lens[i];
      }
  }
  k = out->len;
  mkv_skel_dec(f, at + MKVP_HDR, (sz) raw, rc, (sz) rcn, pd, pl, npos, len, out);
  (void) k;
  xfree(rc);  xfree(data);  xfree(lens);  xfree((void *) pd);  xfree(pl);
  return BLR_EXIT_OK;
}

#define MEM_RAW "(Ogg stream)"
#define MEM_ARC "(Ogg stream archive)"

typedef struct { const u8 * in;  u8 * out;  sz n, cap, len;  int level; } mjob;

static void mem_quiet(void * ctx, const char * msg) { (void) ctx;  (void) msg; }

static int mem_body(void * p) {
  mjob * j = p;
  vsave s;
  blr_vfile * v = vpush(&s, MEM_RAW, j->in, j->n, MEM_ARC);
  int rc = code_one(1, MEM_RAW, MEM_ARC, j->level);
  if (!rc && v->len > j->cap) rc = BLR_EXIT_REFUSED;
  if (!rc) { memcpy(j->out, v->buf, v->len);  j->len = v->len; }
  vpop(&s);
  return rc;
}

int blr_mem_enc(const u8 * in, sz n, int level, u8 * out, sz cap, sz * len) {
  blr_op * o = blr_cur_op, sub;
  mjob j;
  int rc;
  j.in = in;  j.n = n;  j.level = level;  j.out = out;  j.cap = cap;  j.len = 0;
  blr_op_init(&sub, !o->cap ? 0 : o->cap > o->used ? o->cap - o->used : 1);
  sub.say = mem_quiet;  sub.no_mmap = o->no_mmap;
  rc = blr_op_run(&sub, mem_body, &j);
  blr_op_free(&sub);
  *len = j.len;
  return rc == BLR_EXIT_OK;
}

int blr_mem_dec(const u8 * in, sz n, int level, u8 ** out, sz * len) {
  vsave s;
  blr_vfile * v = vpush(&s, MEM_ARC, in, n, MEM_RAW);
  int rc = code_one(0, MEM_ARC, MEM_RAW, level);
  *out = v->buf;  *len = v->len;  v->buf = NULL;
  vpop(&s);
  return rc;
}

typedef struct { u8 * b;  sz cap, n;  uint64_t base;  int eof; } mkv_win;

static int walk_to(mkv_walk * w, blr_file * f, mkv_win * v, uint64_t stop) {
  for (;;) {
    int r = mkv_walk_step(w, v->b, v->base, v->n, v->eof, stop);
    sz n;
    if (r != MKV_W_NEED) return r;
    v->base = w->need_at;
    n = MAX(w->need_n, (sz) 1 << 20);
    if (v->base >= f->len) n = 0;
    else if (n > f->len - v->base) n = f->len - (sz) v->base;
    v->b = xgrow(v->b, &v->cap, n + 1, 1, 1 << 20);
    if (n) bf_read(f, (sz) v->base, v->b, n);
    v->n = n;  v->eof = v->base + n >= f->len;
  }
}

static int mkv_pack(const char * in, const char * out, int level) {
  blr_file * f = bf_open(in, 0), * o;
  mkv_walk w;
  mkv_win v;
  u8 h[MKV_HDR], k8[8];
  uint64_t ps = 0;
  int r, rc = BLR_EXIT_OK;
  bf_sequential(f);
  mkv_walk_init(&w, 0);
  memset(&v, 0, sizeof v);
  r = walk_to(&w, f, &v, 0);
  if (r == MKV_W_BAD) {
    blr_say("%s: cannot code this Matroska file: %s", in, w.why);
    mkv_walk_free(&w);  xfree(v.b);  bf_close(f);
    return BLR_EXIT_REFUSED;
  }
  o = bf_open(out, 1);
  mkv_header(h, ARC_KMKV, w.t.codec, f->len, arc_sum_get());
  bf_write(o, 0, h, MKV_HDR);
  while (ps < f->len && !rc) {
    uint64_t c;
    sz np, at = o->len;
    if (r != MKV_W_END) r = walk_to(&w, f, &v, ps + MKV_PIECE);
    c = mkv_cut(&w, ps, f->len, &np);
    memset(k8, 0, 8);
    bf_write(o, at, k8, 8);
    rc = piece_enc(f, (sz) ps, (sz) c, 0, &w.t, w.pk, np, level, o);
    wr64le(k8, o->len - at - 8);
    bf_write(o, at, k8, 8);
    mkv_walk_drop(&w, np);
    ps = c;
  }
  bf_close(o);  bf_close(f);
  mkv_walk_free(&w);  xfree(v.b);
  return rc;
}

static int mkv_unpack(const char * in, const char * out, int level) {
  blr_file * f = bf_open(in, 0), * o;
  u8 h[MKV_HDR], k8[8];
  uint64_t total;
  sz at = MKV_HDR;
  int rc = BLR_EXIT_OK;
  bf_sequential(f);
  FATAL_UNLESS(f->len >= MKV_HDR, "%s: not a Matroska archive", in);
  bf_read(f, 0, h, MKV_HDR);
  FATAL_UNLESS(arc_is_mkv(h, MKV_HDR) && !h[ARC_MAGLEN + 3] &&
               (h[ARC_MAGLEN + 2] == MKV_VORBIS || h[ARC_MAGLEN + 2] == MKV_OPUS),
               "%s: corrupt Matroska archive", in);
  total = rd64le(h + ARC_MAGLEN + 4);
  o = bf_open(out, 1);
  if (total <= SIZE_MAX) bf_cap(o, (sz) total);
  while (at < f->len && !rc) {
    uint64_t n;
    FATAL_UNLESS(f->len - at >= 8, "%s: corrupt Matroska archive", in);
    bf_read(f, at, k8, 8);
    n = rd64le(k8);  at += 8;
    FATAL_UNLESS(n <= f->len - at, "%s: corrupt Matroska archive", in);
    rc = piece_dec(f, at, (sz) n, o, level);
    at += (sz) n;
  }
  FATAL_UNLESS(rc || o->len == total, "%s: corrupt Matroska archive", in);
  bf_close(o);  bf_close(f);
  return rc;
}

static int mkv_piece_unpack(const char * in, const char * out, int level) {
  blr_file * f = bf_open(in, 0), * o = bf_open(out, 1);
  int rc = piece_dec(f, 0, f->len, o, level);
  bf_close(o);  bf_close(f);
  return rc;
}

int blr_code_piece(const char * in, const char * out, int level,
                   uint64_t start, const mkv_track * t, const mkv_pkt * pk,
                   sz np) {
  blr_file * f = bf_open(in, 0), * o = bf_open(out, 1);
  int rc = piece_enc(f, 0, f->len, start, t, pk, np, level, o);
  bf_close(o);  bf_close(f);
  return rc;
}

static int code_one(int enc, const char * in, const char * out, int level) {
  int kind;
  u32 crc;
  if (!enc) {
    u8 h[ARC_HDRLEN];
    int n = peek(in, h, (int) sizeof h);
    if (n >= (int) ARC_HDRLEN && !memcmp(h, ARC_MAGIC, ARC_MAGLEN) &&
        (h[ARC_MAGLEN] != ARC_VERSION || !arc_known(h, (sz) n))) {
      int v = h[ARC_MAGLEN] != ARC_VERSION;
      blr_say("%s: unsupported archive %s %u; a newer balrogg may decode it",
              in, v ? "version" : "kind", (unsigned) h[ARC_MAGLEN + !v]);
      return BLR_EXIT_REFUSED;
    }
    if (arc_stored(in)) return arc_unstore(in, out);
    if (blr_is_mkv_archive(in)) return mkv_unpack(in, out, level);
    if (blr_is_mkv_piece(in)) return mkv_piece_unpack(in, out, level);
    if (flac_is_archive(in)) return flac_unpack(in, out);
    if (spx_is_archive(in)) return spx_unpack(in, out);
    if (theora_is_archive(in)) return theora_unpack(in, out, level);
    if (blr_is_opus_archive(in)) return opus_unpack(in, out);
    if (l12_is_archive(in)) return l12_unpack(in, out);
    if (mp3_is_archive(in)) return mp3_unpack(in, out);
    if (mod_is_archive(in)) return mod_unpack(in, out);
    if (it_is_archive(in)) return it_unpack(in, out);
    vb_unpack(in, out);  return BLR_EXIT_OK;
  }
  kind = blr_sniff(in);
  if (kind > F_UNKNOWN) {
    if (!bf_crc_path(in, &crc)) {
      blr_say("%s is not a regular file", in);
      return BLR_EXIT_IO;
    }
    arc_sum_set(crc);
  }
  switch (kind) {
  case F_OPUS:
  case F_VORBIS:
  case F_SPEEX:
    { ogg_cfgs c;
      int i;
      memset(&c, 0, sizeof c);
      Fi(OC_N, c.opus[i] = opus_level_cfg(level, i));
      Fi(VC_N, c.vorbis[i] = vb_level_cfg(level, i));
      c.speex = spx_level_cfg(level);
      return ogg_pack_all(in, out, &c,
                          kind == F_VORBIS ? OGG_VORBIS
                          : kind == F_SPEEX ? OGG_SPEEX : OGG_OPUS); }
  case F_MP3:
    return mp3_pack(in, out, mp3_level_cfg(level));
  case F_MP2:
    return l12_pack(in, out, l12_level_cfg(level));
  case F_MOD:
    return mod_pack(in, out, mod_level_cfg(level), mod_level_scfg(level));
  case F_IT:
  case F_S3M:
  case F_XM:
    { it_cfg c;
      int f = kind == F_S3M ? IT_FS3M : kind == F_XM ? IT_FXM : IT_FIT;
      it_level(level, f, &c);
      return it_pack(in, out, &c, f); }
  case F_MKV:
    return mkv_pack(in, out, level);
  case F_FLAC:
    return flac_pack(in, out, flac_level_cfg(level, path_len(in)));
  case F_THEORA:
    return theora_pack(in, out, level);
  case F_UNKNOWN:
    blr_say("%s is not Ogg Vorbis, Ogg Opus, Ogg Speex, Ogg Theora, FLAC, MP3, "
            "MP2, MP1, MOD, IT, S3M, XM or Matroska", in);
    return BLR_EXIT_REFUSED;
  case F_BAD:
    blr_say("cannot open %s", in);
    return BLR_EXIT_IO;
  case F_READ:
    blr_say("cannot read %s", in);
    return BLR_EXIT_IO;
  }
  return BLR_EXIT_INTERNAL;
}

#define BLR_VERIFY_NAME "(verify)"

typedef struct { const char * out;  int level, rc;  u32 crc;  sz n; } vjob;

static int verify_body(void * p) {
  vjob * j = p;
  blr_vfile * v = blr_vfind(BLR_VERIFY_NAME);
  j->rc = code_one(0, j->out, BLR_VERIFY_NAME, j->level);
  j->n = v->len;  j->crc = crc32c(0, v->data, v->len);
  return j->rc;
}

static int verify(const char * in, const char * out, int level) {
  blr_op * o = blr_cur_op, sub;
  blr_vfile * vf;
  int nv = o->nvf, rc;
  uint64_t inlen = 0;
  vjob j;
  u8 x;
  if (bf_peek(in, &x, 0, &inlen) < 0) {
    blr_say("cannot open %s", in);
    return BLR_EXIT_IO;
  }
  vf = xcalloc((sz) nv + 1, sizeof *vf);
  if (nv) memcpy(vf, o->vf, (sz) nv * sizeof *vf);
  vf[nv].name = BLR_VERIFY_NAME;  vf[nv].out = 1;
  j.out = out;  j.level = level;  j.rc = 0;  j.crc = 0;  j.n = 0;
  blr_op_init(&sub, !o->cap ? 0 : o->cap > o->used ? o->cap - o->used : 1);
  sub.say = o->say;  sub.sayc = o->sayc;  sub.no_mmap = o->no_mmap;
  sub.vf = vf;  sub.nvf = nv + 1;
  rc = blr_op_run(&sub, verify_body, &j);
  blr_op_free(&sub);
  xfree(vf);
  if (rc || j.crc != arc_sum_get() || (uint64_t) j.n != inlen) {
    blr_say("%s: verification failed: the archive does not decode to %s",
            out, in);
    return BLR_EXIT_INTERNAL;
  }
  return BLR_EXIT_OK;
}

int blr_code(int enc, const char * in, const char * out, int level,
             unsigned flags) {
  int rc;
  bf_doom(out);
  if (flags & BLR_OWNOUT) bf_doom_made();
  arc_sum_set(0);
  rc = code_one(enc, in, out, level);
  if (!rc && enc) rc = store_larger(in, out);
  if (!rc && !enc) rc = check_sum(in, out);
  if (!rc && enc && flags & BLR_VERIFY) rc = verify(in, out, level);
  if (rc) bf_doomed_remove();
  bf_doom(NULL);
  return rc;
}

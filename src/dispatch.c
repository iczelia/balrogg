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
#include "vorbis/vorbis.h"
#include "opus/opus.h"
#include "mp3/mp3.h"
#include "mod/mod.h"
#include "it/it.h"
#include "fmt/mkv.h"

static int peek(const char * path, u8 * b, int max) {
  return bf_peek(path, b, (sz) max, NULL);
}

#define BLR_MP3_PEEK (1 << 20)

static int sniff_mp3(const char * path) {
  u8 * b = xmalloc(BLR_MP3_PEEK);
  int n = peek(path, b, BLR_MP3_PEEK),
      r = n > 0 && mp3_sniff(b, (sz) n, n < BLR_MP3_PEEK);
  xfree(b);
  return r ? F_MP3 : F_UNKNOWN;
}

static int sniff_ogg(const char * path) {
  blr_file * f = bf_open(path, 0);
  sz head;
  int k = ogg_probe(f, &head);
  bf_close(f);
  return k == OGG_VORBIS ? F_VORBIS : k == OGG_OPUS ? F_OPUS : F_UNKNOWN;
}

int blr_sniff(const char * path) {
  u8 b[512];
  int n = peek(path, b, (int) sizeof b), k;
  if (n < 0) return n;
  if (n >= 4 && rd32be(b) == 0x1A45DFA3u)
    return mkv_sniff(b, (sz) n) ? F_MKV : F_UNKNOWN;
  if (n >= OGG_HDRMIN && !memcmp(b, "OggS", 4)) return sniff_ogg(path);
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

/*  An archive larger than its input plus a stored archive's header is
    replaced by a stored archive.  */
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
      blr_say("%s: the output cannot be read back to check it", out);
      return BLR_EXIT_IO;
    }
    streamed = 1;
  }
  if (got == want) return BLR_EXIT_OK;
  if (streamed)
    blr_say("%s: checksum mismatch: the archive is damaged and %s is wrong",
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

/*  Matroska: the track goes through the Ogg coders as a stream in memory,
    under names of its own beside the operation's other memory files.  */
#define MKV_OGG "(matroska track)"
#define MKV_ARC "(matroska archive)"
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

static int mkv_pack(const char * in, const char * out, int level) {
  sz n;
  u8 * b = slurp(in, &n), h[MKV_HDR], k[8];
  u8 * inner;
  sz innern;
  mkv_parts p;
  const char * why = NULL;
  u32 sum = arc_sum_get();
  blr_vfile * v;
  blr_file * o;
  vsave s;
  int rc;
  if (!mkv_split(b, n, &p, &why)) {
    xfree(b);
    blr_say("%s: cannot code this Matroska file: %s", in, why);
    return BLR_EXIT_REFUSED;
  }
  xfree(b);
  v = vpush(&s, MKV_OGG, p.ogg, p.ogg_len, MKV_ARC);
  rc = code_one(1, MKV_OGG, MKV_ARC, level);
  inner = v->buf;  innern = v->len;  v->buf = NULL;
  vpop(&s);
  arc_sum_set(sum);
  if (rc) { xfree(inner);  mkv_parts_free(&p);  return rc; }
  memcpy(h, ARC_MAGIC, ARC_MAGLEN);
  h[ARC_MAGLEN] = ARC_VERSION;  h[ARC_MAGLEN + 1] = ARC_KMKV;
  h[ARC_MAGLEN + 2] = (u8) p.codec;  h[ARC_MAGLEN + 3] = 0;
  wr64le(h + ARC_MAGLEN + 4, n);  wr32le(h + ARC_MODHDR, sum);
  wr64le(k, p.skel_len);
  o = bf_open(out, 1);
  bf_write(o, 0, h, MKV_HDR);
  bf_write(o, MKV_HDR, k, 8);
  bf_write(o, MKV_HDR + 8, p.skel, p.skel_len);
  if (innern) bf_write(o, MKV_HDR + 8 + p.skel_len, inner, innern);
  bf_close(o);
  xfree(inner);  mkv_parts_free(&p);
  return BLR_EXIT_OK;
}

static int mkv_unpack(const char * in, const char * out, int level) {
  sz n;
  u8 * a = slurp(in, &n), * ogg;
  uint64_t len, skn;
  sz oggn;
  u32 want;
  blr_vfile * v;
  blr_file * o;
  vsave s;
  int rc, codec;
  if (n < MKV_HDR + 8 || !arc_is_mkv(a, n)) {
    xfree(a);  FATAL("%s: not a Matroska archive", in);
  }
  codec = a[ARC_MAGLEN + 2];
  len = rd64le(a + ARC_MAGLEN + 4);
  skn = rd64le(a + MKV_HDR);
  if ((codec != MKV_VORBIS && codec != MKV_OPUS) || a[ARC_MAGLEN + 3] ||
      skn > n - MKV_HDR - 8 ||
      !arc_sum_peek(a + MKV_HDR + 8 + skn, n - MKV_HDR - 8 - (sz) skn, &want)) {
    xfree(a);  FATAL("%s: corrupt Matroska archive", in);
  }
  v = vpush(&s, MKV_ARC, a + MKV_HDR + 8 + skn, n - MKV_HDR - 8 - (sz) skn,
            MKV_OGG);
  rc = code_one(0, MKV_ARC, MKV_OGG, level);
  ogg = v->buf;  oggn = v->len;  v->buf = NULL;
  vpop(&s);
  if (rc) { xfree(ogg);  xfree(a);  return rc; }
  if (crc32c(0, ogg, oggn) != want) {
    xfree(ogg);  xfree(a);
    FATAL("%s: checksum mismatch in the Matroska track", in);
  }
  o = bf_open(out, 1);
  mkv_join(codec, ogg, oggn, a + MKV_HDR + 8, (sz) skn, len, o);
  bf_close(o);
  xfree(ogg);  xfree(a);
  return BLR_EXIT_OK;
}

static int code_one(int enc, const char * in, const char * out, int level) {
  int kind;
  u32 crc;
  if (!enc) {
    if (arc_stored(in)) return arc_unstore(in, out);
    if (blr_is_mkv_archive(in)) return mkv_unpack(in, out, level);
    if (blr_is_opus_archive(in)) return opus_unpack(in, out);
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
    { int cfg[OC_N], i;
      Fi(OC_N, cfg[i] = opus_level_cfg(level, i));
      return opus_pack_classed(in, out, cfg); }
  case F_MP3:
    return mp3_pack(in, out, mp3_level_cfg(level));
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
  case F_UNKNOWN:
    blr_say("%s is not Ogg Vorbis, Ogg Opus, MP3, MOD, IT, S3M, XM or "
            "Matroska", in);
    return BLR_EXIT_REFUSED;
  case F_BAD:
    blr_say("cannot open %s", in);
    return BLR_EXIT_IO;
  case F_READ:
    blr_say("cannot read %s", in);
    return BLR_EXIT_IO;
  case F_VORBIS:
    vb_pack(in, out, vb_level_cfg(level, vb_classify(in)));
    return BLR_EXIT_OK;
  }
  return BLR_EXIT_INTERNAL;
}

/*  Decode the archive just written into memory, in an operation of its
    own so that a decoder's error is caught here, and compare the result
    with the input's length and CRC-32C.  */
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

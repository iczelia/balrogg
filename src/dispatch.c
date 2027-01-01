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
#include "fmt/wem.h"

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

static sz top_len(const char * path) {
  blr_op * o = blr_cur_op;
  return !o->nest ? path_len(path) : o->top ? o->top : SIZE_MAX;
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
  if (wem_sniff(b, (sz) n)) return F_WEM;
  if (n >= 4 && (!memcmp(b, "BKHD", 4) || !memcmp(b, "AKPK", 4))) return F_BNK;
  if (flac_sniff(path)) return F_FLAC;
  k = it_sniff(path);
  if (k) return k == IT_FS3M ? F_S3M : k == IT_FXM ? F_XM : F_IT;
  if (mod_sniff(path)) return F_MOD;
  k = n >= OGG_HDRMIN ? sniff_ogg(path) : F_UNKNOWN;
  return k ? k : sniff_mp3(path);
}

static int store_larger(const char * in, const char * out) {
  uint64_t n = 0, m = 0;
  u8 x;
  if (bf_special(out) || bf_special(in)) return BLR_EXIT_OK;
  if (bf_peek(in, &x, 0, &n) < 0) n = 0;
  if (bf_peek(out, &x, 0, &m) < 0) m = 0;
  if (!n || m < n + arc_head_len()) return BLR_EXIT_OK;
  return arc_store(in, out);
}

static int check_sum(const char * in, const char * out) {
  arc_head h;
  u32 got;
  int streamed = 0;
  if (arc_peek(in, &h)) {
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
  if (got == h.crc) return BLR_EXIT_OK;
  if (streamed)
    blr_say("%s: checksum mismatch: the data written to %s is wrong",
            in, out);
  else blr_say("%s: checksum mismatch: the archive is damaged", in);
  return BLR_EXIT_REFUSED;
}

static int pack(const char * in, const char * out, int level);
static int unpack(const char * in, const char * out);

#define MKV_OGG "(Matroska track)"
#define MKV_ARC "(Matroska archive)"

typedef struct { blr_vfile * vf;  int nvf; } vsave;

static blr_vfile * vpush(vsave * s, const char * a, const u8 * d, sz n,
                         const char * b) {
  blr_op * o = blr_cur_op;
  blr_vfile * vf = xcalloc((sz) o->nvf + 2, sizeof *vf);
  if (o->nvf) memcpy(vf, o->vf, (sz) o->nvf * sizeof *vf);
  vf[o->nvf].name = a;  vf[o->nvf].data = d;  vf[o->nvf].len = n;
  vf[o->nvf + 1].name = b;  vf[o->nvf + 1].out = 1;
  s->vf = o->vf;  s->nvf = o->nvf;
  o->vf = vf;  o->nvf += 2;  o->nest++;
  return vf + s->nvf + 1;
}

static void vpop(vsave * s) {
  blr_op * o = blr_cur_op;
  blr_vfile * vf = o->vf;
  if (s->nvf) memcpy(s->vf, vf, (sz) s->nvf * sizeof *vf);
  o->vf = s->vf;  o->nvf = s->nvf;  o->nest--;
  xfree(vf);
}

static int nest(int enc, const char * a, const char * b, const u8 * in, sz n,
                int level, u8 ** out, sz * outn) {
  vsave s;
  blr_vfile * v = vpush(&s, a, in, n, b);
  u32 sum = arc_sum_get();
  int r = enc ? pack(a, b, level) : unpack(a, b);
  *out = v->buf;  *outn = v->len;  v->buf = NULL;
  vpop(&s);
  arc_sum_set(sum);
  return r;
}

static int piece_enc(blr_file * f, sz ps, sz pe, uint64_t delta,
                     const mkv_track * t, const mkv_pkt * pk, sz np,
                     int level, blr_file * out) {
  sz at = out->len, i, k = 0, nh, raw, rcn, innern, hl = arc_head_len();
  sz * off = xmalloc((np + 4) * sizeof *off), * len = xmalloc((np + 4) * sizeof *len);
  u8 h[MKVP_MAX], * rc, * inner, * ogg;
  u32 crc;
  int hin = np && t->hoff >= delta + ps && t->hend <= delta + pe, flags = 0, r;
  if (hin) {
    sz o = (sz) (t->hoff - delta);
    Fi((sz) t->nh, off[k] = o;  len[k++] = t->hlen[i];  o += t->hlen[i]);
  }
  nh = k;
  Fi(np, off[k] = (sz) (pk[i].off - delta);  len[k++] = pk[i].len);
  memset(h, 0, sizeof h);
  bf_write(out, at, h, hl + MKVP_EXT_LEN);
  rc = mkv_skel_enc(f, ps, pe, off, len, k, out, &raw, &crc, &rcn, NULL, 0);
  if (rcn) bf_write(out, out->len, rc, rcn);
  xfree(rc);
  if (np) {
    sz oggn;
    ogg = mkv_ogg(t, f, off + nh, len + nh, np, &oggn);
    r = nest(1, MKV_OGG, MKV_ARC, ogg, oggn, level, &inner, &innern);
    xfree(ogg);
    if (r) { xfree(inner);  xfree(off);  xfree(len);  return r; }
    if (innern) bf_write(out, out->len, inner, innern);
    xfree(inner);
    flags = MKVP_INNER | (hin ? 0 : MKVP_EXT);
  }
  arc_head_put(h, ARC_KMKVP, t->codec, 0, pe - ps, crc);
  h[hl] = (u8) flags;
  wr64le(h + hl + 1, raw);  wr64le(h + hl + 9, rcn);
  bf_write(out, at, h, hl + MKVP_EXT_LEN);
  xfree(off);  xfree(len);
  return BLR_EXIT_OK;
}

static int piece_dec(blr_file * f, sz at, sz n, blr_file * out) {
  u8 h[MKVP_MAX], * rc, * data = NULL, * ogg = NULL;
  const u8 ** pd = NULL;
  sz * lens = NULL, * pl = NULL, np = 0, npos = 0, i, ph;
  uint64_t raw, rcn;
  int flags, r;
  arc_head a, ih;
  bf_read(f, at, h, MIN(n, sizeof h));
  FATAL_UNLESS(!arc_head_get(h, MIN(n, sizeof h), &a) && a.kind == ARC_KMKVP &&
               n >= a.len + MKVP_EXT_LEN, "corrupt Matroska archive");
  ph = a.len + MKVP_EXT_LEN;  flags = h[a.len];
  raw = rd64le(h + a.len + 1);  rcn = rd64le(h + a.len + 9);
  FATAL_UNLESS((a.a == MKV_VORBIS || a.a == MKV_OPUS) && !a.b &&
               !(flags & ~3) && (flags & MKVP_INNER || !(flags & MKVP_EXT)) &&
               raw <= n - ph && rcn <= n - ph - raw &&
               (flags & MKVP_INNER || rcn == n - ph - raw),
               "corrupt Matroska archive");
  rc = xmalloc((sz) rcn + 1);
  bf_read(f, at + ph + (sz) raw, rc, (sz) rcn);
  if (flags & MKVP_INNER) {
    sz innern = n - ph - (sz) raw - (sz) rcn, oggn, nh, skip, o;
    u8 * inner = xmalloc(innern + 1);
    bf_read(f, at + ph + (sz) raw + (sz) rcn, inner, innern);
    if (arc_head_get(inner, innern, &ih) || arc_is_nest(inner, innern)) {
      xfree(inner);  xfree(rc);
      FATAL("corrupt Matroska archive");
    }
    r = nest(0, MKV_ARC, MKV_OGG, inner, innern, 0, &ogg, &oggn);
    xfree(inner);
    if (r) { xfree(ogg);  xfree(rc);  return r; }
    if (crc32c(0, ogg, oggn) != ih.crc) {
      xfree(ogg);  xfree(rc);
      FATAL("checksum mismatch in the Matroska track");
    }
    if (!mkv_ogg_read(ogg, oggn, &data, &lens, &np)) {
      xfree(ogg);  xfree(rc);
      FATAL("corrupt Matroska track");
    }
    xfree(ogg);
    nh = a.a == MKV_OPUS ? 1 : 3;
    skip = a.a == MKV_OPUS ? 2 : 3;
    FATAL_UNLESS(np > skip, "corrupt Matroska archive");
    pd = xmalloc(np * sizeof *pd);  pl = xmalloc(np * sizeof *pl);
    for (i = 0, o = 0; i < np; o += lens[i++])
      if (i >= skip || (i < nh && !(flags & MKVP_EXT))) {
        pd[npos] = data + o;  pl[npos++] = lens[i];
      }
  }
  mkv_skel_dec(f, at + ph, (sz) raw, rc, (sz) rcn, pd, pl, npos, a.size, out,
               NULL, 0);
  xfree(rc);  xfree(data);  xfree(lens);  xfree((void *) pd);  xfree(pl);
  return BLR_EXIT_OK;
}

#define WEM_RAW "(Wwise stream)"
#define WEM_ARC "(Wwise stream archive)"
#define WEM_EXT 17

static int wem_pack(const char * in, const char * out, int level) {
  blr_file * f = bf_open(in, 0), * o;
  wem_info w;
  u8 h[ARC_HDRMAX + WEM_EXT], * ogg, * rc, * inner = NULL;
  sz oggn, innern = 0, * off, * len, np, raw, rcn, hl = arc_head_len();
  u32 crc;
  int r;
  if (!wem_parse(f, &w)) {
    blr_say("%s: cannot code this Wwise file: %s", in, w.why);
    wem_free(&w);  bf_close(f);
    return BLR_EXIT_REFUSED;
  }
  ogg = wem_ogg(&w, f, &oggn);
  blr_cur_op->top = f->len;
  r = nest(1, WEM_RAW, WEM_ARC, ogg, oggn, level, &inner, &innern);
  blr_cur_op->top = 0;
  xfree(ogg);
  if (!r && arc_is_nest(inner, innern)) {
    blr_say("%s: cannot code this Wwise file: unsupported stream", in);
    r = BLR_EXIT_REFUSED;
  }
  if (r) { xfree(inner);  wem_free(&w);  bf_close(f);  return r; }
  wem_list(&w, &off, &len, &np);
  o = bf_open(out, 1);
  memset(h, 0, sizeof h);
  bf_write(o, 0, h, hl + WEM_EXT);
  rc = mkv_skel_enc(f, 0, f->len, off, len, np, o, &raw, &crc, &rcn, w.hx,
                    (sz) w.hs);
  if (rcn) bf_write(o, o->len, rc, rcn);
  if (innern) bf_write(o, o->len, inner, innern);
  arc_head_put(h, ARC_KWEM, w.codec, w.flags, f->len, arc_sum_get());
  h[hl] = (u8) w.hs;  wr64le(h + hl + 1, raw);  wr64le(h + hl + 9, rcn);
  bf_write(o, 0, h, hl + WEM_EXT);
  xfree(rc);  xfree(inner);  xfree(off);  xfree(len);  wem_free(&w);
  bf_close(o);  bf_close(f);
  return BLR_EXIT_OK;
}

static int wem_unpack(const char * in, const char * out) {
  blr_file * f = bf_open(in, 0), * o;
  u8 h[ARC_HDRMAX + WEM_EXT], * rc, * inner, * ogg = NULL, * data, * hx;
  const u8 ** pd;
  sz n = f->len, ph, innern, oggn, * pl, np, i, at = 0;
  uint64_t raw, rcn;
  arc_head a, ih;
  int r, hs;
  bf_read(f, 0, h, MIN(n, sizeof h));
  FATAL_UNLESS(!arc_head_get(h, MIN(n, sizeof h), &a) && a.kind == ARC_KWEM &&
               n >= a.len + WEM_EXT, "%s: corrupt Wwise archive", in);
  ph = a.len + WEM_EXT;  hs = h[a.len];
  raw = rd64le(h + a.len + 1);  rcn = rd64le(h + a.len + 9);
  FATAL_UNLESS(a.a >= WEM_VORBIS && a.a <= WEM_OPUS && !(a.b & ~WEM_FALL) &&
               (a.b & WEM_FST) < WS_N &&
               (a.a == WEM_VORBIS ? hs == 2 || hs == 6 || hs == 8 : !hs) &&
               raw <= n - ph && rcn <= n - ph - raw,
               "%s: corrupt Wwise archive", in);
  rc = xmalloc((sz) rcn + 1);
  bf_read(f, ph + (sz) raw, rc, (sz) rcn);
  innern = n - ph - (sz) raw - (sz) rcn;
  inner = xmalloc(innern + 1);
  bf_read(f, ph + (sz) raw + (sz) rcn, inner, innern);
  FATAL_UNLESS(!arc_head_get(inner, innern, &ih) &&
               !arc_is_nest(inner, innern), "%s: corrupt Wwise archive", in);
  r = nest(0, WEM_ARC, WEM_RAW, inner, innern, 0, &ogg, &oggn);
  xfree(inner);
  if (r) { xfree(ogg);  xfree(rc);  bf_close(f);  return r; }
  FATAL_UNLESS(crc32c(0, ogg, oggn) == ih.crc,
               "%s: checksum mismatch in the Wwise stream", in);
  wem_back(a.a, a.b, hs, ogg, oggn, &data, &pl, &np, &hx);
  xfree(ogg);
  pd = xmalloc((np + 1) * sizeof *pd);
  Fi(np, pd[i] = data + at;  at += pl[i]);
  o = bf_open(out, 1);
  if (a.size <= SIZE_MAX) bf_cap(o, (sz) a.size);
  mkv_skel_dec(f, ph, (sz) raw, rc, (sz) rcn, pd, pl, np, a.size, o, hx,
               (sz) hs);
  xfree(rc);  xfree(data);  xfree(pl);  xfree((void *) pd);  xfree(hx);
  bf_close(o);  bf_close(f);
  return BLR_EXIT_OK;
}

#define BNK_WEM "(Wwise file)"
#define BNK_ARC "(Wwise file archive)"
#define BNK_EXT 25
#define BNK_SCAN ((sz) 1 << 16)
#define BNK_HEAD 512

typedef struct { const u8 * in;  sz n;  int level;  u8 * out;  sz outn; } bjob;

static void hush(void * c, const char * m) { (void) c;  (void) m; }

static int bnk_body(void * p) {
  bjob * j = p;
  u8 * a;
  sz an;
  int r = nest(1, BNK_WEM, BNK_ARC, j->in, j->n, j->level, &a, &an);
  if (!r && an < j->n && arc_kind(a, an) == ARC_KWEM) {
    memcpy(j->out, a, an);  j->outn = an;
  }
  xfree(a);
  return r;
}

static int bnk_try(bjob * j) {
  blr_op * o = blr_cur_op, sub;
  int rc;
  j->outn = 0;
  blr_op_init(&sub, !o->cap ? 0 : o->cap > o->used ? o->cap - o->used : 1);
  sub.say = hush;  sub.no_mmap = o->no_mmap;  sub.nest = o->nest;
  sub.vf = o->vf;  sub.nvf = o->nvf;
  rc = blr_op_run(&sub, bnk_body, j);
  o->peak = MAX(o->peak, o->used + sub.peak);
  blr_op_free(&sub);
  if (rc && sub.oom) { o->oom = 1;  FATAL("%s", sub.msg); }
  return j->outn != 0;
}

static int bnk_find(blr_file * f, u8 * b, sz * at, sz * wl) {
  sz p = *at, k, i, n;
  while (p + 20 <= f->len) {
    k = MIN(f->len - p, BNK_SCAN + BNK_HEAD);
    bf_read(f, p, b, k);
    for (i = 0; i + 20 <= k && i < BNK_SCAN; i++) {
      if (b[i] != 'R' || (memcmp(b + i, "RIFF", 4) && memcmp(b + i, "RIFX", 4)))
        continue;
      n = (b[i + 3] == 'X' ? rd32be(b + i + 4) : rd32le(b + i + 4)) + (sz) 8;
      if (n > f->len - p - i || n < 20 || !wem_sniff(b + i, MIN(n, k - i)))
        continue;
      *at = p + i;  *wl = n;
      return 1;
    }
    p += i;
  }
  return 0;
}

static void bnk_rec(blr_file * f, blr_file * o, sz ps, sz p, sz wl,
                    const u8 * arc, sz an) {
  u8 e[8 + BNK_EXT], * rc;
  sz at = o->len, raw, rcn, off = p, len = wl;
  u32 crc;
  memset(e, 0, sizeof e);
  bf_write(o, at, e, sizeof e);
  rc = mkv_skel_enc(f, ps, p + wl, &off, &len, an ? 1 : 0, o, &raw, &crc,
                    &rcn, NULL, 0);
  if (rcn) bf_write(o, o->len, rc, rcn);
  if (an) bf_write(o, o->len, arc, an);
  wr64le(e, o->len - at - 8);  e[8] = an != 0;  wr64le(e + 9, p + wl - ps);
  wr64le(e + 17, raw);  wr64le(e + 25, rcn);
  bf_write(o, at, e, sizeof e);
  xfree(rc);
}

static int bnk_pack(const char * in, const char * out, int level) {
  blr_file * f = bf_open(in, 0), * o;
  u8 h[ARC_HDRMAX], m[4], * b = xmalloc(BNK_SCAN + BNK_HEAD);
  sz hl = arc_head_len(), ps = 0, p = 0, wl, nw = 0;
  bjob j;
  bf_read(f, 0, m, 4);
  o = bf_open(out, 1);
  memset(h, 0, sizeof h);
  bf_write(o, 0, h, hl);
  while (bnk_find(f, b, &p, &wl)) {
    u8 * in8 = xmalloc(wl), * arc = xmalloc(wl);
    bf_read(f, p, in8, wl);
    j.in = in8;  j.n = wl;  j.level = level;  j.out = arc;
    if (bnk_try(&j)) {
      bnk_rec(f, o, ps, p, wl, arc, j.outn);
      ps = p = p + wl;  nw++;
    } else p += 4;
    xfree(in8);  xfree(arc);
  }
  xfree(b);
  if (!nw) {
    bf_close(o);  bf_close(f);
    blr_say("%s: no Wwise audio found", in);
    return BLR_EXIT_REFUSED;
  }
  bnk_rec(f, o, ps, f->len, 0, NULL, 0);
  arc_head_put(h, ARC_KBNK, memcmp(m, "AKPK", 4) ? 1 : 2, 0, f->len,
               arc_sum_get());
  bf_write(o, 0, h, hl);
  bf_close(o);  bf_close(f);
  return BLR_EXIT_OK;
}

static int bnk_unpack(const char * in, const char * out) {
  blr_file * f = bf_open(in, 0), * o;
  u8 h[ARC_HDRMAX], e[8 + BNK_EXT], * rc, * arc, * d;
  sz at, dn, an, nd;
  uint64_t n, span, raw, rcn;
  arc_head a, ih;
  int r = 0;
  bf_read(f, 0, h, MIN(f->len, sizeof h));
  FATAL_UNLESS(!arc_head_get(h, MIN(f->len, sizeof h), &a) &&
               a.kind == ARC_KBNK && (a.a == 1 || a.a == 2) && !a.b,
               "%s: corrupt Wwise archive", in);
  at = a.len;
  o = bf_open(out, 1);
  if (a.size <= SIZE_MAX) bf_cap(o, (sz) a.size);
  while (at < f->len && !r) {
    FATAL_UNLESS(f->len - at >= sizeof e, "%s: corrupt Wwise archive", in);
    bf_read(f, at, e, sizeof e);
    n = rd64le(e);  span = rd64le(e + 9);
    raw = rd64le(e + 17);  rcn = rd64le(e + 25);
    FATAL_UNLESS(n <= f->len - at - 8 && n >= BNK_EXT && e[8] <= 1 &&
                 raw <= n - BNK_EXT && rcn <= n - BNK_EXT - raw &&
                 span <= a.size - o->len &&
                 (e[8] || rcn == n - BNK_EXT - raw),
                 "%s: corrupt Wwise archive", in);
    rc = xmalloc((sz) rcn + 1);
    bf_read(f, at + sizeof e + (sz) raw, rc, (sz) rcn);
    d = NULL;  dn = 0;  nd = e[8];
    if (nd) {
      an = (sz) (n - BNK_EXT - raw - rcn);
      arc = xmalloc(an + 1);
      bf_read(f, at + sizeof e + (sz) (raw + rcn), arc, an);
      FATAL_UNLESS(arc_kind(arc, an) == ARC_KWEM && !arc_head_get(arc, an, &ih),
                   "%s: corrupt Wwise archive", in);
      r = nest(0, BNK_ARC, BNK_WEM, arc, an, 0, &d, &dn);
      xfree(arc);
      FATAL_UNLESS(r || crc32c(0, d, dn) == ih.crc,
                   "%s: checksum mismatch in a Wwise file", in);
    }
    if (!r)
      mkv_skel_dec(f, at + sizeof e, (sz) raw, rc, (sz) rcn,
                   (const u8 * const *) &d, &dn, nd, span, o, NULL, 0);
    xfree(rc);  xfree(d);
    at += 8 + (sz) n;
  }
  FATAL_UNLESS(r || o->len == a.size, "%s: corrupt Wwise archive", in);
  bf_close(o);  bf_close(f);
  return r;
}

#define MEM_RAW "(Ogg stream)"
#define MEM_ARC "(Ogg stream archive)"

typedef struct {
  int enc, level;
  const u8 * in;  sz n;
  u8 * out;  sz cap, len;
} mjob;

static void mem_quiet(void * ctx, const char * msg) { (void) ctx;  (void) msg; }

static int mem_body(void * p) {
  mjob * j = p;
  vsave s;
  blr_vfile * v = vpush(&s, j->enc ? MEM_RAW : MEM_ARC, j->in, j->n,
                        j->enc ? MEM_ARC : MEM_RAW);
  int rc = j->enc ? pack(MEM_RAW, MEM_ARC, j->level) : unpack(MEM_ARC, MEM_RAW);
  if (!rc && !j->enc && v->len != j->cap) {
    blr_say("%s: corrupt archive", MEM_ARC);
    rc = BLR_EXIT_REFUSED;
  }
  if (!rc && v->len > j->cap) rc = BLR_EXIT_REFUSED;
  if (!rc) { if (v->len) memcpy(j->out, v->buf, v->len);  j->len = v->len; }
  vpop(&s);
  return rc;
}

static int mem_run(mjob * j) {
  blr_op * o = blr_cur_op, sub;
  int rc;
  blr_op_init(&sub, !o->cap ? 0 : o->cap > o->used ? o->cap - o->used : 1);
  sub.say = j->enc ? mem_quiet : o->say;  sub.sayc = o->sayc;
  sub.no_mmap = o->no_mmap;
  rc = blr_op_run(&sub, mem_body, j);
  o->peak = MAX(o->peak, o->used + sub.peak);
  if (rc && !j->enc) {
    if (!o->msg[0]) strcpy(o->msg, sub.msg);
    if (sub.oom) o->oom = 1;
  }
  blr_op_free(&sub);
  if (rc && j->enc && sub.oom) { o->oom = 1;  FATAL("%s", sub.msg); }
  return rc;
}

int blr_mem_enc(const u8 * in, sz n, int level, u8 * out, sz cap, sz * len) {
  mjob j;
  int rc;
  memset(&j, 0, sizeof j);
  j.enc = 1;  j.level = level;  j.in = in;  j.n = n;  j.out = out;  j.cap = cap;
  rc = mem_run(&j);
  *len = rc ? 0 : j.len;
  return !rc;
}

int blr_mem_dec(const u8 * in, sz n, u8 ** out, sz * len) {
  mjob j;
  arc_head h;
  int rc;
  FATAL_UNLESS(!arc_head_get(in, n, &h) && h.size < SIZE_MAX,
               "%s: corrupt archive", MEM_ARC);
  memset(&j, 0, sizeof j);
  j.in = in;  j.n = n;  j.cap = (sz) h.size;  j.out = xmalloc(j.cap + 1);
  rc = mem_run(&j);
  if (rc) { xfree(j.out);  j.out = NULL; }
  *out = j.out;  *len = rc ? 0 : j.len;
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
  u8 h[ARC_HDRMAX], k8[8];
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
  bf_write(o, 0, h, arc_head_put(h, ARC_KMKV, w.t.codec, 0, f->len,
                                 arc_sum_get()));
  blr_cur_op->nest++;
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
  blr_cur_op->nest--;
  bf_close(o);  bf_close(f);
  mkv_walk_free(&w);  xfree(v.b);
  return rc;
}

static int mkv_unpack(const char * in, const char * out) {
  blr_file * f = bf_open(in, 0), * o;
  u8 h[ARC_HDRMAX], k8[8];
  arc_head a;
  sz at;
  int rc = BLR_EXIT_OK;
  bf_sequential(f);
  bf_read(f, 0, h, MIN(f->len, sizeof h));
  FATAL_UNLESS(!arc_head_get(h, MIN(f->len, sizeof h), &a) &&
               a.kind == ARC_KMKV && !a.b &&
               (a.a == MKV_VORBIS || a.a == MKV_OPUS),
               "%s: corrupt Matroska archive", in);
  at = a.len;
  o = bf_open(out, 1);
  if (a.size <= SIZE_MAX) bf_cap(o, (sz) a.size);
  while (at < f->len && !rc) {
    uint64_t n;
    FATAL_UNLESS(f->len - at >= 8, "%s: corrupt Matroska archive", in);
    bf_read(f, at, k8, 8);
    n = rd64le(k8);  at += 8;
    FATAL_UNLESS(n <= f->len - at, "%s: corrupt Matroska archive", in);
    rc = piece_dec(f, at, (sz) n, o);
    at += (sz) n;
  }
  FATAL_UNLESS(rc || o->len == a.size, "%s: corrupt Matroska archive", in);
  bf_close(o);  bf_close(f);
  return rc;
}

static int mkv_piece_unpack(const char * in, const char * out) {
  blr_file * f = bf_open(in, 0), * o = bf_open(out, 1);
  int rc = piece_dec(f, 0, f->len, o);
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

static int unpack(const char * in, const char * out) {
  arc_head h;
  switch (arc_peek(in, &h)) {
  case ARC_OK: break;
  case ARC_EVER:
    blr_say("%s: unsupported archive version; a newer balrogg may decode it",
            in);
    return BLR_EXIT_REFUSED;
  case ARC_EKIND:
    blr_say("%s: unsupported archive kind %d; a newer balrogg may decode it",
            in, h.kind);
    return BLR_EXIT_REFUSED;
  case ARC_ENOT:
    blr_say("%s: not a balrogg archive", in);
    return BLR_EXIT_REFUSED;
  default:
    blr_say("%s: corrupt archive header", in);
    return BLR_EXIT_REFUSED;
  }
  switch (h.kind) {
  case ARC_KSTORE: return arc_unstore(in, out);
  case ARC_KMKV: return mkv_unpack(in, out);
  case ARC_KMKVP: return mkv_piece_unpack(in, out);
  case ARC_KFLAC: return flac_unpack(in, out);
  case ARC_KTHEO: return theora_unpack(in, out);
  case ARC_KWEM: return wem_unpack(in, out);
  case ARC_KBNK: return bnk_unpack(in, out);
  case ARC_KMP3:
    return h.a == L12_ENGINE ? l12_unpack(in, out) : mp3_unpack(in, out);
  case ARC_KMOD: return mod_unpack(in, out);
  case ARC_KIT: case ARC_KS3M: case ARC_KXM: return it_unpack(in, out);
  }
  if (h.b & ARC_FSPEEX) return spx_unpack(in, out);
  if (h.b & ARC_FOPUS) return opus_unpack(in, out);
  vb_unpack(in, out);
  return BLR_EXIT_OK;
}

const char * blr_archive_ext(const char * path) {
  static const char * const EXT[ARC_KN] = {
    ".ogg", ".ogg", ".ogg", ".mp3", ".mod", ".it", ".s3m", ".xm", ".mkv",
    ".mkv", ".fla", ".ogv", ".wem", ".bnk"
  };
  arc_head h;
  if (arc_peek(path, &h)) return ".ogg";
  if (h.kind == ARC_KOGG && h.b & ARC_FSPEEX) return ".spx";
  if (h.kind == ARC_KOGG && h.b & ARC_FOPUS) return ".opu";
  if (h.kind == ARC_KMP3 && h.a == L12_ENGINE) return ".mp2";
  if (h.kind == ARC_KFLAC && h.b == FLAC_OGG) return ".oga";
  if (h.kind == ARC_KBNK && h.a == 2) return ".pck";
  return EXT[h.kind];
}

static int pack(const char * in, const char * out, int level) {
  int kind;
  u32 crc;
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
      sz n = top_len(in);
      int i;
      memset(&c, 0, sizeof c);
      Fi(OC_N, c.opus[i] = opus_level_cfg(level, i, n));
      Fi(VC_N, c.vorbis[i] = vb_level_cfg(level, i, n));
      c.speex = spx_level_cfg(level, n);
      return ogg_pack_all(in, out, &c,
                          kind == F_VORBIS ? OGG_VORBIS
                          : kind == F_SPEEX ? OGG_SPEEX : OGG_OPUS); }
  case F_MP3:
    return mp3_pack(in, out, mp3_level_cfg(level));
  case F_MP2:
    return l12_pack(in, out, l12_level_cfg(level, top_len(in)));
  case F_MOD:
    return mod_pack(in, out, mod_level_cfg(level), mod_level_scfg(level),
                    mod_level_alt(level));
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
    return flac_pack(in, out,
                     flac_level_cfg(level, path_len(in), top_len(in)));
  case F_THEORA:
    return theora_pack(in, out, level);
  case F_WEM:
    return wem_pack(in, out, level);
  case F_BNK:
    return bnk_pack(in, out, level);
  case F_UNKNOWN:
    blr_say("%s is not Ogg Vorbis, Ogg Opus, Ogg Speex, Ogg Theora, FLAC, MP3, "
            "MP2, MP1, MOD, IT, S3M, XM, Matroska or Wwise", in);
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

typedef struct { const char * out;  int rc;  u32 crc;  sz n; } vjob;

static int verify_body(void * p) {
  vjob * j = p;
  blr_vfile * v = blr_vfind(BLR_VERIFY_NAME);
  j->rc = unpack(j->out, BLR_VERIFY_NAME);
  j->n = v->len;  j->crc = crc32c(0, v->data, v->len);
  return j->rc;
}

static int verify(const char * in, const char * out) {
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
  j.out = out;  j.rc = 0;  j.crc = 0;  j.n = 0;
  blr_op_init(&sub, !o->cap ? 0 : o->cap > o->used ? o->cap - o->used : 1);
  sub.say = o->say;  sub.sayc = o->sayc;  sub.no_mmap = o->no_mmap;
  sub.vf = vf;  sub.nvf = nv + 1;
  rc = blr_op_run(&sub, verify_body, &j);
  o->peak = MAX(o->peak, o->used + sub.peak);
  blr_op_free(&sub);
  xfree(vf);
  if (rc && sub.oom) {
    if (!o->msg[0]) strcpy(o->msg, sub.msg);
    o->oom = 1;
    return rc;
  }
  if (rc || j.crc != arc_sum_get() || (uint64_t) j.n != inlen) {
    blr_say("%s: verification failed: the archive does not decode to %s",
            out, in);
    return BLR_EXIT_INTERNAL;
  }
  return BLR_EXIT_OK;
}

#define BLR_PIPE_NAME "(pipe output)"

static void spill(const blr_vfile * v, const char * out) {
  blr_file * o = bf_open(out, 1);
  if (v->len) bf_write(o, 0, v->data, v->len);
  bf_close(o);
}

int blr_code(int enc, const char * in, const char * out, int level,
             unsigned flags) {
  blr_op * o = blr_cur_op;
  blr_vfile * vf0 = o->vf;
  int nv = o->nvf, pipe = enc && bf_special(out), rc;
  const char * to = pipe ? BLR_PIPE_NAME : out;
  if (pipe) {
    blr_vfile * vf = xcalloc((sz) nv + 1, sizeof *vf);
    if (nv) memcpy(vf, vf0, (sz) nv * sizeof *vf);
    vf[nv].name = BLR_PIPE_NAME;  vf[nv].out = 1;
    o->vf = vf;  o->nvf = nv + 1;
  }
  bf_doom(out);
  if (flags & BLR_OWNOUT) bf_doom_made();
  arc_sum_set(0);
  rc = enc ? pack(in, to, level) : unpack(in, out);
  if (!rc && enc) rc = store_larger(in, to);
  if (!rc && !enc) rc = check_sum(in, out);
  if (!rc && enc && flags & BLR_VERIFY) rc = verify(in, to);
  if (!rc && pipe) spill(o->vf + nv, out);
  if (pipe) {
    xfree(o->vf[nv].buf);  xfree(o->vf);
    o->vf = vf0;  o->nvf = nv;
  }
  if (!rc && !enc) {
    arc_head h;
    arc_peek(in, &h);
    blr_cur_op->meta = h.meta;
  }
  if (rc) bf_doomed_remove();
  bf_doom(NULL);
  return rc;
}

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

#include "t_harness.h"
#include "fmt/arc.h"
#include "fmt/ogg.h"
#include "fmt/mkv.h"
#include "fmt/wem.h"
#include "sys/crc.h"
#include "vorbis/vorbis.h"
#include "opus/opus.h"
#include "speex/speex.h"
#include "mp3/mp3.h"
#include "mp3/l12.h"
#include "flac/flac.h"
#include "mod/mod.h"
#include "it/it.h"
#include "theora/model.h"

#if defined(HAVE_DIRENT_H) && !defined(BLR_DOS)
#include <dirent.h>
#define GOLD_SCAN 1
#endif

enum {
  GT_KIND, GT_VORBIS, GT_OPUS, GT_SPEEX, GT_MP3, GT_MP3E, GT_MP2, GT_FLAC,
  GT_FLACK, GT_MOD, GT_SMP, GT_S16, GT_ST, GT_THEORA, GT_MKV, GT_OGG,
  GT_SEC, GT_MP3Z, GT_OPT, GT_VBT, GT_WEM, GT_REP, GT_N
};

static const char * const GT_NAME[GT_N] = {
  "kind", "vorbis", "opus", "speex", "mp3", "mp3-engine", "mp2", "flac",
  "flac-container", "mod", "sample", "sample16", "it-header", "theora",
  "matroska", "ogg", "ogg-section", "mp3-size", "opus-size", "vorbis-size",
  "wwise", "repeat"
};

enum { GM_Z = 3, GM_SYM = 5 };
enum { VF_CM, VF_ZC, VF_XC, VF_ACM };
enum { GS_ALL, GS_NEW };
enum { GG_CHAIN, GG_EXTEND, GG_CAT, GG_ID3, GG_HEAD, GG_CUT };

#define GI_MAX    384
#define GP_EXT    17
#define GP_INNER  1
#define GB_EXT    25
#define GZ_BIG    262144
#define GOLD_LIST "golden.lst"
#define GOLD_STEP 0x9E3779B1u

static const struct { const char * name;  int mode; } SRC[] = {
  { "tiny.ogg", GS_ALL }, { "gold_celt.opus", GS_ALL },
  { "silk_st_fec_40ms.opus", GS_ALL }, { "sp_wb.spx", GS_ALL },
  { "m25_8k.mp3", GS_ALL }, { "gold.mp2", GS_ALL },
  { "mono8_ff12.flac", GS_ALL }, { "mono_ff.oga", GS_ALL },
  { "th_420.ogv", GS_ALL }, { "av_ffv1.mkv", GS_ALL }, { "gold.mod", GS_ALL },
  { "gold.it", GS_ALL }, { "gold.s3m", GS_ALL }, { "gold.xm", GS_ALL },
  { "gold_cut.mp3", GS_ALL },
  { "short_4fr_lsf.mp3", GS_NEW }, { "vorbis_cut.ogg", GS_NEW },
  { "mux_vs.ogg", GS_NEW }, { "theora_vorbis_opus.ogv", GS_NEW },
  { "opus_speech.webm", GS_NEW }, { "s24_51.flac", GS_NEW },
  { "tone_stereo.ogg", GS_NEW }, { "vb_m.ogg", GS_NEW }, { "vb_l.ogg", GS_NEW },
  { "op_m.opus", GS_NEW }, { "op_l.opus", GS_NEW }, { "mp_l.mp3", GS_NEW },
  { "op_sp.opus", GS_NEW }
};

static const struct { const char * name;  int level; } COVER[] = {
  { "op_silk.opus", 18 }, { "op_cut.opus", 17 },
  { "celt_st_96k_60ms.opus", 17 }, { "hyb_mono_40k.opus", 17 },
  { "flooralt.ogg", 17 }, { "chain_cont.ogg", 16 }, { "th_flac.ogv", 17 },
  { "fl_id3.flac", 10 }, { "fl_192.flac", 10 }, { "mp_crc.mp3", 3 },
  { "ww34.wem", 8 }, { "ww38.wem", 8 }, { "ww44.wem", 8 }, { "ww48x.wem", 8 },
  { "ww56.wem", 8 }, { "ww62.wem", 8 }, { "wwogg.wem", 8 }, { "wwop6.wem", 8 },
  { "wwbank.bnk", 8 }, { "wwpack.pck", 8 }, { "sx_rep.spx", 8 }
};

static const struct {
  const char * name, * a, * b;  int kind;  sz size;
} GEN[] = {
  { "vb_m.ogg", "tiny.ogg", "silence.ogg", GG_CHAIN, 100000 },
  { "vb_l.ogg", "tiny.ogg", "silence.ogg", GG_CHAIN, 270000 },
  { "op_m.opus", "gold_celt.opus", "silence_st_64k.opus", GG_EXTEND, 100000 },
  { "op_l.opus", "gold_celt.opus", "silence_st_64k.opus", GG_EXTEND, 270000 },
  { "mp_l.mp3", "lsf22_mono.mp3", NULL, GG_ID3, 270000 },
  { "op_sp.opus", "silence_st_64k.opus", "sp_nb.spx", GG_CAT, 0 },
  { "op_silk.opus", "silk_mono_16k.opus", NULL, GG_HEAD, 10000 },
  { "op_cut.opus", "opus_cut.opus", NULL, GG_HEAD, 12000 },
  { "fl_id3.flac", "id3_tags_st.flac", NULL, GG_CUT, 12000 },
  { "fl_192.flac", "b192_lpc32.flac", NULL, GG_CUT, 12000 },
  { "mp_crc.mp3", "crc_lr48k.mp3", NULL, GG_CUT, 8000 },
  { "sx_rep.spx", "sp_nb.spx", "sp_nb.spx", GG_EXTEND, 12000 }
};

static const struct { int tag;  const char * in, * pre; } FILL[] = {
  { GT_VORBIS, "tiny.ogg", "vb" }, { GT_OPUS, "gold_celt.opus", "op" },
  { GT_SPEEX, "sp_wb.spx", "sx" }, { GT_MP3, "m25_8k.mp3", "mp" },
  { GT_MP2, "gold.mp2", "lt" }, { GT_FLAC, "mono8_ff12.flac", "fl" },
  { GT_MOD, "gold.mod", "md" }, { GT_SMP, "gold.mod", "sm" },
  { GT_S16, "gold.it", "sw" }, { GT_ST, "gold.it", "ih" }
};

typedef struct { int n, bad;  u32 v[GI_MAX]; } gids;

static void gid_add(gids * s, int t, int v) {
  u32 x = (u32) t << 16 | ((u32) v & 0xFFFFu);
  int i;
  Fi(s->n, if (s->v[i] == x) return);
  if (s->n < GI_MAX) s->v[s->n++] = x;
  else s->bad = 1;
}

static int gid_has(const gids * s, u32 x) {
  int i;
  Fi(s->n, if (s->v[i] == x) return 1);
  return 0;
}

static int gid_new(const gids * have, const gids * s) {
  int i;
  Fi(s->n, if (!gid_has(have, s->v[i])) return 1);
  return 0;
}

static void gid_merge(gids * have, const gids * s) {
  int i;
  Fi(s->n, gid_add(have, (int) (s->v[i] >> 16), (int) (s->v[i] & 0xFFFFu)));
}

static int tier4(uint64_t n) {
  return n < 16384 ? 0 : n < 65536 ? 1 : n < GZ_BIG ? 2 : 3;
}

static int vb_family(int id) {
  vb_tune t;
  memset(&t, 0, sizeof t);
  vb_config_tune(id, &t);
  return t.x & VB_TX_ACM ? VF_ACM : t.x4 & VB_T4_XC ? VF_XC
       : t.x3 & VB_T3_ZC ? VF_ZC : VF_CM;
}

static int rep_arcs(int c, int id, sz n) {
  return c == OGG_VORBIS ? n % 3 == 2
       : c == OGG_SPEEX ? n == 2 : (int) n == opus_config_arcs(id) + 1;
}

static void ids_ogg(const u8 * b, sz n, const arc_head * h, gids * s) {
  int t = h->b & ARC_FSPEEX ? GT_SPEEX : h->b & ARC_FOPUS ? GT_OPUS : GT_VORBIS;
  int id = h->a + (t == GT_SPEEX ? SPX_CFG0 : t == GT_OPUS ? OM_CFG0 : VB_CFG0);
  int c = t == GT_SPEEX ? OGG_SPEEX : t == GT_OPUS ? OGG_OPUS : OGG_VORBIS;
  blr_file * f;
  archive a;
  ogg_ext x;
  sz own;
  int i;
  gid_add(s, t, id);
  if (t == GT_OPUS) gid_add(s, GT_OPT, tier4(h->size));
  if (t == GT_VORBIS) gid_add(s, GT_VBT, vb_family(id) << 2 | tier4(h->size));
  if (h->b & ARC_FGAPS) gid_add(s, GT_OGG, 4);
  f = bf_memory(b, n);
  arc_read(&a, f);
  own = a.n - (h->b & ARC_FGAPS ? 1 : 0) - (h->b & ARC_FEXT ? 1 : 0);
  if (h->b & ARC_FEXT)
    ogg_ext_load(&x, a.s[a.n - 1].file, a.s[a.n - 1].off, a.s[a.n - 1].len,
                 (sz) a.size);
  else ogg_ext_none(&x);
  Fi(2, if (x.flags >> i & 1) gid_add(s, GT_OGG, 1 << i));
  for (i = 1; i < x.nsec; i++) {
    int k = x.sec[i].codec;
    own -= x.sec[i].narc;
    gid_add(s, GT_SEC, k);
    if (k == OGG_SPEEX) gid_add(s, GT_SPEEX, SPX_CFG0 + x.sec[i].cfg);
    else gid_add(s, GT_VORBIS, VB_CFG0 + x.sec[i].cfg);
    if (rep_arcs(k, 0, x.sec[i].narc)) gid_add(s, GT_REP, k << 4);
  }
  if (rep_arcs(c, id, own)) gid_add(s, GT_REP, c);
  ogg_ext_free(&x);  arc_free(&a);  bf_close(f);
}

static void ids_arc(const u8 * b, sz n, gids * s, int depth);

static void ids_piece(const u8 * b, sz n, gids * s, int depth) {
  arc_head h;
  uint64_t raw, rcn;
  sz ph;
  if (arc_head_get(b, n, &h) || h.kind != ARC_KMKVP || n - h.len < GP_EXT) {
    s->bad = 1;  return;
  }
  gid_add(s, GT_KIND, h.kind);  gid_add(s, GT_MKV, h.a);
  ph = h.len + GP_EXT;
  raw = rd64le(b + h.len + 1);  rcn = rd64le(b + h.len + 9);
  if (raw > n - ph || rcn > n - ph - raw) { s->bad = 1;  return; }
  if (b[h.len] & GP_INNER)
    ids_arc(b + ph + (sz) (raw + rcn), n - ph - (sz) (raw + rcn), s, depth + 1);
}

static void ids_wem(const u8 * b, sz n, const arc_head * h, gids * s,
                    int depth) {
  uint64_t raw, rcn;
  sz ph = h->len + GP_EXT;
  gid_add(s, GT_WEM, h->a << 4 | (h->b & (WEM_FMOD | WEM_FST)));
  if (n < ph || (raw = rd64le(b + h->len + 1)) > n - ph ||
      (rcn = rd64le(b + h->len + 9)) > n - ph - raw) {
    s->bad = 1;  return;
  }
  ids_arc(b + ph + (sz) (raw + rcn), n - ph - (sz) (raw + rcn), s, depth + 1);
}

static void ids_bnk(const u8 * b, sz n, sz at, gids * s, int depth) {
  uint64_t len, raw, rcn;
  while (at < n) {
    if (n - at < 8 + GB_EXT || (len = rd64le(b + at)) > n - at - 8 ||
        len < GB_EXT || (raw = rd64le(b + at + 17)) > len - GB_EXT ||
        (rcn = rd64le(b + at + 25)) > len - GB_EXT - raw) {
      s->bad = 1;  return;
    }
    if (b[at + 8])
      ids_arc(b + at + 8 + GB_EXT + (sz) (raw + rcn),
              (sz) (len - GB_EXT - raw - rcn), s, depth + 1);
    at += 8 + (sz) len;
  }
}

static sz ids_nested(const u8 * b, sz n, sz at, gids * s, int depth,
                     int piece) {
  uint64_t len;
  if (n - at < 8 || (len = rd64le(b + at)) > n - at - 8) {
    s->bad = 1;  return n;
  }
  if (piece) ids_piece(b + at + 8, (sz) len, s, depth + 1);
  else ids_arc(b + at + 8, (sz) len, s, depth + 1);
  return at + 8 + (sz) len;
}

static void ids_arc(const u8 * b, sz n, gids * s, int depth) {
  arc_head h;
  sz at;
  int i;
  if (depth > 4 || arc_head_get(b, n, &h)) { s->bad = 1;  return; }
  gid_add(s, GT_KIND, h.kind);
  at = h.len;
  switch (h.kind) {
  case ARC_KOGG: ids_ogg(b, n, &h, s);  break;
  case ARC_KMP3:
    if (h.a == L12_ENGINE) { gid_add(s, GT_MP2, h.b);  break; }
    gid_add(s, GT_MP3E, h.a);
    gid_add(s, GT_MP3, MP_CFG0 + h.b);
    if (h.a == GM_Z) gid_add(s, GT_MP3Z, h.size >= GZ_BIG);
    break;
  case ARC_KFLAC:
    gid_add(s, GT_FLAC, FLAC_CFG0 + h.a);  gid_add(s, GT_FLACK, h.b);
    break;
  case ARC_KMOD:
    gid_add(s, GT_MOD, MOD_CFG0 + h.a);
    if (n > at) gid_add(s, GT_SMP, MOD_SCFG0 + b[at]);
    break;
  case ARC_KIT: case ARC_KS3M: case ARC_KXM:
    gid_add(s, GT_SMP, MOD_SCFG0 + h.a);
    if (n - at >= 2) {
      gid_add(s, GT_S16, IT_S16C0 + b[at]);
      gid_add(s, GT_ST, IT_STC0 + b[at + 1]);
    }
    break;
  case ARC_KTHEO:
    gid_add(s, GT_THEORA, h.a);
    Fi(h.b, at = ids_nested(b, n, at, s, depth, 0));
    break;
  case ARC_KMKV:
    gid_add(s, GT_MKV, h.a);
    while (at < n) at = ids_nested(b, n, at, s, depth, 1);
    break;
  case ARC_KMKVP: ids_piece(b, n, s, depth);  break;
  case ARC_KWEM: ids_wem(b, n, &h, s, depth);  break;
  case ARC_KBNK:
    gid_add(s, GT_WEM, 0x100 | h.a);
    ids_bnk(b, n, at, s, depth);
    break;
  }
}

static void ids_expected(gids * s) {
  it_cfg c;
  int l, i, f;
  memset(s, 0, sizeof *s);
  for (l = 1; l <= BLR_NLEV; l++) {
    Fi(VC_N,
      if (vb_level_cfg(l, i, 1)) gid_add(s, GT_VORBIS, vb_level_cfg(l, i, 1));
      if (vb_level_cfg(l, i, GZ_BIG))
        gid_add(s, GT_VORBIS, vb_level_cfg(l, i, GZ_BIG)));
    Fi(OC_N,
      gid_add(s, GT_OPUS, opus_level_cfg(l, i, 1));
      gid_add(s, GT_OPUS, opus_level_cfg(l, i, GZ_BIG)));
    gid_add(s, GT_SPEEX, spx_level_cfg(l, 1));
    gid_add(s, GT_SPEEX, spx_level_cfg(l, GZ_BIG));
    gid_add(s, GT_MP3, mp3_level_cfg(l));
    gid_add(s, GT_MP2, l12_level_cfg(l, 1));
    gid_add(s, GT_MP2, l12_level_cfg(l, GZ_BIG));
    gid_add(s, GT_FLAC, flac_level_cfg(l, 1, 1));
    gid_add(s, GT_FLAC, flac_level_cfg(l, 1, SIZE_MAX));
    gid_add(s, GT_FLAC, flac_level_cfg(l, GZ_BIG, SIZE_MAX));
    gid_add(s, GT_MOD, mod_level_cfg(l));
    gid_add(s, GT_SMP, mod_level_scfg(l));
    for (f = IT_FIT; f <= IT_FXM; f++) {
      it_level(l, f, &c);
      gid_add(s, GT_SMP, c.s8);  gid_add(s, GT_S16, c.s16);
      gid_add(s, GT_ST, c.st);
    }
    gid_add(s, GT_THEORA, tm_level_cfg(l));
  }
  gid_add(s, GT_MP3E, GM_Z);  gid_add(s, GT_MP3E, GM_SYM);
  Fi(ARC_KN - 1, gid_add(s, GT_KIND, i + 1));
  gid_add(s, GT_FLACK, FLAC_NATIVE);  gid_add(s, GT_FLACK, FLAC_OGG);
  gid_add(s, GT_MKV, MKV_VORBIS);  gid_add(s, GT_MKV, MKV_OPUS);
  gid_add(s, GT_WEM, WEM_OGG << 4);  gid_add(s, GT_WEM, WEM_OPUS << 4);
  gid_add(s, GT_WEM, 0x101);  gid_add(s, GT_WEM, 0x102);
  Fi(WS_AOTUV, gid_add(s, GT_WEM, WEM_VORBIS << 4 | i));
  gid_add(s, GT_WEM, WEM_VORBIS << 4 | WEM_FMOD | WS_STD);
  gid_add(s, GT_WEM, WEM_VORBIS << 4 | WEM_FMOD | WS_AOTUV);
  gid_add(s, GT_SEC, OGG_VORBIS);  gid_add(s, GT_SEC, OGG_SPEEX);
  gid_add(s, GT_REP, OGG_VORBIS);  gid_add(s, GT_REP, OGG_OPUS);
  gid_add(s, GT_REP, OGG_SPEEX);
  gid_add(s, GT_OGG, 1);  gid_add(s, GT_OGG, 2);  gid_add(s, GT_OGG, 4);
  Fi(2, gid_add(s, GT_MP3Z, i));
  Fi(4, gid_add(s, GT_OPT, i);  gid_add(s, GT_VBT, VF_CM << 2 | i));
  Fi(2,
    gid_add(s, GT_VBT, VF_ZC << 2 | 3 * i);
    gid_add(s, GT_VBT, VF_XC << 2 | 3 * i));
}

typedef struct { const char * path;  gids * s; } gjob;

static void gquiet(void * ctx, const char * msg) { (void) ctx;  (void) msg; }

static int gop(int (* fn)(void *), void * arg) {
  blr_op o;
  int rc;
  blr_op_init(&o, 0);
  o.say = gquiet;
  rc = blr_op_run(&o, fn, arg);
  blr_op_free(&o);
  return rc;
}

static int ids_body(void * p) {
  gjob * j = p;
  sz n;
  u8 * b = slurp(j->path, &n);
  ids_arc(b, n, j->s, 0);
  xfree(b);
  return 0;
}

static int ids_of(const char * path, gids * s) {
  gjob j;
  memset(s, 0, sizeof *s);
  j.path = path;  j.s = s;
  return gop(ids_body, &j) || s->bad ? -1 : 0;
}

static int by_id(const void * a, const void * b) {
  u32 x = *(const u32 *) a, y = *(const u32 *) b;
  return x < y ? -1 : x > y;
}

static void ids_print(FILE * f, gids * s) {
  int i;
  qsort(s->v, (sz) s->n, sizeof *s->v, by_id);
  Fi(s->n, fprintf(f, "%s%s %u", i ? ", " : "", GT_NAME[s->v[i] >> 16],
                   (unsigned) (s->v[i] & 0xFFFFu)));
}

typedef struct { u8 * b;  sz n, cap; } gbuf;

static void gput(gbuf * o, const u8 * p, sz n) {
  o->b = xgrow(o->b, &o->cap, o->n + n, 1, 1 << 16);
  memcpy(o->b + o->n, p, n);  o->n += n;
}

static sz page_len(const u8 * p, sz left) {
  sz n, i;
  if (left < OGG_HDRMIN || memcmp(p, "OggS", 4)) return 0;
  n = OGG_HDRMIN + p[26];
  if (left < n) return 0;
  Fi((sz) p[26], n += p[OGG_HDRMIN + i]);
  return n <= left ? n : 0;
}

static void page_put(gbuf * o, const u8 * p, sz n, u32 k, u32 seq, uint64_t g) {
  u8 * q;
  gput(o, p, n);
  q = o->b + o->n - n;
  wr32le(q + 14, rd32le(p + 14) + k * GOLD_STEP);
  wr32le(q + 18, rd32le(p + 18) + seq);
  wr64le(q + 6, rd64le(p + 6) + g);
  ogg_crc_set(q, n);
}

static sz pages(const u8 * b, sz n, sz * off, sz * len, sz cap) {
  sz at = 0, np = 0;
  while (at < n && np < cap && (len[np] = page_len(b + at, n - at))) {
    off[np] = at;  at += len[np++];
  }
  return np;
}

static void gen_chain(gbuf * o, const u8 * b, sz n, sz size) {
  sz at, len;
  u32 k = 1;
  while (o->n < size) {
    for (at = 0; at < n && (len = page_len(b + at, n - at)); at += len)
      page_put(o, b + at, len, k, 0, 0);
    k++;
  }
}

static void gen_extend(gbuf * o, const u8 * b, sz n, sz size) {
  sz off[4096], len[4096], np = pages(b, n, off, len, ARRAY_LEN(off)), h = 0;
  sz i, r = 0, last;
  uint64_t step;
  while (h < np && !rd64le(b + off[h] + 6)) h++;
  FATAL_UNLESS(h + 1 < np, "t_suite: no audio pages to repeat");
  last = np - 1;  step = rd64le(b + off[last - 1] + 6);
  Fi(h, page_put(o, b + off[i], len[i], 1, 0, 0));
  do {
    for (i = h; i < last; i++)
      page_put(o, b + off[i], len[i], 1, (u32) (r * (last - h)), r * step);
    r++;
  } while (o->n + len[last] < size);
  page_put(o, b + off[last], len[last], 1, (u32) ((r - 1) * (last - h)),
           (r - 1) * step);
}

static void gen_id3(gbuf * o, const u8 * b, sz n, sz size) {
  u8 h[10] = { 'I', 'D', '3', 3, 0, 0, 0, 0, 0, 0 }, z[256];
  sz pad = size - n - sizeof h, i;
  Fi(4, h[6 + i] = (u8) (pad >> (21 - 7 * i) & 0x7F));
  gput(o, h, sizeof h);
  memset(z, 0, sizeof z);
  while (pad) { i = MIN(pad, sizeof z);  gput(o, z, i);  pad -= i; }
  gput(o, b, n);
}

static void gen_head(gbuf * o, const u8 * b, sz n, sz size) {
  sz at = 0, len;
  while (at < n && (len = page_len(b + at, n - at)) && at + len <= size) {
    gput(o, b + at, len);  at += len;
  }
}

static int gen_make(const char * name, const char * path) {
  gbuf o;
  u8 * a, * b = NULL;
  sz na, nb = 0;
  int i, k = -1;
  Fi((int) ARRAY_LEN(GEN), if (!strcmp(GEN[i].name, name)) k = i);
  if (k < 0) return 0;
  memset(&o, 0, sizeof o);
  a = slurp(xt_fixture(xt_data, GEN[k].a), &na);
  if (GEN[k].b) b = slurp(xt_fixture(xt_data, GEN[k].b), &nb);
  if (GEN[k].kind < GG_ID3) gput(&o, a, na);
  switch (GEN[k].kind) {
  case GG_CHAIN: gen_chain(&o, b, nb, GEN[k].size);  break;
  case GG_EXTEND: gen_extend(&o, b, nb, GEN[k].size);  break;
  case GG_ID3: gen_id3(&o, a, na, GEN[k].size);  break;
  case GG_CAT: gput(&o, b, nb);  break;
  case GG_HEAD: gen_head(&o, a, na, GEN[k].size);  break;
  case GG_CUT: gput(&o, a, MIN(na, GEN[k].size));  break;
  }
  xt_spew(path, o.b, o.n);
  xfree(o.b);  xfree(a);  xfree(b);
  return 1;
}

static const char * src_path(const char * name, const char * tmp) {
  return gen_make(name, tmp) ? tmp : xt_fixture(xt_data, name);
}

int xt_golden_ids(int argc, char ** argv) {
  int i, rc = 0;
  for (i = 0; i < argc; i++) {
    gids s;
    if (ids_of(argv[i], &s)) {
      printf("%s: unreadable\n", argv[i]);  rc = 1;  continue;
    }
    printf("%s: ", argv[i]);  ids_print(stdout, &s);  putchar('\n');
  }
  return rc;
}

typedef char gname[64];
typedef struct { gname name, src; } gent;

static gent * list_read(const char * path, int * n) {
  FILE * f = fopen(path, "r");
  char line[256];
  gent * e = NULL;
  sz cap = 0;
  *n = 0;
  if (!f) return NULL;
  while (fgets(line, sizeof line, f)) {
    e = xgrow(e, &cap, (sz) *n + 1, sizeof *e, 64);
    if (sscanf(line, "%63s %63s", e[*n].name, e[*n].src) == 2) ++*n;
  }
  fclose(f);
  return e;
}

static int same_name(const char * a, const char * b) {
  for (; *a && *b; a++, b++) {
    int x = *a >= 'a' && *a <= 'z' ? *a - 32 : *a;
    int y = *b >= 'a' && *b <= 'z' ? *b - 32 : *b;
    if (x != y) return 0;
  }
  return *a == *b;
}

static void dos_unique(const char * where, gname * name, int n) {
  char (* d)[16] = xmalloc((sz) (n ? n : 1) * sizeof *d);
  int i, j;
  Fi(n,
    xt_dos_name(name[i], d[i], sizeof d[i]);
    for (j = 0; j < i && !same_name(d[i], d[j]); j++);
    CHECK(j == i, "%s: %s and %s are both %s in 8.3 names", where, name[j],
          name[i], d[i]));
  xfree(d);
}

#ifdef GOLD_SCAN
static gname * dir_names(const char * dir, int * n) {
  DIR * d = opendir(dir);
  struct dirent * e;
  gname * v = NULL;
  sz cap = 0;
  *n = 0;
  if (!d) return NULL;
  while ((e = readdir(d)) != NULL) {
    if (e->d_name[0] == '.' || strlen(e->d_name) >= sizeof *v) continue;
    v = xgrow(v, &cap, (sz) *n + 1, sizeof *v, 64);
    strcpy(v[(*n)++], e->d_name);
  }
  closedir(d);
  return v;
}
#endif

static void dos_check(const char * dir, const gent * e, int n) {
  gname * v = xmalloc((sz) (n + 1) * sizeof *v);
  int i;
  Fi(n, strcpy(v[i], e[i].name));
  strcpy(v[n], GOLD_LIST);
  dos_unique("golden list", v, n + 1);
  xfree(v);
#ifdef GOLD_SCAN
  { static const char * const SUB[] = { "data", "regress", "golden" };
    const char * at[3];
    at[0] = xt_data;  at[1] = xt_regress;  at[2] = dir;
    Fi(3,
      int m, j;
      gname * w = dir_names(at[i], &m);
      dos_unique(SUB[i], w, m);
      if (i == 2)
        Fj(m,
          int k, hit = !strcmp(w[j], GOLD_LIST);
          Fk(n, hit |= !strcmp(w[j], e[k].name));
          CHECK(hit, "%s is in the golden directory but not in %s", w[j],
                GOLD_LIST));
      xfree(w)); }
#else
  (void) dir;
#endif
}

void xt_run_golden(void) {
  const char * out = xt_tmp("gold.out"), * log = xt_tmp("gold.log");
  const char * gin = xt_tmp("gold.in");
  char args[8192], arc[4096], dir[4096], in[4096];
  gname last;
  gids cov, exp, s;
  gent * e;
  int i, n;
  if (!xt_can_run("golden archives")) return;
  xt_section_begin("golden archives");
  if (!xt_binary || !xt_data || !xt_regress) {
    CHECK(0, "BLR, BLR_TEST_DATA and BLR_TEST_REGRESS must be set");  return;
  }
  strcpy(dir, xt_fixture(xt_regress, "golden"));
  e = list_read(xt_fixture(dir, GOLD_LIST), &n);
  CHECK(n > 0, "%s lists no golden archives", GOLD_LIST);
  dos_check(dir, e, n);
  memset(&cov, 0, sizeof cov);  last[0] = in[0] = 0;
  Fi(n,
    if (strcmp(last, e[i].src)) {
      strcpy(in, src_path(e[i].src, gin));  strcpy(last, e[i].src);
    }
    strcpy(arc, xt_fixture(dir, e[i].name));
    xt_unlink(out);
    snprintf(args, sizeof args, "d \"%s\" \"%s\"", arc, out);
    CHECK(xt_run(args, log) == 0 && xt_same_file(in, out), "%s decodes to %s",
          e[i].name, e[i].src);
    CHECK(!ids_of(arc, &s), "%s: cannot read its configuration ids", e[i].name);
    gid_merge(&cov, &s));
  ids_expected(&exp);
  CHECK(!exp.bad && !cov.bad, "too many configuration ids for the table");
  Fi(exp.n,
    CHECK(gid_has(&cov, exp.v[i]), "no golden archive has %s %u",
          GT_NAME[exp.v[i] >> 16], (unsigned) (exp.v[i] & 0xFFFFu)));
  xfree(e);
  xt_unlink(out);  xt_unlink(log);  xt_unlink(gin);
}

typedef struct { int tag, id;  const char * in, * out; } fjob;

static int fill_body(void * p) {
  fjob * j = p;
  ogg_cfgs c;
  it_cfg ic;
  sz n;
  u8 * b = slurp(j->in, &n);
  arc_sum_set(crc32c(0, b, n));
  xfree(b);
  switch (j->tag) {
  case GT_VORBIS: vb_pack(j->in, j->out, j->id);  return 0;
  case GT_OPUS: return opus_pack(j->in, j->out, j->id);
  case GT_SPEEX:
    memset(&c, 0, sizeof c);  c.speex = j->id;
    spx_pack(j->in, j->out, &c);
    return 0;
  case GT_MP3: return mp3_pack(j->in, j->out, j->id);
  case GT_MP2: return l12_pack(j->in, j->out, j->id);
  case GT_FLAC: return flac_pack(j->in, j->out, j->id);
  case GT_MOD: return mod_pack(j->in, j->out, j->id, mod_level_scfg(1), 0);
  case GT_SMP: return mod_pack(j->in, j->out, mod_level_cfg(1), j->id, 0);
  case GT_S16: case GT_ST:
    it_level(1, IT_FIT, &ic);
    if (j->tag == GT_S16) ic.s16 = j->id;
    else ic.st = j->id;
    return it_pack(j->in, j->out, &ic, IT_FIT);
  }
  return BLR_EXIT_INTERNAL;
}

typedef struct {
  const char * dir, * arc, * out, * log;  FILE * lst;  gids * cov;
} gw;

static int keep(gw * w, const char * name, const char * src, const char * in,
                gids * s) {
  char args[8192], path[4096];
  sz n;
  u8 * b;
  xt_unlink(w->out);
  snprintf(args, sizeof args, "d \"%s\" \"%s\"", w->arc, w->out);
  if (xt_run(args, w->log) || !xt_same_file(in, w->out)) {
    fprintf(stderr, "t_suite: %s does not decode to %s\n", name, src);
    return 1;
  }
  snprintf(path, sizeof path, "%s/%s", w->dir, name);
  b = slurp(w->arc, &n);
  xt_spew(path, b, n);
  xfree(b);
  fprintf(w->lst, "%s %s\n", name, src);
  gid_merge(w->cov, s);
  printf("%-28s %7lu  ", name, (unsigned long) n);  ids_print(stdout, s);
  putchar('\n');
  return 0;
}

static int fill_find(int tag) {
  int i;
  Fi((int) ARRAY_LEN(FILL), if (FILL[i].tag == tag) return i);
  return -1;
}

static int write_fill(gw * w, const gids * exp, const char * gin) {
  char name[64];
  int i, bad = 0;
  Fi(exp->n,
    u32 x = exp->v[i];
    int t = (int) (x >> 16), id = (int) (x & 0xFFFFu), k = fill_find(t);
    fjob j;
    gids s;
    if (gid_has(w->cov, x)) continue;
    if (k < 0) {
      fprintf(stderr, "t_suite: no golden archive has %s %d\n", GT_NAME[t], id);
      bad = 1;  continue;
    }
    j.tag = t;  j.id = id;  j.in = src_path(FILL[k].in, gin);  j.out = w->arc;
    snprintf(name, sizeof name, "%s%d.blr", FILL[k].pre, id);
    if (gop(fill_body, &j) || ids_of(w->arc, &s) || !gid_has(&s, x) ||
        keep(w, name, FILL[k].in, j.in, &s)) {
      fprintf(stderr, "t_suite: cannot write %s\n", name);
      bad = 1;
    });
  return bad;
}

static int write_src(gw * w, const char * src, int mode, int lo, int hi,
                     const char * gin) {
  char args[8192], name[96], in[4096];
  gids seen[BLR_NLEV], s;
  int l, k, ns = 0, fresh;
  strcpy(in, src_path(src, gin));
  for (l = lo; l <= hi; l++) {
    snprintf(args, sizeof args, "-n -%d e \"%s\" \"%s\"", l, in, w->arc);
    if (xt_run(args, w->log) || ids_of(w->arc, &s)) {
      fprintf(stderr, "t_suite: %s -%d does not encode\n", src, l);
      return 1;
    }
    fresh = mode == GS_NEW ? gid_new(w->cov, &s) : 1;
    if (mode == GS_ALL) {
      Fk(ns, if (seen[k].n == s.n && !gid_new(seen + k, &s)) fresh = 0);
      if (fresh) seen[ns++] = s;
    }
    snprintf(name, sizeof name, "%s.%02d.blr", src, l);
    if (fresh && keep(w, name, src, in, &s)) return 1;
  }
  return 0;
}

int xt_write_golden(void) {
  const char * gin = xt_tmp("gw.in");
  char path[8192], dir[4096];
  gids cov, exp;
  gw w;
  int i, bad = 0;
  if (!xt_binary || !xt_data || !xt_regress) {
    fprintf(stderr, "t_suite: BLR, BLR_TEST_DATA and BLR_TEST_REGRESS "
                    "must be set\n");
    return 2;
  }
  snprintf(dir, sizeof dir, "%s/golden", xt_regress);
  snprintf(path, sizeof path, "%s/%s", dir, GOLD_LIST);
  w.dir = dir;  w.arc = xt_tmp("gw.blr");  w.out = xt_tmp("gw.out");
  w.log = xt_tmp("gw.log");  w.cov = &cov;
  if (!(w.lst = fopen(path, "w"))) {
    fprintf(stderr, "t_suite: cannot write %s\n", path);  return 2;
  }
  memset(&cov, 0, sizeof cov);
  for (i = 0; i < (int) ARRAY_LEN(SRC) && !bad; i++)
    bad = write_src(&w, SRC[i].name, SRC[i].mode, 1, BLR_NLEV, gin);
  for (i = 0; i < (int) ARRAY_LEN(COVER) && !bad; i++)
    bad = write_src(&w, COVER[i].name, GS_ALL, COVER[i].level, COVER[i].level,
                    gin);
  ids_expected(&exp);
  qsort(exp.v, (sz) exp.n, sizeof *exp.v, by_id);
  if (!bad) bad = write_fill(&w, &exp, gin);
  fclose(w.lst);
  xt_unlink(w.arc);  xt_unlink(w.out);  xt_unlink(w.log);  xt_unlink(gin);
  return bad;
}

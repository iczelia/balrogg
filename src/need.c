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
#include "sys/file.h"
#include "fmt/arc.h"
#include "fmt/mkv.h"
#include "vorbis/vorbis.h"
#include "opus/opus.h"
#include "speex/speex.h"
#include "mp3/mp3.h"
#include "mp3/l12.h"
#include "mod/mod.h"
#include "it/it.h"
#include "flac/flac.h"
#include "fmt/ogg.h"
#include "theora/model.h"

#include <stdio.h>
#include <string.h>

#define MIB ((uint64_t) 1 << 20)
#define SCANB ((sz) 1 << 16)
#define NSTR 16
#define NVID 4
#define VB_ROOM1 ((uint64_t) 65536 + 16 * 8192)
#define OGG_PAGE1 2048
#define OGG_PKT1 64
#define TH_NFMAX ((uint64_t) 1 << 20)
#define TH_FRAG1 ((uint64_t) 120 * 68 * 6)
#define TH_REC 4
#define MKV_EXTRA (40 * MIB)
#define REP_FIX (4 * MIB)
#define REP_RING (4 * MIB)
#define WEM_HELD 3
#define WEM_EXT 17

typedef struct { short cfg;  u16 enc, dec; } nrow;

static const nrow VB[] = {
  { 109, 49, 46 }, { 110, 52, 49 }, { 111, 52, 49 }, { 112, 59, 56 },
  { 113, 65, 62 }, { 126, 49, 45 }, { 130, 50, 46 }, { 131, 54, 49 },
  { 132, 53, 49 }, { 133, 61, 56 }, { 134, 65, 62 }, { 139, 54, 51 },
  { 141, 62, 58 }, { 142, 69, 64 }, { 154, 51, 47 }, { 171, 115, 113 },
  { 172, 115, 113 }, { 173, 115, 113 }, { 174, 130, 126 }, { 176, 113, 109 },
  { 191, 113, 111 }, { 192, 116, 113 }, { 193, 61, 57 }, { 194, 68, 65 },
  { 195, 70, 66 }, { 196, 125, 121 }, { 197, 129, 126 }, { -1, 130, 126 }
};

static const nrow OP[] = {
  { 200, 45, 47 }, { 245, 26, 29 }, { 248, 42, 44 }, { 255, 42, 44 },
  { 257, 42, 44 }, { 258, 27, 29 }, { 260, 42, 44 }, { 263, 42, 44 },
  { 272, 43, 46 }, { 287, 43, 46 }, { 288, 93, 96 }, { 295, 43, 46 },
  { 296, 93, 96 }, { 297, 93, 96 }, { 298, 93, 96 }, { 299, 93, 96 },
  { 301, 93, 96 }, { 307, 93, 96 }, { 312, 43, 46 }, { 313, 43, 46 },
  { 314, 43, 46 }, { 315, 43, 46 }, { 322, 95, 96 }, { 328, 43, 46 },
  { 330, 93, 96 }, { 332, 93, 96 }, { 333, 93, 96 }, { 335, 95, 96 },
  { 336, 42, 45 }, { 339, 43, 46 }, { 342, 67, 63 }, { 344, 132, 134 },
  { 358, 217, 220 }, { 362, 218, 221 }, { 365, 45, 47 }, { 372, 22, 19 },
  { 373, 23, 19 }, { 374, 23, 22 }, { 375, 23, 22 }, { 377, 23, 22 },
  { 378, 24, 22 }, { 380, 53, 55 }, { 381, 47, 50 }, { 382, 66, 70 },
  { 383, 66, 70 }, { 384, 66, 70 }, { 385, 66, 70 }, { 386, 24, 26 },
  { 392, 98, 100 }, { 393, 98, 100 }, { 394, 98, 100 }, { 401, 55, 51 },
  { 402, 55, 50 }, { 403, 55, 50 }, { 404, 55, 51 }, { -1, 218, 221 }
};

static const nrow SP[] = { { -1, 9, 8 } };
static const nrow MP[] = {
  { 405, 36, 17 }, { 445, 55, 17 }, { -1, 11, 11 }
};
static const nrow L2[] = { { -1, 11, 12 } };
static const nrow FL[] = { { -1, 19, 20 } };
static const nrow TH[] = {
  { 1, 18, 18 }, { 2, 18, 18 }, { 3, 23, 23 }, { 4, 23, 23 }, { 5, 24, 24 },
  { 6, 24, 24 }, { -1, 24, 24 }
};
static const nrow MD[] = {
  { F_MOD, 12, 13 }, { F_S3M, 15, 15 }, { F_XM, 27, 26 }, { -1, 18, 18 }
};
static const u8 MDK[] = { 0, 0, 0, 0, 4, 18, 8, 8 };

#define ROW(t, c) nfind(t, ARRAY_LEN(t), c)

static const nrow * nfind(const nrow * t, sz n, int cfg) {
  sz i;
  Fi(n - 1, if (t[i].cfg == cfg) return t + i);
  return t + n - 1;
}

typedef struct { u32 serial;  int kind, npk;  uint64_t cur; } ostr;

enum { S_OTHER, S_VORBIS, S_THEORA };

static uint64_t th_frags(const u8 * b, sz n, uint64_t len) {
  uint64_t mbs, f;
  int pf;
  if (n < 42) return 0;
  mbs = (uint64_t) (b[10] << 8 | b[11]) * (uint64_t) (b[12] << 8 | b[13]);
  pf = b[41] >> 3 & 3;
  f = mbs * (pf == 3 ? 12 : pf == 2 ? 8 : 6);
  return f > MIN(TH_NFMAX, 4096 + 2 * len) ? 0 : f;
}

static void top_frag(uint64_t * t, uint64_t f) {
  int i, k = 0;
  Fi(NVID, if (t[i] < t[k]) k = i);
  if (f > t[k]) t[k] = f;
}

static void scan_page(blr_plan * s, ostr * st, int * ns, uint64_t * vf,
                      const u8 * p, sz nseg) {
  const u8 * body = p + OGG_HDRMIN + nseg;
  u32 serial = rd32le(p + 14);
  ostr * o = NULL;
  sz i;
  Fi((sz) *ns, if (st[i].serial == serial) o = st + i);
  if (p[5] & 2 || !o) {
    o = *ns < NSTR ? st + (*ns)++ : st + serial % NSTR;
    o->serial = serial;  o->npk = 0;  o->cur = 0;  o->kind = S_OTHER;
    if (nseg && p[OGG_HDRMIN] >= 7 && !memcmp(body, "\001vorbis", 7))
      o->kind = S_VORBIS;
    if (nseg && !memcmp(body, "\200theora", 7)) {
      o->kind = S_THEORA;
      top_frag(vf, th_frags(body, p[OGG_HDRMIN], s->in));
    }
  }
  s->pg++;
  Fi(nseg,
    o->cur += p[OGG_HDRMIN + i];
    if (p[OGG_HDRMIN + i] < 255) {
      if (o->kind == S_VORBIS && o->npk == 2)
        s->room += 65536 + 16 * o->cur;
      if (o->kind == S_THEORA) s->pmax = MAX(s->pmax, o->cur);
      o->npk++;  s->pk++;  o->cur = 0;
    });
}

static void scan(const char * path, blr_plan * s) {
  ostr st[NSTR];
  uint64_t vf[NVID];
  FILE * f;
  u8 * b;
  sz n = 0, at = 0, got;
  int ns = 0, i;
  memset(vf, 0, sizeof vf);
  if (blr_vfind(path) || !(f = fopen(path, "rb"))) return;
  b = xmalloc(SCANB);
  for (;;) {
    sz left = n - at, hl, pl = 0, k;
    if (left >= OGG_HDRMIN && (memcmp(b + at, "OggS", 4) || b[at + 4])) {
      at++;  continue;
    }
    if (left >= OGG_HDRMIN && left >= (hl = OGG_HDRMIN + b[at + 26])) {
      for (k = OGG_HDRMIN; k < hl; k++) pl += b[at + k];
      if (left >= hl + pl) {
        scan_page(s, st, &ns, vf, b + at, b[at + 26]);
        at += hl + pl;  continue;
      }
    }
    memmove(b, b + at, left);  n = left;  at = 0;
    if (!(got = fread(b + n, 1, SCANB - n, f))) break;
    n += got;
  }
  fclose(f);  xfree(b);
  Fi(NVID, s->frag += vf[i]);
  s->scanned = 1;
}

static uint64_t ncfg(int fmt, int cfg, int dec, uint64_t n,
                     const blr_plan * s) {
  uint64_t room = s && s->room ? s->room : VB_ROOM1,
           pg = s && s->scanned ? s->pg : n / OGG_PAGE1 + 2,
           pk = s && s->scanned ? s->pk : n / OGG_PKT1 + 2,
           rep = REP_FIX + MIN(2 * n, REP_RING);
  const nrow * r;
  switch (fmt) {
  case F_VORBIS:
    r = ROW(VB, cfg);
    return rep + (dec ? r->dec * MIB + 15 * room
                      : r->enc * MIB + 25 * room + n / 32);
  case F_OPUS:
    r = ROW(OP, cfg);
    return rep + n / 8 + (dec ? r->dec * MIB + 48 * pg
                              : r->enc * MIB + 48 * (pk + pg));
  case F_SPEEX:
    r = ROW(SP, cfg);
    return rep + (dec ? r->dec : r->enc) * MIB + n / 64;
  case F_MP3: r = ROW(MP, cfg);  break;
  case F_MP2: r = ROW(L2, cfg);  break;
  case F_FLAC: r = ROW(FL, cfg);  break;
  case F_MOD: case F_IT: case F_S3M: case F_XM:
    r = ROW(MD, fmt);
    return (dec ? r->dec : r->enc) * MIB + MDK[fmt] * n;
  default: return 0;
  }
  return (dec ? r->dec : r->enc) * MIB;
}

static uint64_t nvideo(int cfg, uint64_t n, const blr_plan * s) {
  uint64_t f = s && s->scanned ? s->frag : TH_FRAG1,
           m = s && s->scanned ? s->pmax : n;
  return ROW(TH, cfg)->enc * MIB + f * (cfg > TH_REC ? 450 : 160) + 28 * m;
}

static uint64_t nlevel(int fmt, int level, int dec, uint64_t n,
                       const blr_plan * s, sz top) {
  uint64_t m = 0;
  sz len = (sz) MIN(n, (uint64_t) SIZE_MAX);
  it_cfg ic;
  int i;
  switch (fmt) {
  case F_VORBIS:
    Fi(VC_N, int c = vb_level_cfg(level, i, top);
             if (c) m = MAX(m, ncfg(fmt, c, dec, n, s)));
    return m;
  case F_OPUS:
    Fi(OC_N, m = MAX(m, ncfg(fmt, opus_level_cfg(level, i, top), dec, n, s)));
    return m;
  case F_SPEEX: return ncfg(fmt, spx_level_cfg(level, top), dec, n, s);
  case F_MP3: return ncfg(fmt, mp3_level_cfg(level), dec, n, s);
  case F_MP2: return ncfg(fmt, l12_level_cfg(level, top), dec, n, s);
  case F_FLAC:
    return ncfg(fmt, flac_level_cfg(level, len, top), dec, n, s);
  case F_MOD: return ncfg(fmt, mod_level_cfg(level), dec, n, s);
  case F_IT: case F_S3M: case F_XM:
    it_level(level, fmt == F_IT ? IT_FIT : fmt == F_S3M ? IT_FS3M : IT_FXM,
             &ic);
    return ncfg(fmt, ic.s8, dec, n, s);
  case F_MKV:
    n = MIN(n, MKV_PIECE);
    return MAX(nlevel(F_VORBIS, level, dec, n, NULL, SIZE_MAX),
               nlevel(F_OPUS, level, dec, n, NULL, SIZE_MAX)) + MKV_EXTRA;
  case F_THEORA:
    m = MAX(nlevel(F_VORBIS, level, dec, n, s, SIZE_MAX),
            nlevel(F_SPEEX, level, dec, n, s, SIZE_MAX));
    m = MAX(m, nlevel(F_FLAC, level, dec, n, s, SIZE_MAX));
    return MAX(m, nvideo(tm_level_cfg(level), n, s)) + 2 * n;
  case F_WEM:
    return MAX(nlevel(F_VORBIS, level, dec, n, NULL, top),
               nlevel(F_OPUS, level, dec, n, NULL, top)) + WEM_HELD * n;
  case F_BNK:
    return MAX(nlevel(F_WEM, level, dec, n, NULL, 0),
               nlevel(F_WEM, level, dec, n, NULL, SIZE_MAX));
  }
  return 0;
}

static const char * const FMT_NAME[] = {
  "unknown", "Ogg Vorbis", "Ogg Opus", "MP3", "MOD", "IT", "S3M", "XM",
  "Matroska", "FLAC", "MP1 or MP2", "Ogg Theora", "Ogg Speex", "Wwise",
  "Wwise bank"
};

const char * blr_fmt_name(int fmt) {
  return fmt > 0 && fmt < (int) ARRAY_LEN(FMT_NAME) ? FMT_NAME[fmt]
                                                    : "unknown";
}

static int arc_fmt(const arc_head * h) {
  switch (h->kind) {
  case ARC_KOGG:
    return h->b & ARC_FSPEEX ? F_SPEEX : h->b & ARC_FOPUS ? F_OPUS : F_VORBIS;
  case ARC_KMP3: return h->a == L12_ENGINE ? F_MP2 : F_MP3;
  case ARC_KMOD: return F_MOD;
  case ARC_KIT: return F_IT;
  case ARC_KS3M: return F_S3M;
  case ARC_KXM: return F_XM;
  case ARC_KMKV: case ARC_KMKVP: return F_MKV;
  case ARC_KFLAC: return F_FLAC;
  case ARC_KTHEO: return F_THEORA;
  case ARC_KWEM: return F_WEM;
  case ARC_KBNK: return F_BNK;
  }
  return F_UNKNOWN;
}

static int peek_at(const char * path, uint64_t at, u8 * b, sz n) {
  FILE * f = fopen(path, "rb");
  sz got = 0;
  if (!f) return 0;
  if (!blr_fseek(f, (int64_t) at, SEEK_SET)) got = fread(b, 1, n, f);
  fclose(f);
  return (int) got;
}

static int head_at(const char * path, uint64_t at, arc_head * h) {
  u8 b[ARC_HDRMAX];
  int n = peek_at(path, at, b, sizeof b);
  return n > 0 && !arc_head_get(b, (sz) n, h);
}

static int arc_cfg(const arc_head * h) {
  switch (h->kind) {
  case ARC_KOGG:
    return h->a + (h->b & ARC_FSPEEX ? SPX_CFG0 : h->b & ARC_FOPUS ? OM_CFG0
                                                                   : VB_CFG0);
  case ARC_KMP3: return h->a == L12_ENGINE ? h->b : MP_CFG0 + h->b;
  case ARC_KMOD: return MOD_CFG0 + h->a;
  case ARC_KIT: case ARC_KS3M: case ARC_KXM: return MOD_SCFG0 + h->a;
  case ARC_KFLAC: return FLAC_CFG0 + h->a;
  case ARC_KTHEO: return h->a;
  }
  return 0;
}

static int piece_in(const char * path, uint64_t at, uint64_t len,
                    arc_head * in) {
  u8 b[MKVP_MAX];
  arc_head a;
  uint64_t raw, rcn;
  int n = peek_at(path, at, b, sizeof b);
  if (n <= 0 || arc_head_get(b, (sz) n, &a) || a.kind != ARC_KMKVP ||
      (sz) n < a.len + MKVP_EXT_LEN || !(b[a.len] & MKVP_INNER))
    return 0;
  raw = rd64le(b + a.len + 1);  rcn = rd64le(b + a.len + 9);
  at += a.len + MKVP_EXT_LEN;
  if (at > len || raw > len - at || rcn > len - at - raw) return 0;
  return head_at(path, at + raw + rcn, in) && in->kind == ARC_KOGG;
}

static int wem_in(const char * path, const arc_head * h, uint64_t len,
                  arc_head * in) {
  u8 b[WEM_EXT];
  uint64_t at = h->len + WEM_EXT, raw, rcn;
  if (peek_at(path, h->len, b, WEM_EXT) != WEM_EXT) return 0;
  raw = rd64le(b + 1);  rcn = rd64le(b + 9);
  if (at > len || raw > len - at || rcn > len - at - raw) return 0;
  return head_at(path, at + raw + rcn, in) && in->kind == ARC_KOGG;
}

static uint64_t theora_dec(const char * path, const arc_head * h,
                           uint64_t len, const blr_plan * s) {
  uint64_t at = h->len, m = nvideo(h->a, h->size, s), held = 0;
  u8 b[8];
  arc_head in;
  int i;
  Fi(h->b,
    if (at > len || len - at < 8 || peek_at(path, at, b, 8) != 8) break;
    at += 8;
    if (!head_at(path, at, &in)) break;
    m = MAX(m, ncfg(arc_fmt(&in), arc_cfg(&in), 1, in.size, s) + in.size);
    held += in.size;  at += rd64le(b));
  return m + held + h->size / 8;
}

int blr_plan_arc(const char * arc, const blr_plan * from, blr_plan * p) {
  arc_head h, in;
  uint64_t n = 0;
  u8 x;
  memset(p, 0, sizeof *p);
  if (arc_peek(arc, &h) || bf_peek(arc, &x, 0, &n) < 0) return 0;
  if (from) {
    p->scanned = from->scanned;  p->pk = from->pk;  p->pg = from->pg;
    p->room = from->room;  p->frag = from->frag;  p->pmax = from->pmax;
  }
  p->fmt = arc_fmt(&h);  p->stored = h.kind == ARC_KSTORE;
  p->cfg = arc_cfg(&h);
  p->in = n;  p->out = h.size;
  if (p->fmt == F_THEORA) p->dec = theora_dec(arc, &h, n, p);
  else if (p->fmt == F_WEM || p->fmt == F_BNK) {
    p->cfg = 0;
    if (p->fmt == F_WEM && wem_in(arc, &h, n, &in)) {
      p->cfg = arc_cfg(&in);
      p->dec = ncfg(arc_fmt(&in), p->cfg, 1, in.size, NULL);
    } else
      p->dec = MAX(ncfg(F_VORBIS, -1, 1, h.size, NULL),
                   ncfg(F_OPUS, -1, 1, h.size, NULL));
    p->dec += WEM_HELD * h.size;
  } else if (p->fmt == F_MKV) {
    if (piece_in(arc, h.kind == ARC_KMKV ? h.len + 8 : 0, n, &in)) {
      p->cfg = arc_cfg(&in);
      p->dec = ncfg(arc_fmt(&in), p->cfg, 1, MIN(in.size, 2 * MKV_PIECE),
                    NULL) + MKV_EXTRA;
    } else
      p->dec = MAX(ROW(VB, -1)->dec, ROW(OP, -1)->dec) * MIB + MKV_EXTRA;
  } else p->dec = ncfg(p->fmt, p->cfg, 1, p->out, p);
  return 1;
}

static int has(const u8 * b, sz n, const char * w) {
  sz k = strlen(w), i;
  Fi(n >= k ? n - k + 1 : 0, if (!memcmp(b + i, w, k)) return 1);
  return 0;
}

static int mkv_codec(const char * path) {
  u8 * b = xmalloc(SCANB);
  int n = peek_at(path, 0, b, SCANB), v, o;
  v = n > 0 && has(b, (sz) n, "A_VORBIS");
  o = n > 0 && has(b, (sz) n, "A_OPUS");
  xfree(b);
  return v == o ? 0 : v ? F_VORBIS : F_OPUS;
}

void blr_plan_enc(const char * in, int level, unsigned flags, blr_plan * p) {
  uint64_t n = 0;
  int c;
  u8 x;
  memset(p, 0, sizeof *p);
  p->fmt = blr_sniff(in);
  if (bf_peek(in, &x, 0, &n) < 0) n = 0;
  p->in = p->out = n;
  if (p->fmt == F_VORBIS || p->fmt == F_OPUS || p->fmt == F_SPEEX ||
      p->fmt == F_THEORA)
    scan(in, p);
  if (p->fmt == F_MKV && (c = mkv_codec(in))) {
    uint64_t m = MIN(n, MKV_PIECE);
    p->enc = nlevel(c, level, 0, m, NULL, SIZE_MAX) + MKV_EXTRA;
    p->dec = nlevel(c, level, 1, m, NULL, SIZE_MAX) + MKV_EXTRA;
  } else {
    sz top = (sz) MIN(n, (uint64_t) SIZE_MAX);
    p->enc = nlevel(p->fmt, level, 0, n, p, top);
    p->dec = nlevel(p->fmt, level, 1, n, p, top);
  }
  if (flags & BLR_VERIFY) p->enc += p->dec + n;
}

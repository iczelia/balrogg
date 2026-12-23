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


#include "fmt/mkv.h"
#include "fmt/ogg.h"
#include "coder/rc.h"
#include "sys/crc.h"

/* ------------------------------------------------------------------ EBML */

#define ID_EBML      0x1A45DFA3u
#define ID_DOCTYPE   0x4282u
#define ID_SEGMENT   0x18538067u
#define ID_TRACKS    0x1654AE6Bu
#define ID_ENTRY     0xAEu
#define ID_NUMBER    0xD7u
#define ID_CODEC     0x86u
#define ID_PRIVATE   0x63A2u
#define ID_ENCODINGS 0x6D80u
#define ID_CLUSTER   0x1F43B675u
#define ID_SIMPLE    0xA3u
#define ID_GROUP     0xA0u
#define ID_BLOCK     0xA1u
#define ID_VOID      0xECu
#define ID_CRC32     0xBFu

/*  The width of the variable-length integer led by c, or 0.  */
static int vw(u8 c) {
  int w = 1;
  while (w <= 8 && !(c & (0x80 >> (w - 1)))) w++;
  return w <= 8 ? w : 0;
}

/*  An element ID at at, with its marker; its width, or 0.  */
static int rd_id(const u8 * b, sz n, sz at, u32 * id) {
  int w, i;
  if (at >= n || !(w = vw(b[at])) || w > 4 || n - at < (sz) w) return 0;
  *id = 0;
  for (i = 0; i < w; i++) *id = *id << 8 | b[at + (sz) i];
  return w;
}

/*  A size or number: its width, or 0; *unk when every value bit is set.  */
static int rd_num(const u8 * b, sz n, sz at, uint64_t * v, int * unk) {
  int w, i, ones;
  if (at >= n || !(w = vw(b[at])) || n - at < (sz) w) return 0;
  *v = b[at] & (0xFF >> w);
  ones = *v == (uint64_t) (0xFF >> w);
  for (i = 1; i < w; i++) {
    *v = *v << 8 | b[at + (sz) i];
    ones = ones && b[at + (sz) i] == 0xFF;
  }
  if (unk) *unk = ones;
  return w;
}

/*  The next element in [at, end): its ID, the start and end of its body.
    An element of unknown size runs to end.  */
static int element(const u8 * b, sz end, sz at, u32 * id, sz * body,
                   sz * stop, int * unk) {
  uint64_t size;
  int wi = rd_id(b, end, at, id), ws;
  if (!wi || !(ws = rd_num(b, end, at + (sz) wi, &size, unk))) return 0;
  *body = at + (sz) wi + (sz) ws;
  if (*unk) { *stop = end;  return 1; }
  if (size > end - *body) return 0;
  *stop = *body + (sz) size;
  return 1;
}

int mkv_sniff(const u8 * b, sz n) {
  u32 id;
  sz body, stop, at;
  int unk;
  if (n < 4 || rd32be(b) != ID_EBML) return 0;
  if (!element(b, n, 0, &id, &body, &stop, &unk) || unk) return 0;
  for (at = body; at < stop;) {
    sz cb, cs;
    if (!element(b, stop, at, &id, &cb, &cs, &unk) || unk) return 0;
    if (id == ID_DOCTYPE)
      return (cs - cb == 8 && !memcmp(b + cb, "matroska", 8)) ||
             (cs - cb == 4 && !memcmp(b + cb, "webm", 4));
    at = cs;
  }
  return 0;
}

static int top_level(u32 id) {
  return id == ID_CLUSTER || id == 0x1C53BB6Bu || id == 0x1254C367u ||
         id == 0x1043A770u || id == 0x1941A469u || id == 0x114D9B74u ||
         id == 0x1549A966u || id == ID_TRACKS || id == ID_EBML ||
         id == ID_SEGMENT;
}


/* -------------------------------------------------------------- the walk */

enum { W_EBML, W_SEG, W_TOP, W_CLU, W_GRP, W_DONE };

void mkv_walk_init(mkv_walk * w, uint64_t start) {
  memset(w, 0, sizeof *w);
  w->start = w->pos = start;  w->phase = W_EBML;
}

static void * w_re(mkv_walk * w, void * p, sz n) {
  void * q;
  if (!w->re) return xrealloc(p, n);
  if (!(q = w->re(p, n))) w->oom = 1;
  return q;
}

void mkv_walk_free(mkv_walk * w) {
  if (w->fr) { w->fr(w->pk);  w->fr(w->t.hdr); }
  else { xfree(w->pk);  xfree(w->t.hdr); }
  w->pk = NULL;  w->t.hdr = NULL;  w->npk = w->cpk = 0;
}

void mkv_walk_drop(mkv_walk * w, sz k) {
  if (k > w->npk) k = w->npk;
  if (k < w->npk) memmove(w->pk, w->pk + k, (w->npk - k) * sizeof *w->pk);
  w->npk -= k;
}

/*  An element's header at b[at] of n bytes: 1 with its ID, size and
    length, 0 when the bytes are not one, -1 when they run out first.  */
static int head(const u8 * b, sz n, sz at, u32 * id, uint64_t * size,
                int * unk, sz * hl) {
  int wi, ws;
  if (at >= n) return -1;
  if (!(wi = vw(b[at])) || wi > 4) return 0;
  if (n - at <= (sz) wi) return -1;
  if (!(ws = vw(b[at + (sz) wi]))) return 0;
  if (n - at < (sz) (wi + ws)) return -1;
  rd_id(b, n, at, id);
  rd_num(b, n, at + (sz) wi, size, unk);
  *hl = (sz) (wi + ws);
  return 1;
}

static int cluster_child(u32 id) {
  return id == 0xE7u || id == 0x5854u || id == 0xA7u || id == 0xABu ||
         id == ID_SIMPLE || id == ID_GROUP || id == 0xAFu || id == ID_VOID ||
         id == ID_CRC32;
}

static int w_need(mkv_walk * w, uint64_t at, sz n) {
  w->need_at = at;  w->need_n = n;
  return MKV_W_NEED;
}

static int w_bad(mkv_walk * w, const char * why) {
  w->why = why;
  return MKV_W_BAD;
}

/*  The file's elements end at end.  */
static int w_done(mkv_walk * w, uint64_t end) {
  if (!w->ready)
    return w_bad(w, !w->found ? "no Vorbis or Opus track"
                              : "the file ends before its first cluster");
  w->end = end;  w->phase = W_DONE;
  return MKV_W_END;
}

static int w_add(mkv_walk * w, uint64_t off, sz len) {
  if (w->npk && off < w->pk[w->npk - 1].off + w->pk[w->npk - 1].len) return 0;
  if (w->npk == w->cpk) {
    sz c = w->cpk ? 2 * w->cpk : 256;
    mkv_pkt * q = w_re(w, w->pk, c * sizeof *q);
    if (!q) return 0;
    w->pk = q;  w->cpk = c;
  }
  w->pk[w->npk].off = off;  w->pk[w->npk++].len = len;
  return 1;
}

/*  The codec's headers inside CodecPrivate, at cp in the file.  */
static int heads(mkv_walk * w, const u8 * b, sz n, uint64_t cp) {
  sz at = 1, len[3], i;
  mkv_track * t = &w->t;
  if (t->codec == MKV_OPUS) {
    if (n < 19 || memcmp(b, "OpusHead", 8))
      return w_bad(w, "the Opus track's header is not an OpusHead"), 0;
    t->nh = 1;  t->hlen[0] = n;  t->hoff = cp;  t->hend = cp + n;
    if (!(t->hdr = w_re(w, NULL, n))) return w_bad(w, "out of memory"), 0;
    memcpy(t->hdr, b, n);
    return 1;
  }
  if (n < 3 || b[0] != 2)
    return w_bad(w, "the Vorbis headers are not laced"), 0;
  for (i = 0; i < 2; i++) {
    len[i] = 0;
    do {
      if (at >= n) return w_bad(w, "the Vorbis headers are cut short"), 0;
      len[i] += b[at];
    } while (b[at++] == 255);
  }
  if (len[0] + len[1] > n - at)
    return w_bad(w, "the Vorbis headers are cut short"), 0;
  len[2] = n - at - len[0] - len[1];
  if (len[0] < 30 || memcmp(b + at, "\001vorbis", 7) || len[1] < 7 ||
      memcmp(b + at + len[0], "\003vorbis", 7) || len[2] < 7 ||
      memcmp(b + at + len[0] + len[1], "\005vorbis", 7))
    return w_bad(w, "the Vorbis headers are not valid"), 0;
  t->nh = 3;
  Fi(3, t->hlen[i] = len[i]);
  t->hoff = cp + at;  t->hend = cp + n;
  if (!(t->hdr = w_re(w, NULL, n - at))) return w_bad(w, "out of memory"), 0;
  memcpy(t->hdr, b + at, n - at);
  return 1;
}

/*  The track list in b[at, end), b holding the file from base.  */
static int tracks(mkv_walk * w, const u8 * b, uint64_t base, sz at, sz end) {
  u32 id;
  sz body, stop;
  int unk;
  for (; at < end; at = stop) {
    sz cb, cs, e, cp = 0, cpn = 0;
    uint64_t num = 0;
    int codec = 0, enc = 0;
    if (!element(b, end, at, &id, &body, &stop, &unk) || unk) return 0;
    if (id != ID_ENTRY) continue;
    for (e = body; e < stop; e = cs) {
      if (!element(b, stop, e, &id, &cb, &cs, &unk) || unk) return 0;
      if (id == ID_NUMBER && cs - cb >= 1 && cs - cb <= 8) {
        sz i;
        num = 0;
        for (i = cb; i < cs; i++) num = num << 8 | b[i];
      } else if (id == ID_CODEC) {
        if (cs - cb >= 8 && !memcmp(b + cb, "A_VORBIS", 8)) codec = MKV_VORBIS;
        else if (cs - cb >= 6 && !memcmp(b + cb, "A_OPUS", 6) &&
                 (cs - cb == 6 || !b[cb + 6])) codec = MKV_OPUS;
        if (codec == MKV_VORBIS && cs - cb > 8 && b[cb + 8]) codec = 0;
      } else if (id == ID_PRIVATE) { cp = cb;  cpn = cs - cb; }
      else if (id == ID_ENCODINGS) enc = 1;
    }
    if (codec && num && !enc && cpn) {
      w->found = 1;  w->track = num;  w->t.codec = codec;
      return heads(w, b + cp, cpn, base + cp) ? 1 : -1;
    }
  }
  return 1;
}

/*  A block in [body, end) of the file, its header at w->pos: 1 when done
    with it, or what the walk returns.  */
static int w_block(mkv_walk * w, const u8 * b, uint64_t base, uint64_t lim,
                   int eof, uint64_t body, uint64_t end) {
  uint64_t track, v;
  sz n = (sz) MIN(end - body, (uint64_t) 8), at, p, e, k, count, i, total = 0;
  sz fl[256];
  int tw, lace;
  if (body + n > lim) {
    if (eof) return w_done(w, w->pos);
    return w_need(w, w->pos, (sz) (body + n - w->pos));
  }
  at = (sz) (body - base);
  if (!(tw = rd_num(b, at + n, at, &track, NULL))) return w_done(w, w->pos);
  if (track != w->track) return 1;
  if (end - body > MKV_MAXPKT || end - body < (uint64_t) tw + 3)
    return w_done(w, w->pos);
  if (end > lim) {
    if (eof) return w_done(w, w->pos);
    return w_need(w, w->pos, (sz) (end - w->pos));
  }
  e = (sz) (end - base);
  lace = b[at + (sz) tw + 2] >> 1 & 3;
  p = at + (sz) tw + 3;
  if (!lace) {
    if (!w_add(w, base + p, e - p)) return w_done(w, w->pos);
    return 1;
  }
  if (p >= e) return w_done(w, w->pos);
  count = (sz) b[p++] + 1;
  if (lace == 2) {
    if ((e - p) % count) return w_done(w, w->pos);
    Fi(count, fl[i] = (e - p) / count);
  } else if (lace == 1) {
    for (k = 0; k + 1 < count; k++) {
      fl[k] = 0;
      do {
        if (p >= e) return w_done(w, w->pos);
        fl[k] += b[p];
      } while (b[p++] == 255);
      total += fl[k];
    }
  } else {
    int64_t cur = 0;
    for (k = 0; k + 1 < count; k++) {
      int ww = rd_num(b, e, p, &v, NULL);
      if (!ww) return w_done(w, w->pos);
      if (!k) cur = (int64_t) v;
      else cur += (int64_t) v - (((int64_t) 1 << (7 * ww - 1)) - 1);
      if (cur < 0 || (uint64_t) cur > MKV_MAXPKT) return w_done(w, w->pos);
      fl[k] = (sz) cur;  p += (sz) ww;  total += fl[k];
    }
  }
  if (lace != 2) {
    if (total > e - p) return w_done(w, w->pos);
    fl[count - 1] = e - p - total;
  }
  for (i = 0; i < count; i++) {
    if (!w_add(w, base + p, fl[i])) return w_done(w, w->pos);
    p += fl[i];
  }
  return 1;
}

int mkv_walk_step(mkv_walk * w, const u8 * b, uint64_t base, sz avail,
                  int eof, uint64_t stop) {
  uint64_t lim = base + avail;
  for (;;) {
    u32 id = 0;
    uint64_t size = 0, body, end;
    int unk = 0, r;
    sz hl = 0, at;
    if (w->phase == W_DONE) return MKV_W_END;
    if (w->phase == W_GRP && w->pos >= w->grp_end) { w->phase = W_CLU;  continue; }
    if (w->phase == W_CLU && !w->clu_unk && w->pos >= w->clu_end) {
      w->phase = W_TOP;  continue;
    }
    if (w->phase >= W_TOP && !w->seg_unk && w->pos >= w->seg_end)
      return w_done(w, w->seg_end);
    if (w->ready && w->pos >= stop) return MKV_W_MORE;
    if (w->pos < base) return w_need(w, w->pos, 12);
    if (w->pos >= lim) {
      if (eof) return w_done(w, lim);
      return w_need(w, w->pos, 12);
    }
    at = (sz) (w->pos - base);
    r = head(b, avail, at, &id, &size, &unk, &hl);
    if (r < 0) {
      if (eof) return w_done(w, lim);
      return w_need(w, w->pos, 12);
    }
    if (!r) {
      if (w->phase == W_EBML) return w_bad(w, "the EBML header is not valid");
      return w_done(w, w->pos);
    }
    body = w->pos + hl;
    end = unk ? 0 : body + size;
    switch (w->phase) {
    case W_EBML:
      if (id != ID_EBML || unk || size > 4096)
        return w_bad(w, "the EBML header is not valid");
      if (end > lim) {
        if (eof) return w_bad(w, "the EBML header is cut short");
        return w_need(w, w->pos, (sz) (end - w->pos));
      }
      if (!mkv_sniff(b + at, (sz) (end - w->pos)))
        return w_bad(w, "the file is not Matroska or WebM");
      w->pos = end;  w->phase = W_SEG;
      break;
    case W_SEG:
      if (id != ID_SEGMENT)
        return w_bad(w, "no segment follows the EBML header");
      w->seg_unk = unk;  w->seg_end = end;  w->pos = body;  w->phase = W_TOP;
      break;
    case W_TOP:
      if (w->seg_unk ? (!top_level(id) && id != ID_VOID && id != ID_CRC32) ||
                       id == ID_EBML || id == ID_SEGMENT
                     : !unk && end > w->seg_end)
        return w_done(w, w->pos);
      if (id == ID_CLUSTER) {
        if (!w->found)
          return w_bad(w, "no Vorbis or Opus track precedes the clusters");
        w->ready = 1;  w->phase = W_CLU;
        w->clu_unk = unk;  w->clu_end = end;  w->pos = body;
        break;
      }
      if (unk) return w_done(w, w->pos);
      if (id == ID_TRACKS && !w->found) {
        if (size > MKV_HEADMAX) return w_bad(w, "the track list is too large");
        if (end > lim) {
          if (eof) return w_bad(w, "the track list is cut short");
          return w_need(w, w->pos, (sz) (end - w->pos));
        }
        r = tracks(w, b, base, (sz) (body - base), (sz) (end - base));
        if (r < 0) return MKV_W_BAD;
        if (!r) return w_bad(w, "the track list is not valid");
      }
      w->pos = end;
      break;
    case W_CLU:
      if (w->clu_unk && top_level(id)) { w->phase = W_TOP;  break; }
      if (unk || (w->clu_unk ? !cluster_child(id) : end > w->clu_end))
        return w_done(w, w->pos);
      if (id == ID_GROUP) {
        w->phase = W_GRP;  w->grp_end = end;  w->pos = body;
        break;
      }
      if (id == ID_SIMPLE && (r = w_block(w, b, base, lim, eof, body, end)) != 1)
        return r;
      w->pos = end;
      break;
    case W_GRP:
      if (unk || end > w->grp_end) return w_done(w, w->pos);
      if (id == ID_BLOCK && (r = w_block(w, b, base, lim, eof, body, end)) != 1)
        return r;
      w->pos = end;
      break;
    }
  }
}

uint64_t mkv_cut(const mkv_walk * w, uint64_t ps, uint64_t end, sz * np) {
  uint64_t c = ps + MKV_PIECE;
  sz i;
  if (c > end) c = end;
  if (w->found && w->t.hoff < c && c < w->t.hend) c = w->t.hend;
  for (i = 0; i < w->npk && w->pk[i].off < c; i++)
    if (w->pk[i].off + w->pk[i].len > c) c = w->pk[i].off + w->pk[i].len;
  *np = i;
  return c;
}

/* ------------------------------------------------------------ durations */

static int opus_samples(const u8 * p, sz n) {
  static const int SILK[4] = { 480, 960, 1920, 2880 };
  int cfg, fs, c, frames;
  if (!n) return 0;
  cfg = p[0] >> 3;
  fs = cfg < 12 ? SILK[cfg & 3] : cfg < 16 ? (cfg & 1 ? 960 : 480)
     : 120 << (cfg & 3);
  c = p[0] & 3;
  frames = !c ? 1 : c < 3 ? 2 : n < 2 ? 0 : p[1] & 63;
  return fs * frames;
}

typedef struct {
  int bs[2], modes, prev;
  u8 flag[64];
} vparse;

static int rbit(const u8 * b, sz n, sz pos) {
  return b[n - 1 - pos / 8] >> (7 - pos % 8) & 1;
}

static u32 rbits(const u8 * b, sz n, sz * pos, int k) {
  u32 v = 0;
  while (k--) v = v << 1 | (u32) rbit(b, n, (*pos)++);
  return v;
}

/*  The block flags of the modes, read back from the end of the setup
    header, as other Ogg tools do; 0 when they cannot be found.  */
static int vorbis_modes(vparse * v, const u8 * id, sz idn, const u8 * b,
                        sz n) {
  sz pos = 0, frame, bits = n * 8, g;
  int count = 0, last = 0, i;
  if (idn < 30) return 0;
  v->bs[0] = 1 << (id[28] & 15);  v->bs[1] = 1 << (id[28] >> 4);
  v->prev = 0;
  while (bits - pos > 97 && !rbit(b, n, pos)) pos++;
  if (bits - pos <= 97) return 0;
  frame = ++pos;
  while (bits - pos >= 97) {
    if (rbits(b, n, &pos, 8) > 63 || rbits(b, n, &pos, 16) ||
        rbits(b, n, &pos, 16)) break;
    pos++;
    if (++count > 63) break;
    g = pos;
    if ((int) rbits(b, n, &g, 6) + 1 == count) last = count;
  }
  if (!last) return 0;
  v->modes = last;
  pos = frame;
  for (i = last - 1; i >= 0; i--) {
    pos += 40;
    v->flag[i] = (u8) rbit(b, n, pos++);
  }
  return 1;
}

static int vorbis_samples(vparse * v, const u8 * p, sz n) {
  int bits = 0, mode, bs, r;
  if (!v->modes || !n || p[0] & 1) return 0;
  while ((1 << bits) < v->modes) bits++;
  mode = p[0] >> 1 & ((1 << bits) - 1);
  if (mode >= v->modes) return 0;
  bs = v->bs[v->flag[mode]];
  r = v->prev ? v->prev / 4 + bs / 4 : 0;
  v->prev = bs;
  return r;
}

/* ------------------------------------------------------- the Ogg stream */

#define OG_BODY 8192
#define OG_SERIAL 0x4D4B5631u

typedef struct {
  u8 * b;  sz n, cap;
  u8 seg[255];  int nseg;
  u8 * body;  sz nbody, cbody;
  int cont, bos, done;
  uint64_t gran;  int ended;
  u32 seq;
} ogw;

static void og_page(ogw * w, int eos) {
  sz len = 27 + (sz) w->nseg + w->nbody;
  u8 * p;
  w->b = xgrow(w->b, &w->cap, w->n + len, 1, 1 << 16);
  p = w->b + w->n;
  memcpy(p, "OggS", 4);  p[4] = 0;
  p[5] = (u8) ((w->cont ? 1 : 0) | (w->bos ? 2 : 0) | (eos ? 4 : 0));
  wr64le(p + 6, w->ended ? w->gran : ~(uint64_t) 0);
  wr32le(p + 14, OG_SERIAL);  wr32le(p + 18, w->seq++);  wr32le(p + 22, 0);
  p[26] = (u8) w->nseg;
  memcpy(p + 27, w->seg, (sz) w->nseg);
  if (w->nbody) memcpy(p + 27 + w->nseg, w->body, w->nbody);
  ogg_crc_set(p, len);
  w->n += len;
  w->nseg = 0;  w->nbody = 0;  w->bos = 0;  w->ended = 0;  w->cont = 0;
}

/*  Add a packet that brings the stream to granule gran; one too long for
    the page goes on over the next.  */
static void og_packet(ogw * w, const u8 * d, sz len, uint64_t gran) {
  sz left = len, k;
  do {
    k = MIN(left, (sz) 255);
    if (w->nseg == 255) { og_page(w, 0);  w->cont = 1; }
    w->seg[w->nseg++] = (u8) k;
    w->body = xgrow(w->body, &w->cbody, w->nbody + k + 1, 1, 1 << 16);
    if (k) memcpy(w->body + w->nbody, d + (len - left), k);
    w->nbody += k;  left -= k;
  } while (k == 255);
  w->gran = gran;  w->ended = 1;
  if (w->nbody >= OG_BODY) og_page(w, 0);
}

/*  The packets before the next page fit on it; a packet that would not
    start in its first 255 segments begins a page.  */
static void og_room(ogw * w, sz len) {
  if (w->nseg && (sz) w->nseg + len / 255 + 1 > 255) og_page(w, 0);
}

u8 * mkv_ogg(const mkv_track * t, blr_file * f, const sz * off,
             const sz * len, sz n, sz * outn) {
  ogw w;
  sz i, cap = 0;
  uint64_t gran = 0;
  vparse v;
  u8 * buf = NULL;
  const u8 * h1 = t->hdr + t->hlen[0], * h2 = h1 + t->hlen[1];
  static const u8 TAGS[16] = { 'O', 'p', 'u', 's', 'T', 'a', 'g', 's',
                               0, 0, 0, 0, 0, 0, 0, 0 };
  memset(&w, 0, sizeof w);
  memset(&v, 0, sizeof v);
  w.bos = 1;
  og_packet(&w, t->hdr, t->hlen[0], 0);
  og_page(&w, 0);
  if (t->codec == MKV_OPUS) og_packet(&w, TAGS, sizeof TAGS, 0);
  else {
    if (!vorbis_modes(&v, t->hdr, t->hlen[0], h2, t->hlen[2])) v.modes = 0;
    og_room(&w, t->hlen[1]);  og_packet(&w, h1, t->hlen[1], 0);
    og_room(&w, t->hlen[2]);  og_packet(&w, h2, t->hlen[2], 0);
  }
  if (w.nseg) og_page(&w, 0);
  for (i = 0; i < n; i++) {
    buf = xgrow(buf, &cap, len[i] + 1, 1, 1 << 12);
    bf_read(f, off[i], buf, len[i]);
    gran += (uint64_t) (t->codec == MKV_OPUS ? opus_samples(buf, len[i])
                                             : vorbis_samples(&v, buf, len[i]));
    og_room(&w, len[i]);
    og_packet(&w, buf, len[i], gran);
  }
  og_page(&w, 1);
  xfree(w.body);  xfree(buf);
  *outn = w.n;
  return w.b;
}

int mkv_ogg_read(const u8 * b, sz n, u8 ** data, sz ** lens, sz * np) {
  sz at = 0, nb = 0, cap = 0, cur = 0, ncap = 0;
  u8 * d = xmalloc(n ? n : 1);
  sz * l = NULL;
  int open = 0;
  *np = 0;
  while (at < n) {
    int segs, i;
    if (n - at < 27 || memcmp(b + at, "OggS", 4)) goto bad;
    segs = b[at + 26];
    if (n - at - 27 < (sz) segs) goto bad;
    {
      sz body = 0, p;
      Fi(segs, body += b[at + 27 + (sz) i]);
      if (n - at - 27 - (sz) segs < body) goto bad;
      if ((b[at + 5] & 1) != open) goto bad;
      p = at + 27 + (sz) segs;
      memcpy(d + nb, b + p, body);
      nb += body;
      for (i = 0; i < segs; i++) {
        cur += b[at + 27 + (sz) i];
        if (b[at + 27 + (sz) i] < 255) {
          l = xgrow(l, &ncap, *np + 1, sizeof *l, 1024);
          l[(*np)++] = cur;  cur = 0;
        }
      }
      open = segs && b[at + 27 + (sz) segs - 1] == 255;
      at = p + body;
    }
  }
  (void) cap;
  if (open) goto bad;
  *data = d;  *lens = l;
  return 1;
bad:
  xfree(d);  xfree(l);
  return 0;
}

/* -------------------------------------------------------- the skeleton */

#define SK_K    16
#define SK_RAW  4096
#define SK_TAIL 64
#define SK_FLD  3

typedef struct {
  u16 hit[SK_K + 1][4];  u8 hitc[SK_K + 1][4];
  u16 * lit;  u8 * litc;
  u16 same[3];  u8 samec[3];
  u16 nb[66];  u8 nbc[66];
  u16 mb[66][4];  u8 mbc[66][4];
  int last;
  /* the last two stretches, up to SK_RAW bytes from their ends */
  u8 g[2][SK_RAW];  sz gl[2];
  uint64_t prevlen;
  int nfld;  sz fr[SK_FLD];  int fw[SK_FLD];  uint64_t fc[SK_FLD];
  int ncand;  sz cr[SK_FLD];  int cw[SK_FLD];  uint64_t cc[SK_FLD];
} skm;

#define SK_LITN ((sz) (SK_K + 256) * 256)

static void sk_init(skm * m) {
  memset(m, 0, sizeof *m);
  rc_probs_init(m->hit[0], sizeof m->hit / sizeof m->hit[0][0]);
  rc_probs_init(m->same, 3);
  rc_probs_init(m->nb, 66);
  rc_probs_init(m->mb[0], sizeof m->mb / sizeof m->mb[0][0]);
  m->lit = xmalloc(SK_LITN * sizeof *m->lit);
  m->litc = xcalloc(SK_LITN, 1);
  rc_probs_init(m->lit, SK_LITN);
  m->last = 2;
}

static void sk_free(skm * m) { xfree(m->lit);  xfree(m->litc); }

/*  Size fields in the last stretch: numbers a fixed amount above the
    length of the packet after it, close to its end, found at the same
    place and amount in the stretch before it too.  */
static void sk_fields(skm * m, uint64_t plen) {
  const u8 * g = m->g[0];
  sz n = m->gl[0], s, lim = n > 40 ? n - 40 : 0, floor = n, cr[SK_FLD];
  int nc = 0, cw[SK_FLD], i, j;
  uint64_t cc[SK_FLD];
  for (s = n; s-- > lim && nc < SK_FLD;) {
    int w = vw(g[s]), unk;
    uint64_t v;
    if (!w || s + (sz) w > floor || n - s - (sz) w > 31) continue;
    if (!rd_num(g, n, s, &v, &unk) || unk || v <= plen || v - plen > 64) continue;
    cr[nc] = n - s;  cw[nc] = w;  cc[nc++] = v - plen;
    floor = s;
  }
  m->nfld = 0;
  for (i = 0; i < nc; i++)
    for (j = 0; j < m->ncand; j++)
      if (cr[i] == m->cr[j] && cw[i] == m->cw[j] && cc[i] == m->cc[j]) {
        m->fr[m->nfld] = cr[i];  m->fw[m->nfld] = cw[i];
        m->fc[m->nfld++] = cc[i];
        break;
      }
  m->ncand = nc;
  for (i = 0; i < nc; i++) { m->cr[i] = cr[i];  m->cw[i] = cw[i];  m->cc[i] = cc[i]; }
}

/*  The predicted byte at index t of a stretch of len bytes before a
    packet of plen bytes (plen < 0 at the end), or -1.  */
static int sk_pred(const skm * m, sz t, sz len, int64_t next) {
  sz r = len - t;
  int k;
  for (k = 0; k < m->nfld && next >= 0; k++) {
    sz s0;
    uint64_t v = (uint64_t) next + m->fc[k];
    int w = m->fw[k];
    if (m->fr[k] > len) continue;
    s0 = len - m->fr[k];
    if (t >= s0 && t < s0 + (sz) w && v < ((uint64_t) 1 << (7 * w)) - 1) {
      int j = (int) (t - s0);
      u8 c = (u8) (v >> (8 * (w - 1 - j)));
      if (!j) c |= (u8) (0x80 >> (w - 1));
      return c;
    }
  }
  if (r <= m->gl[0]) {
    int a = m->g[0][m->gl[0] - r];
    if (r <= m->gl[1]) return (2 * a - m->g[1][m->gl[1] - r]) & 255;
    return a;
  }
  return -1;
}

static void num_enc(skm * m, rc_enc * e, uint64_t v) {
  int same = v == m->prevlen, nb = 0, i;
  uint64_t x;
  rc_enc_bit_ad(e, m->same + m->last, m->samec + m->last, RC_ALIM, same);
  m->last = same;
  if (same) return;
  m->prevlen = v;
  x = v + 1;
  while (nb < 64 && x >> (nb + 1)) nb++;
  Fi(nb, rc_enc_bit_ad(e, m->nb + i, m->nbc + i, RC_ALIM, 1));
  if (nb < 64) rc_enc_bit_ad(e, m->nb + nb, m->nbc + nb, RC_ALIM, 0);
  for (i = nb - 1; i >= 0; i--) {
    int bit = (int) (x >> i & 1), j = nb - 1 - i;
    if (j < 4) rc_enc_bit_ad(e, m->mb[nb] + j, m->mbc[nb] + j, RC_ALIM, bit);
    else rc_enc_bit_raw(e, RC_PINIT, bit);
  }
}

static uint64_t num_dec(skm * m, rc_dec * d) {
  int same = rc_dec_bit_ad(d, m->same + m->last, m->samec + m->last, RC_ALIM),
      nb = 0, i;
  uint64_t x = 1;
  m->last = same;
  if (same) return m->prevlen;
  while (nb < 64 && rc_dec_bit_ad(d, m->nb + nb, m->nbc + nb, RC_ALIM)) nb++;
  for (i = nb - 1; i >= 0; i--) {
    int j = nb - 1 - i, bit = j < 4
      ? rc_dec_bit_ad(d, m->mb[nb] + j, m->mbc[nb] + j, RC_ALIM)
      : rc_dec_bit_raw(d, RC_PINIT);
    x = x << 1 | (uint64_t) bit;
  }
  m->prevlen = x - 1;
  return x - 1;
}

static sz lit_ctx(sz r, int prev) {
  return (r <= SK_K ? r - 1 : SK_K + (sz) prev) * 256;
}

/*  The last k bytes of the stretch before a packet of plen bytes.  */
static void sk_keep(skm * m, const u8 * g, sz k, uint64_t plen) {
  memcpy(m->g[1], m->g[0], m->gl[0]);  m->gl[1] = m->gl[0];
  memcpy(m->g[0], g, k);  m->gl[0] = k;
  sk_fields(m, plen);
}

/*  Code a stretch of len bytes whose last k, the most of it modelled and
    what the model keeps, are in g; the bytes before the last SK_TAIL of a
    stretch longer than SK_RAW go raw.  */
static void gap_enc(skm * m, rc_enc * e, const u8 * g, sz k, sz len,
                    int64_t next) {
  sz t = 0, hist = 0, d = len - k;
  int prev = 0;
  num_enc(m, e, len);
  if (len > SK_RAW) { t = len - SK_TAIL;  prev = g[t - 1 - d]; }
  for (; t < len; t++) {
    sz r = len - t, kc = MIN(r - 1, (sz) SK_K);
    int p = sk_pred(m, t, len, next), b = g[t - d], node = 1, j;
    u16 * lp;  u8 * lc;
    if (p >= 0) {
      int hit = b == p;
      rc_enc_bit_ad(e, &m->hit[kc][hist], &m->hitc[kc][hist], RC_ALIM, hit);
      hist = (hist << 1 | (sz) hit) & 3;
      if (hit) { prev = b;  continue; }
    }
    lp = m->lit + lit_ctx(r, prev);  lc = m->litc + lit_ctx(r, prev);
    for (j = 7; j >= 0; j--) {
      int bit = b >> j & 1;
      rc_enc_bit_ad(e, lp + node, lc + node, RC_ALIM, bit);
      node = node << 1 | bit;
    }
    prev = b;
  }
}

/*  Decode the modelled bytes of a stretch of len bytes into the end of
    g, which holds its last k; for a long stretch g already holds the raw
    bytes before them.  */
static void gap_dec(skm * m, rc_dec * dc, u8 * g, sz k, sz len, int64_t next) {
  sz t = 0, hist = 0, d = len - k;
  int prev = 0;
  if (len > SK_RAW) { t = len - SK_TAIL;  prev = g[t - 1 - d]; }
  for (; t < len; t++) {
    sz r = len - t, kc = MIN(r - 1, (sz) SK_K);
    int p = sk_pred(m, t, len, next), node = 1, j;
    u16 * lp;  u8 * lc;
    if (p >= 0) {
      int hit = rc_dec_bit_ad(dc, &m->hit[kc][hist], &m->hitc[kc][hist],
                              RC_ALIM);
      hist = (hist << 1 | (sz) hit) & 3;
      if (hit) { g[t - d] = (u8) p;  prev = p;  continue; }
    }
    lp = m->lit + lit_ctx(r, prev);  lc = m->litc + lit_ctx(r, prev);
    for (j = 0; j < 8; j++)
      node = node << 1 | rc_dec_bit_ad(dc, lp + node, lc + node, RC_ALIM);
    g[t - d] = (u8) node;  prev = node & 255;
  }
}

#define SK_BUF ((sz) 1 << 16)

/*  n bytes at at in f into the CRC, and to the end of out when out.  */
static u32 pass(blr_file * f, sz at, sz n, blr_file * out, u32 c, u8 * buf) {
  while (n) {
    sz k = MIN(n, SK_BUF);
    bf_read(f, at, buf, k);
    c = crc32c(c, buf, k);
    if (out) bf_write(out, out->len, buf, k);
    at += k;  n -= k;
  }
  return c;
}

u8 * mkv_skel_enc(blr_file * f, sz ps, sz pe, const sz * off, const sz * len,
                  sz n, blr_file * out, sz * raw, u32 * crc, sz * rcn) {
  rc_enc e;
  skm m;
  u8 * g = xmalloc(SK_RAW), * buf = xmalloc(SK_BUF), * rc, * res;
  sz i, at = ps, rawn = 0;
  u32 c = 0;
  rc_enc_init(&e);
  sk_init(&m);
  for (i = 0; i <= n; i++) {
    sz end = i < n ? off[i] : pe, gl = end - at, k = MIN(gl, (sz) SK_RAW),
       mod = gl > SK_RAW ? (sz) SK_TAIL : gl;
    if (gl > SK_RAW) {
      c = pass(f, at, gl - SK_TAIL, out, c, buf);
      rawn += gl - SK_TAIL;
    }
    if (k) bf_read(f, end - k, g, k);
    c = crc32c(c, g + k - mod, mod);
    gap_enc(&m, &e, g, k, gl, i < n ? (int64_t) len[i] : -1);
    sk_keep(&m, g, k, i < n ? len[i] : 0);
    if (i < n) {
      c = pass(f, end, len[i], NULL, c, buf);
      at = end + len[i];
    }
  }
  *rcn = rc_enc_finish(&e);
  rc = rc_enc_data(&e);
  res = xmalloc(*rcn + 1);
  if (*rcn) memcpy(res, rc, *rcn);
  rc_enc_free(&e);  sk_free(&m);  xfree(g);  xfree(buf);
  *raw = rawn;  *crc = c;
  return res;
}

void mkv_skel_dec(blr_file * f, sz raw, sz rawn, const u8 * rc, sz rcn,
                  const u8 * const * pd, const sz * pl, sz np, uint64_t n,
                  blr_file * out) {
  rc_dec d;
  skm m;
  u8 * g = xmalloc(SK_RAW), * buf = xmalloc(SK_BUF);
  sz i, rawat = 0;
  uint64_t at = 0;
  rc_dec_init(&d, rc, rcn);
  sk_init(&m);
  for (i = 0; i <= np; i++) {
    uint64_t len = num_dec(&m, &d);
    sz k, mod;
    FATAL_UNLESS(len <= n - at && !rc_dec_spent(&d),
                 "the Matroska skeleton is corrupt");
    k = (sz) MIN(len, (uint64_t) SK_RAW);
    mod = len > SK_RAW ? (sz) SK_TAIL : (sz) len;
    if (len > SK_RAW) {
      sz t = (sz) len - SK_TAIL;
      FATAL_UNLESS(rawn - rawat >= t, "the Matroska skeleton is corrupt");
      pass(f, raw + rawat, t, out, 0, buf);
      bf_read(f, raw + rawat + t - (k - mod), g, k - mod);
      rawat += t;
    }
    gap_dec(&m, &d, g, k, (sz) len, i < np ? (int64_t) pl[i] : -1);
    FATAL_UNLESS(!rc_dec_spent(&d), "the Matroska skeleton is corrupt");
    if (mod) bf_write(out, out->len, g + k - mod, mod);
    at += len;
    sk_keep(&m, g, k, i < np ? pl[i] : 0);
    if (i < np) {
      FATAL_UNLESS(pl[i] <= n - at, "the Matroska skeleton is corrupt");
      if (pl[i]) bf_write(out, out->len, pd[i], pl[i]);
      at += pl[i];
    }
  }
  FATAL_UNLESS(at == n && rawat == rawn, "the Matroska archive does not add up");
  rc_dec_free(&d);  sk_free(&m);  xfree(g);  xfree(buf);
}

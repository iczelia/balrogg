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

#define MKV_MAXPKT ((sz) 1 << 26)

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

/* --------------------------------------------------------------- parsing */

typedef struct { sz off, len; } pkt;

typedef struct {
  const u8 * b;  sz n;
  uint64_t track;  int codec;
  sz cp, cpn;  int found;
  pkt * p;  sz np, cap;
  const char * why;
} parse;

static int add(parse * s, sz off, sz len) {
  if (s->np && off < s->p[s->np - 1].off + s->p[s->np - 1].len) {
    s->why = "the track's frames overlap";  return 0;
  }
  if (len > MKV_MAXPKT || s->np >= ((sz) 1 << 28)) {
    s->why = "a frame is too large";  return 0;
  }
  s->p = xgrow(s->p, &s->cap, s->np + 1, sizeof *s->p, 1024);
  s->p[s->np].off = off;  s->p[s->np++].len = len;
  return 1;
}

static int tracks(parse * s, sz at, sz end) {
  const u8 * b = s->b;
  u32 id;
  sz body, stop;
  int unk;
  for (; at < end; at = stop) {
    sz cb, cs, e;
    uint64_t num = 0;
    int codec = 0, enc = 0;
    sz cp = 0, cpn = 0;
    if (!element(b, end, at, &id, &body, &stop, &unk) || unk) return 0;
    if (id != ID_ENTRY || s->found) continue;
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
      s->found = 1;  s->track = num;  s->codec = codec;
      s->cp = cp;  s->cpn = cpn;
    }
  }
  return 1;
}

/*  The codec's headers inside CodecPrivate.  */
static int heads(parse * s) {
  const u8 * b = s->b + s->cp;
  sz n = s->cpn, at = 1, len[3], i;
  if (s->codec == MKV_OPUS) {
    if (n < 19 || memcmp(b, "OpusHead", 8)) {
      s->why = "the Opus track's header is not an OpusHead";  return 0;
    }
    return add(s, s->cp, n);
  }
  if (n < 3 || b[0] != 2) { s->why = "the Vorbis headers are not laced";  return 0; }
  for (i = 0; i < 2; i++) {
    len[i] = 0;
    do {
      if (at >= n) { s->why = "the Vorbis headers are cut short";  return 0; }
      len[i] += b[at];
    } while (b[at++] == 255);
  }
  if (len[0] + len[1] > n - at) {
    s->why = "the Vorbis headers are cut short";  return 0;
  }
  len[2] = n - at - len[0] - len[1];
  if (len[0] < 30 || memcmp(b + at, "\001vorbis", 7) || len[1] < 7 ||
      memcmp(b + at + len[0], "\003vorbis", 7) || len[2] < 7 ||
      memcmp(b + at + len[0] + len[1], "\005vorbis", 7)) {
    s->why = "the Vorbis headers are not valid";  return 0;
  }
  return add(s, s->cp + at, len[0]) && add(s, s->cp + at + len[0], len[1]) &&
         add(s, s->cp + at + len[0] + len[1], len[2]);
}

/*  The frames of the track in a block's body.  */
static int block(parse * s, sz at, sz end) {
  const u8 * b = s->b;
  uint64_t track, v;
  int w = rd_num(b, end, at, &track, NULL), lace;
  sz p, k, count, i, sizes_end, total = 0;
  sz * fl;
  if (!w || end - at < (sz) w + 3) { s->why = "a block is cut short";  return 0; }
  if (track != s->track) return 1;
  lace = b[at + (sz) w + 2] >> 1 & 3;
  p = at + (sz) w + 3;
  if (!lace) return add(s, p, end - p);
  if (p >= end) { s->why = "a laced block is cut short";  return 0; }
  count = (sz) b[p++] + 1;
  fl = xmalloc(count * sizeof *fl);
  if (lace == 2) {
    if ((end - p) % count) { xfree(fl);  s->why = "a fixed lacing does not divide";  return 0; }
    Fi(count, fl[i] = (end - p) / count);
  } else if (lace == 1) {
    for (k = 0; k + 1 < count; k++) {
      fl[k] = 0;
      do {
        if (p >= end) { xfree(fl);  s->why = "a laced block is cut short";  return 0; }
        fl[k] += b[p];
      } while (b[p++] == 255);
      total += fl[k];
    }
  } else {
    int64_t cur = 0;
    for (k = 0; k + 1 < count; k++) {
      int ww = rd_num(b, end, p, &v, NULL);
      if (!ww) { xfree(fl);  s->why = "a laced block is cut short";  return 0; }
      if (!k) cur = (int64_t) v;
      else cur += (int64_t) v - (((int64_t) 1 << (7 * ww - 1)) - 1);
      if (cur < 0 || (uint64_t) cur > MKV_MAXPKT) {
        xfree(fl);  s->why = "a laced block is not valid";  return 0;
      }
      fl[k] = (sz) cur;  p += (sz) ww;  total += fl[k];
    }
  }
  sizes_end = p;
  if (lace != 2) {
    if (total > end - sizes_end) {
      xfree(fl);  s->why = "a laced block is cut short";  return 0;
    }
    fl[count - 1] = end - sizes_end - total;
  }
  for (i = 0; i < count; i++) {
    if (!add(s, p, fl[i])) { xfree(fl);  return 0; }
    p += fl[i];
  }
  xfree(fl);
  return 1;
}

static int top_level(u32 id) {
  return id == ID_CLUSTER || id == 0x1C53BB6Bu || id == 0x1254C367u ||
         id == 0x1043A770u || id == 0x1941A469u || id == 0x114D9B74u ||
         id == 0x1549A966u || id == ID_TRACKS || id == ID_EBML ||
         id == ID_SEGMENT;
}

/*  A cluster's children from at; returns where the cluster ends.  */
static sz cluster(parse * s, sz at, sz end, int unk_size, int * ok) {
  const u8 * b = s->b;
  u32 id;
  sz body, stop;
  int unk;
  *ok = 0;
  while (at < end) {
    if (!rd_id(b, end, at, &id)) { s->why = "a cluster is not valid";  return at; }
    if (unk_size && top_level(id)) break;
    if (!element(b, end, at, &id, &body, &stop, &unk) || unk) {
      s->why = "a cluster is not valid";  return at;
    }
    if (id == ID_SIMPLE) {
      if (!block(s, body, stop)) return at;
    } else if (id == ID_GROUP) {
      sz e, cb, cs;
      for (e = body; e < stop; e = cs) {
        if (!element(b, stop, e, &id, &cb, &cs, &unk) || unk) {
          s->why = "a block group is not valid";  return at;
        }
        if (id == ID_BLOCK && !block(s, cb, cs)) return at;
      }
    }
    at = stop;
  }
  *ok = 1;
  return at;
}

static int walk(parse * s) {
  const u8 * b = s->b;
  sz n = s->n, at = 0, body, stop, end;
  u32 id;
  int unk, ok;
  if (!element(b, n, 0, &id, &body, &stop, &unk) || id != ID_EBML || unk) {
    s->why = "the EBML header is not valid";  return 0;
  }
  at = stop;
  if (!element(b, n, at, &id, &body, &end, &unk) || id != ID_SEGMENT) {
    s->why = "no segment follows the EBML header";  return 0;
  }
  for (at = body; at < end;) {
    if (!element(b, end, at, &id, &body, &stop, &unk)) {
      /* the end of a file cut short, or bytes after the last element */
      break;
    }
    if (id == ID_TRACKS && !unk) {
      if (!s->found) {
        if (!tracks(s, body, stop)) { s->why = "the track list is not valid";  return 0; }
        if (s->found && !heads(s)) return 0;
      }
    } else if (id == ID_CLUSTER) {
      if (!s->found) { s->why = "no Vorbis or Opus track precedes the clusters";  return 0; }
      at = cluster(s, body, stop, unk, &ok);
      if (!ok) return 0;
      continue;
    } else if (unk) { s->why = "an element of unknown size";  return 0; }
    at = stop;
  }
  if (!s->found) { s->why = "no Vorbis or Opus track";  return 0; }
  if (s->np < (s->codec == MKV_VORBIS ? 4u : 2u)) {
    s->why = "the track has no frames";  return 0;
  }
  return 1;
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

static u8 * build_ogg(const parse * s, sz * outn) {
  ogw w;
  sz i;
  uint64_t gran = 0;
  vparse v;
  static const u8 TAGS[16] = { 'O', 'p', 'u', 's', 'T', 'a', 'g', 's',
                               0, 0, 0, 0, 0, 0, 0, 0 };
  const u8 * b = s->b;
  memset(&w, 0, sizeof w);
  memset(&v, 0, sizeof v);
  w.bos = 1;
  og_packet(&w, b + s->p[0].off, s->p[0].len, 0);
  og_page(&w, 0);
  i = 1;
  if (s->codec == MKV_OPUS) og_packet(&w, TAGS, sizeof TAGS, 0);
  else {
    if (!vorbis_modes(&v, b + s->p[0].off, s->p[0].len, b + s->p[2].off,
                      s->p[2].len)) v.modes = 0;
    og_room(&w, s->p[1].len);  og_packet(&w, b + s->p[1].off, s->p[1].len, 0);
    og_room(&w, s->p[2].len);  og_packet(&w, b + s->p[2].off, s->p[2].len, 0);
    i = 3;
  }
  if (w.nseg) og_page(&w, 0);
  for (; i < s->np; i++) {
    const u8 * d = b + s->p[i].off;
    sz len = s->p[i].len;
    gran += (uint64_t) (s->codec == MKV_OPUS ? opus_samples(d, len)
                                             : vorbis_samples(&v, d, len));
    og_room(&w, len);
    og_packet(&w, d, len, gran);
  }
  og_page(&w, 1);
  xfree(w.body);
  *outn = w.n;
  return w.b;
}

/*  The packets of an Ogg stream of one logical stream, in order.  */
static int read_ogg(const u8 * b, sz n, u8 ** data, sz ** lens, sz * np) {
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

static void sk_keep(skm * m, const u8 * g, sz len, uint64_t plen) {
  sz k = MIN(len, (sz) SK_RAW);
  memcpy(m->g[1], m->g[0], m->gl[0]);  m->gl[1] = m->gl[0];
  memcpy(m->g[0], g + len - k, k);  m->gl[0] = k;
  sk_fields(m, plen);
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

/*  Code one stretch: its modelled bytes, the ones past SK_RAW from its
    end going to raw.  */
static void gap_enc(skm * m, rc_enc * e, const u8 * g, sz len, int64_t next,
                    u8 ** raw, sz * rawn, sz * rawcap) {
  sz t = 0, hist = 0;
  int prev = 0;
  num_enc(m, e, len);
  if (len > SK_RAW) {
    t = len - SK_TAIL;
    *raw = xgrow(*raw, rawcap, *rawn + t, 1, 1 << 16);
    memcpy(*raw + *rawn, g, t);  *rawn += t;
    prev = g[t - 1];
  }
  for (; t < len; t++) {
    sz r = len - t, kc = MIN(r - 1, (sz) SK_K);
    int p = sk_pred(m, t, len, next), b = g[t], node = 1, k;
    u16 * lp;  u8 * lc;
    if (p >= 0) {
      int hit = b == p;
      rc_enc_bit_ad(e, &m->hit[kc][hist], &m->hitc[kc][hist], RC_ALIM, hit);
      hist = (hist << 1 | (sz) hit) & 3;
      if (hit) { prev = b;  continue; }
    }
    lp = m->lit + lit_ctx(r, prev);  lc = m->litc + lit_ctx(r, prev);
    for (k = 7; k >= 0; k--) {
      int bit = b >> k & 1;
      rc_enc_bit_ad(e, lp + node, lc + node, RC_ALIM, bit);
      node = node << 1 | bit;
    }
    prev = b;
  }
}

static void gap_dec(skm * m, rc_dec * d, u8 * g, sz len, int64_t next,
                    const u8 * raw, sz rawn, sz * rawat) {
  sz t = 0, hist = 0;
  int prev = 0;
  if (len > SK_RAW) {
    t = len - SK_TAIL;
    FATAL_UNLESS(rawn - *rawat >= t, "the Matroska skeleton is corrupt");
    memcpy(g, raw + *rawat, t);  *rawat += t;
    prev = g[t - 1];
  }
  for (; t < len; t++) {
    sz r = len - t, kc = MIN(r - 1, (sz) SK_K);
    int p = sk_pred(m, t, len, next), node = 1, k;
    u16 * lp;  u8 * lc;
    if (p >= 0) {
      int hit = rc_dec_bit_ad(d, &m->hit[kc][hist], &m->hitc[kc][hist],
                              RC_ALIM);
      hist = (hist << 1 | (sz) hit) & 3;
      if (hit) { g[t] = (u8) p;  prev = p;  continue; }
    }
    lp = m->lit + lit_ctx(r, prev);  lc = m->litc + lit_ctx(r, prev);
    for (k = 0; k < 8; k++) node = node << 1 | rc_dec_bit_ad(d, lp + node, lc + node, RC_ALIM);
    g[t] = (u8) node;  prev = node & 255;
  }
}

/*  The coded skeleton: u64 length of the range coder's bytes, those, then
    the raw bytes.  */
static u8 * code_skel(const parse * s, sz * outn) {
  rc_enc e;
  skm m;
  u8 * raw = NULL, * out, * rc;
  sz rawn = 0, rawcap = 0, i, at = 0, rcn;
  rc_enc_init(&e);
  sk_init(&m);
  for (i = 0; i <= s->np; i++) {
    sz end = i < s->np ? s->p[i].off : s->n;
    int64_t next = i < s->np ? (int64_t) s->p[i].len : -1;
    gap_enc(&m, &e, s->b + at, end - at, next, &raw, &rawn, &rawcap);
    sk_keep(&m, s->b + at, end - at, i < s->np ? s->p[i].len : 0);
    if (i < s->np) at = end + s->p[i].len;
  }
  rcn = rc_enc_finish(&e);
  rc = rc_enc_data(&e);
  out = xmalloc(8 + rcn + rawn + 1);
  wr64le(out, rcn);
  memcpy(out + 8, rc, rcn);
  if (rawn) memcpy(out + 8 + rcn, raw, rawn);
  *outn = 8 + rcn + rawn;
  rc_enc_free(&e);  sk_free(&m);  xfree(raw);
  return out;
}

int mkv_split(const u8 * in, sz n, mkv_parts * p, const char ** why) {
  parse s;
  memset(&s, 0, sizeof s);
  memset(p, 0, sizeof *p);
  s.b = in;  s.n = n;
  if (!walk(&s)) { *why = s.why;  xfree(s.p);  return 0; }
  p->codec = s.codec;
  p->ogg = build_ogg(&s, &p->ogg_len);
  p->skel = code_skel(&s, &p->skel_len);
  xfree(s.p);
  return 1;
}

void mkv_parts_free(mkv_parts * p) {
  xfree(p->ogg);  xfree(p->skel);
  p->ogg = p->skel = NULL;
}

void mkv_join(int codec, const u8 * ogg, sz ogg_len, const u8 * skel,
              sz skel_len, uint64_t n, blr_file * out) {
  u8 * data = NULL, * g = NULL;
  sz * lens = NULL, np = 0, i, first, at = 0, rawat = 0, gcap = 0, pa = 0;
  uint64_t rcn;
  skm m;
  rc_dec d;
  FATAL_UNLESS(read_ogg(ogg, ogg_len, &data, &lens, &np),
               "the Matroska track's Ogg stream is corrupt");
  first = codec == MKV_OPUS ? 2 : 3;
  FATAL_UNLESS(np >= first && skel_len >= 8, "the Matroska archive is corrupt");
  rcn = rd64le(skel);
  FATAL_UNLESS(rcn <= skel_len - 8, "the Matroska skeleton is corrupt");
  rc_dec_init(&d, skel + 8, (sz) rcn);
  sk_init(&m);
  for (i = 0; i < np; i++) {
    /* Opus: the comment packet is not the file's */
    int skip = codec == MKV_OPUS && i == 1, last;
    uint64_t len;
    sz pl = lens[i];
    if (skip) { pa += pl;  continue; }
    for (last = 0; last < 2; last++) {
      int64_t next = last ? -1 : (int64_t) pl;
      if (last && i + 1 < np) break;
      len = num_dec(&m, &d);
      FATAL_UNLESS(len <= n - at && !rc_dec_spent(&d),
                   "the Matroska skeleton is corrupt");
      g = xgrow(g, &gcap, (sz) len + 1, 1, 1 << 12);
      gap_dec(&m, &d, g, (sz) len, next, skel + 8 + rcn,
              skel_len - 8 - (sz) rcn, &rawat);
      if (len) bf_write(out, at, g, (sz) len);
      at += (sz) len;
      sk_keep(&m, g, (sz) len, last ? 0 : pl);
      if (!last) {
        FATAL_UNLESS(pl <= n - at, "the Matroska skeleton is corrupt");
        if (pl) bf_write(out, at, data + pa, pl);
        at += pl;  pa += pl;
      }
    }
  }
  FATAL_UNLESS(at == n && rawat == skel_len - 8 - rcn,
               "the Matroska archive does not add up");
  rc_dec_free(&d);  sk_free(&m);
  xfree(g);  xfree(data);  xfree(lens);
}

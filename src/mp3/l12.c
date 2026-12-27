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

#include "mp3/l12.h"
#include "mp3/l12m.h"
#include "fmt/arc.h"

#define L12_ENGINE  6
#define L12_HDRLEN  (ARC_MP3HDR + ARC_SUMLEN)
#define L12_CFG_AT  (ARC_MAGLEN + 3)
#define L12_SAME    0xFFFE0C00u
#define L12_FREEFIX 0xFFFEFC00u
#define L12_MINFRAME 16
#define L12_SCAN    65536
#define L12_FILERUN 6
#define L12_RUN     3
#define L12_GAP     64
#define L12_TAGHDR  10
#define L12_RAWBITS 16
#define L12_RAWMAX  ((sz) 1 << L12_RAWBITS)
#define L12_FREEBITS 13
#define L12_SLACK   (L12_MAXFRAME + 16)
#define L12_LOOK    ((sz) (L12_RUN + 1) * (L12_MAXFRAME + 4))
#define L12_WIN     ((sz) 1 << 18)

static int free_bytes(const u8 * b, sz n, sz at) {
  u32 h = rd32be(b + at), x;
  l12_hdr f, g;
  int d;
  if (!l12_header(h, L12_MAXFRAME, &f) || f.bri) return 0;
  for (d = L12_MINFRAME + 4; d < L12_MAXFRAME && at + (sz) d + 4 <= n; d++) {
    x = rd32be(b + at + d);
    if (!((x ^ h) & L12_FREEFIX) && l12_header(x, L12_MAXFRAME, &g))
      return d - (f.layer == 1 ? 4 * f.pad : f.pad);
  }
  return 0;
}

static int run_len(const u8 * b, sz n, sz * at, int want, int * freeb) {
  u32 h0 = rd32be(b + *at);
  l12_hdr f;
  int k = 0, fb = 0;
  if (!l12_header(h0, 0, &f) && !(fb = free_bytes(b, n, *at))) return 0;
  while (k < want && *at + 4 <= n && !((rd32be(b + *at) ^ h0) & L12_SAME) &&
         l12_header(rd32be(b + *at), fb, &f) && (sz) f.bytes <= n - *at) {
    *at += (sz) f.bytes;  k++;
  }
  *freeb = fb;
  return k;
}

static int run_from(const u8 * b, sz n, sz at, int eof, int want, int * freeb) {
  int k = run_len(b, n, &at, want, freeb);
  return k >= want || (eof && k > 1 && at == n);
}

static int run_split(const u8 * b, sz n, sz at) {
  u32 h = rd32be(b + at);
  int fb, i;
  if (run_len(b, n, &at, L12_FILERUN, &fb) < L12_RUN) return 0;
  for (i = 1; i <= L12_GAP && at + (sz) i + 4 <= n; i++)
    if (!((rd32be(b + at + i) ^ h) & L12_SAME) &&
        run_from(b, n, at + (sz) i, 0, L12_RUN, &fb)) return 1;
  return 0;
}

static sz tag_end(const u8 * b, sz n) {
  sz k = 0;
  int i;
  if (n < L12_TAGHDR || memcmp(b, "ID3", 3) || b[3] == 0xFF || b[4] == 0xFF)
    return 0;
  Fi(4, if (b[6 + i] & 0x80) return 0;  k = k << 7 | b[6 + i]);
  return k + L12_TAGHDR + (b[5] & 0x10 ? L12_TAGHDR : 0);
}

int l12_sniff(const u8 * b, sz n, int eof, int loose) {
  sz at = tag_end(b, n), lim;
  int fb, want = loose ? L12_RUN : L12_FILERUN;
  if (at >= n) return 0;
  for (lim = loose ? n : MIN(n, at + L12_SCAN); at + 4 <= lim; at++)
    if (b[at] == 0xFF && (run_from(b, n, at, eof, want, &fb) || run_split(b, n, at)))
      return 1;
  return 0;
}

int l12_is_archive(const char * path) {
  u8 b[L12_HDRLEN];
  int n = bf_peek(path, b, sizeof b, NULL);
  return n > (int) L12_CFG_AT && arc_is_mp3(b, (sz) n) &&
         b[ARC_MAGLEN + 2] == L12_ENGINE;
}

typedef struct { blr_file * f;  u8 * b;  sz base, n; } win;

static const u8 * win_at(win * w, sz at) {
  if (at < w->base || (w->base + w->n < w->f->len && at + L12_LOOK > w->base + w->n)) {
    w->base = at;  w->n = MIN(L12_WIN, w->f->len - at);
    bf_read(w->f, at, w->b, w->n);
    memset(w->b + w->n, 0, L12_SLACK);
  }
  return w->b + (at - w->base);
}

typedef struct { u32 h;  l12_hdr f;  int freeb, tab, on; } frun;

static int frame_at(win * w, sz at, frun * r, l12_frame * f) {
  const u8 * b = win_at(w, at);
  sz n = w->n - (at - w->base);
  u32 h;
  int fb = r->freeb, i, eof = w->base + w->n == w->f->len;
  if (n < 4 || b[0] != 0xFF) return 0;
  h = rd32be(b);
  if (!r->on || (h ^ r->h) & L12_SAME || !l12_header(h, r->freeb, &r->f)) {
    if (!run_from(b, n, 0, eof, L12_RUN, &fb)) return 0;
    l12_header(h, fb, &r->f);
  }
  r->freeb = fb;
  for (i = 0; i <= L12_NTAB; i++) {
    int t = l12_table(&r->f);
    if (i) { if (r->f.bri || r->f.layer == 1 || i - 1 == t) continue;  t = i - 1; }
    l12_shape(f, &r->f, t);
    if (l12_parse(f, b, r->f.bytes)) { r->tab = i;  return 1; }
  }
  return 0;
}

enum { K_RAW, K_FRAME };

typedef struct { l12_mdl * m;  frun r;  int dec, freeb;  l12_frame f; } codec;

static void frame_head(codec * c, u32 * h) {
  int same = 1;
  *h = l12_mdl_header(c->m, *h);
  FATAL_UNLESS(l12_header(*h, L12_MAXFRAME, &c->r.f), "corrupt MPEG audio frame");
  if (!c->r.f.bri) {
    same = (int) l12_mdl_num(c->m, L12_SFREE, 1, c->r.freeb == c->freeb);
    if (!same) c->freeb = (int) l12_mdl_num(c->m, L12_SFREE, L12_FREEBITS,
                                            (u32) c->r.freeb);
    FATAL_UNLESS(l12_header(*h, c->freeb, &c->r.f) &&
                 c->r.f.bytes >= L12_MINFRAME, "corrupt MPEG audio frame");
    c->r.freeb = c->freeb;
    c->r.tab = c->r.f.layer == 1 ? 0
             : (int) l12_mdl_num(c->m, L12_STAB, 3, (u32) c->r.tab);
    FATAL_UNLESS(c->r.tab <= L12_NTAB, "corrupt MPEG audio frame");
  } else c->r.tab = 0;
}

static void code_frame(codec * c, u8 * b, sz left) {
  u32 h = rd32be(b), crc;
  const l12_hdr * f = &c->r.f;
  int dec = c->dec, end;
  frame_head(c, &h);
  if (dec) {
    memset(b, 0, (sz) f->bytes + L12_SLACK);
    b[0] = (u8) (h >> 24);  b[1] = (u8) (h >> 16);
    b[2] = (u8) (h >> 8);  b[3] = (u8) h;
    l12_shape(&c->f, f, c->r.tab ? c->r.tab - 1 : l12_table(f));
  }
  end = 8 * (int) MIN((sz) f->bytes, left);
  FATAL_UNLESS(l12_mdl_frame(c->m, &c->f) &&
               (!dec || l12_write(&c->f, b, f->bytes)),
               "corrupt MPEG audio frame");
  if (f->crc) {
    crc = l12_crc(b, c->f.crcbits);
    if (l12_mdl_num(c->m, L12_SCRC, 1, dec ? 0 : rd16be(b + 4) == crc)) {
      if (dec) wr16be(b + 4, crc);
    } else {
      crc = l12_mdl_num(c->m, L12_SRAW, 16, rd16be(b + 4));
      if (dec) wr16be(b + 4, crc);
    }
  }
  l12_mdl_tail(c->m, b, c->f.endbit, end);
}

static void encode(codec * c, blr_file * fi) {
  win w;
  sz at = 0;
  w.f = fi;  w.b = xmalloc(L12_WIN + L12_SLACK);  w.base = w.n = 0;
  while (at < fi->len) {
    sz n = 0;
    if (frame_at(&w, at, &c->r, &c->f)) {
      l12_mdl_num(c->m, L12_SKIND, 1, K_FRAME);
      c->r.h = rd32be(win_at(&w, at));  c->r.on = 1;
      code_frame(c, w.b + (at - w.base), fi->len - at);
      at += MIN((sz) c->r.f.bytes, fi->len - at);
      blr_progress_update(at);
      continue;
    }
    if (c->r.on && at + 4 <= fi->len) {
      l12_hdr f;
      u32 h = rd32be(win_at(&w, at));
      if (!((h ^ c->r.h) & L12_SAME) && l12_header(h, c->r.freeb, &f))
        n = MIN((sz) f.bytes, fi->len - at);
    }
    if (!n) {
      frun r;
      c->r.on = 0;  r = c->r;
      for (n = 1; n < L12_RAWMAX && at + n < fi->len; n++)
        if (*win_at(&w, at + n) == 0xFF && frame_at(&w, at + n, &r, &c->f)) break;
    }
    l12_mdl_num(c->m, L12_SKIND, 1, K_RAW);
    l12_mdl_num(c->m, L12_SRAW, L12_RAWBITS, (u32) (n - 1));
    while (n) {
      const u8 * b = win_at(&w, at);
      sz k = MIN(n, w.n - (at - w.base));
      l12_mdl_bytes(c->m, w.b + (b - w.b), k);
      at += k;  n -= k;
    }
    blr_progress_update(at);
  }
  xfree(w.b);
}

static void decode(codec * c, rc_dec * d, blr_file * fo, sz size, const char * in) {
  u8 * b = xmalloc(L12_RAWMAX + L12_SLACK);
  while (fo->len < size) {
    sz n, left = size - fo->len;
    FATAL_UNLESS(!rc_dec_spent(d), "%s: truncated archive", in);
    if (l12_mdl_num(c->m, L12_SKIND, 1, 0) == K_FRAME) {
      code_frame(c, b, left);
      n = MIN((sz) c->r.f.bytes, left);
    } else {
      n = (sz) l12_mdl_num(c->m, L12_SRAW, L12_RAWBITS, 0) + 1;
      FATAL_UNLESS(n <= left, "%s: corrupt MPEG audio data", in);
      l12_mdl_bytes(c->m, b, n);
    }
    bf_write(fo, fo->len, b, n);
    blr_progress_update(d->pos);
  }
  xfree(b);
}

static const u8 LEVELS[BLR_NLEV] = {
  0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 4, 4, 4, 5, 5, 5
};

int l12_level_cfg(int level) { return LEVELS[CLAMP(level, 1, BLR_NLEV) - 1]; }

int l12_pack(const char * in, const char * out, int cfg) {
  blr_file * fi = bf_open(in, 0), * fo = bf_open(out, 1);
  u8 h[L12_HDRLEN];
  codec * c = xcalloc(1, sizeof *c);
  rc_enc e;
  u8 t[8];
  memcpy(h, ARC_MAGIC, ARC_MAGLEN);
  h[ARC_MAGLEN] = ARC_VERSION;  h[ARC_MAGLEN + 1] = ARC_KMP3;
  h[ARC_MAGLEN + 2] = L12_ENGINE;  h[L12_CFG_AT] = (u8) cfg;
  wr64le(h + ARC_MAGLEN + 4, fi->len);
  wr32le(h + ARC_MP3HDR, arc_sum_get());
  bf_write(fo, 0, h, L12_HDRLEN);
  blr_progress_begin(in, "encoding", fi->len);
  bf_sequential(fi);
  rc_enc_file(&e, fo);
  c->m = l12_mdl_new(cfg, &e, NULL);
  encode(c, fi);
  wr64le(t, rc_enc_finish(&e));
  bf_write(fo, fo->len, t, 8);
  rc_enc_free(&e);
  l12_mdl_free(c->m);  xfree(c);
  bf_close(fo);  bf_close(fi);
  blr_progress_end();
  return BLR_EXIT_OK;
}

int l12_unpack(const char * in, const char * out) {
  blr_file * fi = bf_open(in, 0), * fo;
  u8 h[L12_HDRLEN], t[8];
  uint64_t size;
  codec * c;
  rc_dec d;
  FATAL_UNLESS(fi->len >= L12_HDRLEN + 8, "%s: truncated archive", in);
  bf_read(fi, 0, h, L12_HDRLEN);
  bf_read(fi, fi->len - 8, t, 8);
  size = rd64le(h + ARC_MAGLEN + 4);
  FATAL_UNLESS(l12_cfg_known(h[L12_CFG_AT]) && size <= SIZE_MAX,
               "%s: unknown MPEG audio configuration %d", in, h[L12_CFG_AT]);
  FATAL_UNLESS(rd64le(t) == fi->len - L12_HDRLEN - 8,
               "%s: invalid MPEG audio archive length", in);
  fo = bf_open(out, 1);
  blr_progress_begin(in, "decoding", fi->len);
  rc_dec_file(&d, fi, L12_HDRLEN, fi->len - L12_HDRLEN - 8);
  c = xcalloc(1, sizeof *c);
  c->dec = 1;
  c->m = l12_mdl_new(h[L12_CFG_AT], NULL, &d);
  decode(c, &d, fo, (sz) size, in);
  rc_dec_free(&d);
  l12_mdl_free(c->m);  xfree(c);
  bf_close(fo);  bf_close(fi);
  blr_progress_end();
  return BLR_EXIT_OK;
}

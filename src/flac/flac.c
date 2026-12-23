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

/*  FLAC files, native and in Ogg: the tags before the stream, the metadata
    blocks, then the frames, each modelled when it reads and writes back
    the same, else kept as bytes, as is anything between or after them.  */

#include "flac/side.h"
#include "fmt/arc.h"
#include "fmt/cmt.h"
#include "fmt/ogg.h"
#include "coder/acm.h"
#include "sys/op.h"

#define FLA_HDR (ARC_MODHDR + ARC_SUMLEN)
#define FE_OGG  0x80
#define FL_PEEK ((sz) 1 << 20)
#define FL_WIN  ((sz) 1 << 22)

enum { FE_STORE, FE_CODE };
enum { EL_FRAME, EL_RAW, EL_META, EL_END, EL_MAP = EL_END };
enum { NM_LEN, NM_PRE, NM_META, NM_RAW, NM_STR, NM_PIC, NM_SEEK, NM_SEEK2,
       NM_PAGES, NM_N };

/*  An Ogg page of the input: where it is and the fields of its header.  */
typedef struct {
  sz off;
  uint64_t gran;
  u32 seq, crc;
  u8 type, nseg, crcok;
} fpage;

/*  The segments of packets coded but not yet put in pages, each with the
    samples of the packet it ends (or none), and on decoding their bytes.  */
typedef struct {
  u8 * lace;
  uint64_t * smp;
  sz lh, ln, lcap, scap;
  u8 * b;
  sz bh, bn, bcap;
} fqueue;

typedef struct {
  fl_rc rc;
  rc_enc e;
  rc_dec d;
  blr_file * in, * out;
  const u8 * wp;
  u8 * wb;
  sz wat, wn, wcap;
  u16 bp[2][256][256];
  u8 bc[2][256][256];
  model nm[NM_N];
  u32 el[4][4], mt[4][128], last[2], pz, sk[4], ssame, ptyp[4][256],
      pseg[256][256], seq, crc, gsame, ptok;
  fl_side * S;
  fl_blk k;
  int cfg, bps, nch, kind;
  const char * path;
  u8 * t;
  sz tcap;
  uint64_t gd, cum;
  u32 pseq, npz;
  int ogg, cont;
  fqueue q;
} fx;

static const mdl_cfg NCFG = { 5, 0, 0, 8, 1, 0 };

/*  ----  input windows (encoder) and output (decoder)  ----  */

static const u8 * see(fx * x, sz at, sz n) {
  if (x->in->memory) return x->in->memory + at;
  if (at >= x->wat && at - x->wat + n <= x->wn) return x->wb + (at - x->wat);
  { sz want = MIN(MAX(n, FL_WIN), x->in->len - at);
    x->wb = xgrow(x->wb, &x->wcap, want, 1, FL_WIN);
    bf_read(x->in, at, x->wb, want);
    x->wat = at;  x->wn = want; }
  return x->wb;
}

static void put(fx * x, const u8 * b, sz n) {
  fqueue * q = &x->q;
  if (!n) return;
  if (!x->ogg) { bf_write(x->out, x->out->len, b, n);  return; }
  if (q->bh && q->bh >= q->bn / 2) {
    memmove(q->b, q->b + q->bh, q->bn - q->bh);
    q->bn -= q->bh;  q->bh = 0;
  }
  FATAL_UNLESS(q->bn - q->bh + n <= x->out->cap, "corrupt Ogg FLAC packet");
  q->b = xgrow(q->b, &q->bcap, q->bn + n, 1, 65536);
  memcpy(q->b + q->bn, b, n);  q->bn += n;
}

static u8 * scratch(fx * x, sz n) {
  x->t = xgrow(x->t, &x->tcap, n + 1, 1, 4096);
  return x->t;
}

/*  ----  symmetric primitives  ----  */

static u8 xbyte(fx * x, int set, int ctx, u8 v) {
  u16 * p = x->bp[set][ctx];
  u8 * c = x->bc[set][ctx];
  u32 idx = 1;
  int i;
  for (i = 7; i >= 0; i--) {
    int b;
    if (x->rc.d) b = rc_dec_bit_ad(x->rc.d, p + idx, c + idx, RC_ALIM);
    else { b = v >> i & 1;  rc_enc_bit_ad(x->rc.e, p + idx, c + idx, RC_ALIM, b); }
    idx = idx * 2 + (u32) b;
  }
  return (u8) idx;
}

static void xbytes(fx * x, int set, u8 * b, sz n) {
  sz i;
  int prev = 0;
  Fi(n, b[i] = xbyte(x, set, prev, b[i]);  prev = b[i]);
}

static void xraw(fx * x, u8 * b, sz n) {
  sz i;
  Fi(n, b[i] = (u8) fl_raw(&x->rc, b[i], 8));
}

static u32 xnum(fx * x, int m, u32 v) { return fl_num(&x->rc, x->nm + m, v); }

static uint64_t xnum64(fx * x, int m, uint64_t v) {
  if (fl_bit(&x->rc, &x->sk[3], v >> 32 != 0))
    return fl_raw(&x->rc, v, 64);
  return xnum(x, m, (u32) v);
}

static int xbit(fx * x, u32 * s, int b) { return fl_bit(&x->rc, s, b); }

/*  ----  metadata  ----  */

typedef struct { fx * x;  const u8 * in;  u8 * out;  sz n, at; } cmt_shim;

static void shim_read(void * p, sz at, u8 * d, sz len) {
  cmt_shim * s = p;
  sz i;
  FATAL_UNLESS(at <= s->n + 7 && len <= s->n + 7 - at, "comment read beyond end");
  Fi(len, d[i] = at + i < 7 ? (u8) "\003vorbis"[at + i] : s->in[at + i - 7]);
}

static void shim_write(void * p, const u8 * d, sz len) {
  cmt_shim * s = p;
  sz i;
  Fi(len,
    if (s->at >= 7) {
      FATAL_UNLESS(s->at - 7 < s->n, "corrupt FLAC comment block");
      s->out[s->at - 7] = d[i];
    }
    s->at++);
}

static int shim_bit(void * p, u32 prob, int bit) {
  return fl_bitp(p, prob, bit);
}

static void meta_comment(fx * x, u8 * b, sz n) {
  cmt_shim s;
  cmt_io io;
  s.x = x;  s.in = b;  s.out = b;  s.n = n;  s.at = 0;
  io.enc = x->rc.d == NULL;  io.input = &s;  io.read = shim_read;
  io.coder = &x->rc;  io.bit = shim_bit;  io.output = &s;  io.write = shim_write;
  cmt_code(&io, n + 7, 0);
  FATAL_UNLESS(io.enc || s.at == n + 7, "corrupt FLAC comment block");
}

static int pic_ok(const u8 * b, sz n) {
  sz at = 4;
  u32 v;
  int i;
  if (n < 32) return 0;
  for (i = 0; i < 2; i++) {
    if (n - at < 4) return 0;
    v = rd32be(b + at);  at += 4;
    if (v > n - at) return 0;
    at += v;
  }
  if (n - at < 20) return 0;
  return rd32be(b + at + 16) == n - at - 20;
}

static void meta_picture(fx * x, u8 * b, sz n) {
  sz at = 0, i;
  int k;
  u32 v;
  for (k = 0; k < 8; k++) {
    if (x->rc.d) FATAL_UNLESS(n - at >= 4, "corrupt FLAC picture");
    v = k == 7 ? (u32) (n - at - 4) : rd32be(b + at);
    if (k == 7) {
      FATAL_UNLESS(xbit(x, &x->sk[2], 1), "corrupt FLAC picture");
    } else v = xnum(x, NM_PIC, v);
    if (x->rc.d) {
      b[at] = (u8) (v >> 24);  b[at + 1] = (u8) (v >> 16);
      b[at + 2] = (u8) (v >> 8);  b[at + 3] = (u8) v;
    }
    at += 4;
    if (k == 1 || k == 2) {
      FATAL_UNLESS(v <= n - at, "corrupt FLAC picture");
      Fi(v, b[at + i] = xbyte(x, 1, i ? b[at + i - 1] : 0, b[at + i]));
      at += v;
    }
  }
  xraw(x, b + at, n - at);
}

static void meta_seek(fx * x, u8 * b, sz n) {
  sz i;
  uint64_t ps = 0, po = 0;
  u32 pf = 0;
  for (i = 0; i < n; i += 18) {
    u8 * p = b + i;
    uint64_t s = 0, o = 0, z;
    u32 f = rd16be(p + 16);
    int k;
    for (k = 0; k < 8; k++) { s = s << 8 | p[k];  o = o << 8 | p[8 + k]; }
    if (xbit(x, &x->sk[0], s == ~(uint64_t) 0)) {
      s = ~(uint64_t) 0;
      o = xnum64(x, NM_SEEK, o);
      f = (u32) fl_raw(&x->rc, f, 16);
    } else {
      s = ps + xnum64(x, NM_SEEK, s - ps);
      o = po + xnum64(x, NM_SEEK2, o - po);
      if (!xbit(x, &x->sk[1], f == pf)) f = (u32) fl_raw(&x->rc, f, 16);
      else f = pf;
      ps = s;  po = o;  pf = f;
    }
    for (z = s, k = 7; k >= 0; k--) { p[k] = (u8) z;  z >>= 8; }
    for (z = o, k = 7; k >= 0; k--) { p[8 + k] = (u8) z;  z >>= 8; }
    wr16be(p + 16, f);
  }
}

static void meta_info(fx * x, u8 * b) {
  u32 a = rd16be(b), c = rd16be(b + 2);
  a = (u32) fl_raw(&x->rc, a, 16);
  if (!xbit(x, &x->sk[2], c == a)) c = (u32) fl_raw(&x->rc, c, 16);
  else c = a;
  wr16be(b, a);  wr16be(b + 2, c);
  xraw(x, b + 4, 30);
}

static void meta_body(fx * x, int type, u8 * b, sz n) {
  int dec = x->rc.d != NULL, kind;
  if (type == 0 && n == 34) { meta_info(x, b);  goto done; }
  if (type == 1) {
    sz i;
    int z = 1;
    if (!dec) Fi(n, if (b[i]) { z = 0;  break; });
    if (x->npz < 8 && xbit(x, &x->pz, z)) {
      memset(b, 0, n);  x->npz++;
      goto done;
    }
  }
  kind = type == 3 && n % 18 == 0 ? 1 : type == 4 ? 2
       : type == 6 && (dec || pic_ok(b, n)) ? 3 : 0;
  if (type == 6) kind = xbit(x, &x->sk[2], kind == 3) ? 3 : 0;
  switch (kind) {
  case 1: meta_seek(x, b, n);  break;
  case 2: meta_comment(x, b, n);  break;
  case 3: meta_picture(x, b, n);  break;
  default: xbytes(x, 0, b, n);
  }
done:
  if (type == 0 && n >= 18 && !x->bps) {
    x->bps = ((b[12] & 1) << 4 | b[13] >> 4) + 1;
    x->nch = ((b[12] >> 1) & 7) + 1;
  }
}

/*  A block: its header (h, four bytes) and body; the decoder writes both.  */
static void meta_block(fx * x, u8 * h, const u8 * body, int ogg) {
  int dec = x->rc.d != NULL, type;
  u32 n = dec ? 0 : (u32) h[1] << 16 | (u32) h[2] << 8 | h[3];
  u8 * b;
  FL_SITE(P_LMETA);
  type = (int) fl_sym(&x->rc, x->mt[ogg], 7, h[0] & 127u);
  h[0] = (u8) (type | xbit(x, &x->last[ogg], h[0] >> 7) << 7);
  if (!xbit(x, &x->ssame, type == 0 && n == 34)) n = xnum(x, NM_META, n);
  else n = 34;
  FATAL_UNLESS(n < (1u << 24), "corrupt FLAC metadata length");
  h[1] = (u8) (n >> 16);  h[2] = (u8) (n >> 8);  h[3] = (u8) n;
  if (dec) {
    FATAL_UNLESS(!rc_dec_spent(x->rc.d), "corrupt FLAC archive");
    put(x, h, 4);
  }
  b = scratch(x, n);
  if (!dec) memcpy(b, body, n);
  meta_body(x, type, b, n);
  if (dec) put(x, b, n);
}

/*  ----  frames  ----  */

static void need_side(fx * x) {
  if (!x->S) {
    x->S = fl_side_new(x->cfg - FLAC_CFG0, x->nch, x->bps);
    fl_blk_init(&x->k);
  }
}

static int stereo_ok(fl_blk * k) {
  const fl_frame * f = &k->f;
  u32 i;
  if (f->chc < 8) return 1;
  Fi(f->bs,
    i32 l = k->x[0][i], r = k->x[1][i], a, b;
    switch (f->chc) {
    case FC_LS: a = l;  b = l - r;  break;
    case FC_RS: a = l - r;  b = r;  break;
    default: a = (i32) (((int64_t) l + r) >> 1);  b = l - r;
    }
    if (a != k->sig[0][i] || b != k->sig[1][i]) return 0);
  return 1;
}

/*  How many bytes of b make a frame the model takes: 0 when none, and
    *len the bytes of a frame that reads but cannot be modelled.  */
static sz frame_at(fx * x, const u8 * b, sz n, sz * len) {
  sz m;
  *len = 0;
  if (x->bps < 4) return 0;
  need_side(x);
  m = fl_parse(&x->k, b, n, x->bps);
  if (!m) return 0;
  *len = m;
  if (!fl_modelable(&x->k) || !stereo_ok(&x->k)) return 0;
  if (fl_write(&x->k) != m || memcmp(x->k.out, b, m)) return 0;
  return m;
}

static sz code_frame(fx * x) {
  sz m = 0;
  need_side(x);
  fl_side_frame(x->S, &x->rc, &x->k);
  if (x->rc.d) {
    FATAL_UNLESS(!rc_dec_spent(x->rc.d), "corrupt FLAC archive");
    m = fl_write(&x->k);
    put(x, x->k.out, m);
  }
  return m;
}

/*  n bytes kept as they are: from the input at at, or from b when set.  */
static sz code_raw(fx * x, sz at, const u8 * b, sz n) {
  u8 * t;
  int prev = 0;
  sz r;
  FL_SITE(P_LMETA);
  r = n = (sz) xnum64(x, NM_RAW, n);
  FATAL_UNLESS(!x->rc.d || n <= x->out->cap - x->out->len,
               "corrupt FLAC raw length");
  t = scratch(x, MIN(n, (sz) 1 << 20));
  while (n) {
    sz take = MIN(n, (sz) 1 << 20), i;
    if (!x->rc.d) memcpy(t, b ? b : see(x, at, take), take);
    Fi(take, t[i] = xbyte(x, 1, prev, t[i]);  prev = t[i]);
    if (x->rc.d) {
      FATAL_UNLESS(!rc_dec_spent(x->rc.d), "corrupt FLAC archive");
      put(x, t, take);
    }
    if (b) b += take;
    at += take;  n -= take;
  }
  return r;
}

static int el_code(fx * x, int prev, int el) {
  return (int) fl_sym(&x->rc, x->el[prev], 2, (u32) el);
}

/*  ----  native streams  ----  */

static sz id3_len(const u8 * b, sz n) {
  if (n < 10 || memcmp(b, "ID3", 3) || b[3] == 0xFF || b[4] == 0xFF ||
      (b[6] | b[7] | b[8] | b[9]) & 0x80)
    return 0;
  return 10 + ((sz) b[6] << 21 | (sz) b[7] << 14 | (sz) b[8] << 7 | b[9]) +
         (b[5] & 0x10 ? 10 : 0);
}

static sz native_start(blr_file * f) {
  sz at = 0;
  u8 b[10];
  for (;;) {
    sz l;
    if (f->len - at < 10) break;
    bf_read(f, at, b, 10);
    l = id3_len(b, 10);
    if (!l) break;
    if (l > f->len - at) return SIZE_MAX;
    at += l;
  }
  if (f->len - at < 4) return SIZE_MAX;
  bf_read(f, at, b, 4);
  return memcmp(b, "fLaC", 4) ? SIZE_MAX : at;
}

/*  The metadata must chain to its last block inside the file, with
    STREAMINFO first, or the file is refused.  */
static int native_valid(blr_file * f, sz at) {
  u8 h[4];
  int first = 1;
  at += 4;
  for (;;) {
    sz n;
    if (f->len - at < 4) return 0;
    bf_read(f, at, h, 4);
    n = (sz) h[1] << 16 | (sz) h[2] << 8 | h[3];
    if (first && ((h[0] & 127) || n < 18)) return 0;
    if ((h[0] & 127) == 127 || n > f->len - at - 4) return 0;
    at += 4 + n;  first = 0;
    if (h[0] & 0x80) return 1;
  }
}

/*  The next offset after at where a frame reads with both CRCs right.  */
static sz resync(fx * x, sz at) {
  sz len = x->in->len;
  for (at++; at + 6 <= len;) {
    sz n = MIN(FL_PEEK, len - at), lim = n < FL_PEEK ? n - 1 : n / 2, j;
    const u8 * b = see(x, at, n);
    for (j = 0; j < lim; j++) {
      if (b[j] != 0xFF || (b[j + 1] & 0xFE) != 0xF8) continue;
      if (fl_parse(&x->k, b + j, n - j, x->bps) && !x->k.f.bad8 &&
          !x->k.f.bad16)
        return at + j;
    }
    at += lim;
  }
  return len;
}

static void native_enc(fx * x) {
  blr_file * f = x->in;
  sz at = native_start(f), len = f->len, pos;
  int prev = EL_META;
  u8 h[4];
  code_raw(x, 0, NULL, at);
  pos = at + 4;
  for (;;) {
    sz n;
    u8 last;
    bf_read(f, pos, h, 4);
    n = (sz) h[1] << 16 | (sz) h[2] << 8 | h[3];
    last = h[0] >> 7;
    meta_block(x, h, see(x, pos + 4, n), 0);
    pos += 4 + n;
    if (last) break;
  }
  need_side(x);
  blr_progress_begin(x->path, "encoding", len);
  while (pos < len) {
    sz rl, m = frame_at(x, see(x, pos, MIN(FL_PEEK, len - pos)),
                        MIN(FL_PEEK, len - pos), &rl);
    if (!m && !rl && len - pos > FL_PEEK)
      m = frame_at(x, see(x, pos, MIN(FL_MAXFRAME, len - pos)),
                   MIN(FL_MAXFRAME, len - pos), &rl);
    if (m) {
      prev = el_code(x, prev, EL_FRAME);
      code_frame(x);
      pos += m;
    } else {
      sz to = rl ? pos + rl : resync(x, pos);
      prev = el_code(x, prev, EL_RAW);
      code_raw(x, pos, NULL, to - pos);
      pos = to;
    }
    blr_progress_update(pos);
  }
  el_code(x, prev, EL_END);
  blr_progress_end();
}

static void native_dec(fx * x) {
  int prev = EL_META;
  u8 h[4];
  code_raw(x, 0, NULL, 0);
  put(x, (const u8 *) "fLaC", 4);
  do meta_block(x, h, NULL, 0);  while (!(h[0] & 0x80));
  blr_progress_begin(x->path, "decoding", x->out->cap);
  for (;;) {
    int el = el_code(x, prev, 0);
    if (el == EL_END) break;
    FATAL_UNLESS(!rc_dec_spent(x->rc.d), "corrupt FLAC archive");
    FATAL_UNLESS(el == EL_FRAME || el == EL_RAW, "corrupt FLAC element");
    if (el == EL_FRAME) {
      FATAL_UNLESS(x->bps >= 4 && x->bps <= 32, "corrupt FLAC stream");
      code_frame(x);
    } else code_raw(x, 0, NULL, 0);
    prev = el;
    blr_progress_update(x->out->len);
  }
  blr_progress_end();
}

/*  ----  Ogg streams  ----  */

/*  A page is the next nseg segments of the packets coded so far: the coder
    codes nseg, then packets until that many segments wait, then the rest
    of the header against what those segments tell.  */

static void q_push(fx * x, sz len, int open, uint64_t smp) {
  fqueue * q = &x->q;
  sz n = open ? len / 255 : len / 255 + 1, i;
  if (q->lh && q->lh >= q->ln / 2) {
    memmove(q->lace, q->lace + q->lh, q->ln - q->lh);
    memmove(q->smp, q->smp + q->lh, (q->ln - q->lh) * sizeof *q->smp);
    q->ln -= q->lh;  q->lh = 0;
  }
  FATAL_UNLESS(!x->rc.d || q->ln - q->lh + n <= x->out->cap + 255,
               "corrupt Ogg FLAC lacing");
  q->lace = xgrow(q->lace, &q->lcap, q->ln + n, 1, 4096);
  q->smp = xgrow(q->smp, &q->scap, q->ln + n, sizeof *q->smp, 4096);
  Fi(n, q->lace[q->ln + i] = 255;  q->smp[q->ln + i] = 0);
  if (!open) { q->lace[q->ln + n - 1] = (u8) (len % 255);  q->smp[q->ln + n - 1] = smp; }
  q->ln += n;
}

/*  The packet b (encoder) of len bytes; open when it runs past the end.  */
static void ogg_packet(fx * x, const u8 * b, sz len, int open, int * prev) {
  int dec = x->rc.d != NULL, el = EL_RAW;
  uint64_t smp = 0;
  if (!dec) {
    sz rl, n;
    if (open) el = EL_RAW;
    else if (len >= 17 && !memcmp(b, "\177FLAC", 5) && !memcmp(b + 9, "fLaC", 4) &&
             (n = (sz) b[14] << 16 | (sz) b[15] << 8 | b[16]) == len - 17)
      el = EL_MAP;
    else if (len >= 4 && (b[0] & 127) != 127 &&
             ((sz) b[1] << 16 | (sz) b[2] << 8 | b[3]) == len - 4)
      el = EL_META;
    else if (len && frame_at(x, b, len, &rl) == len) el = EL_FRAME;
  }
  el = el_code(x, *prev, el);
  *prev = el;
  switch (el) {
  case EL_MAP: {
    u8 h[17];
    if (!dec) memcpy(h, b, 17);
    memcpy(h, "\177FLAC", 5);  memcpy(h + 9, "fLaC", 4);
    xbytes(x, 0, h + 5, 4);
    if (dec) put(x, h, 13);
    meta_block(x, h + 13, dec ? NULL : b + 17, 1);
    len = 17 + ((sz) h[14] << 16 | (sz) h[15] << 8 | h[16]);
    break; }
  case EL_META: {
    u8 h[4];
    if (!dec) memcpy(h, b, 4);
    meta_block(x, h, dec ? NULL : b + 4, 1);
    len = 4 + ((sz) h[1] << 16 | (sz) h[2] << 8 | h[3]);
    break; }
  case EL_FRAME:
    FATAL_UNLESS(x->bps >= 4 && x->bps <= 32, "corrupt Ogg FLAC stream");
    { sz m = code_frame(x);
      if (dec) len = m; }
    smp = x->k.f.bs;
    break;
  default:
    open = xbit(x, &x->ptok, open);
    len = code_raw(x, 0, b, len);
    FATAL_UNLESS(!open || (len && len % 255 == 0), "corrupt Ogg FLAC packet");
  }
  q_push(x, len, open, smp);
}

/*  The header of a page with its nseg segments waiting in the queue.  */
static void ogg_head(fx * x, fpage * p, int first) {
  fqueue * q = &x->q;
  int done = 0, i;
  uint64_t pred;
  Fi(p->nseg,
    if (q->lace[q->lh + i] != 255) { done = 1;  x->cum += q->smp[q->lh + i]; });
  pred = done ? x->cum + x->gd : ~(uint64_t) 0;
  p->type = (u8) fl_sym(&x->rc, x->ptyp[x->cont + 2 * first], 8, p->type);
  if (p->nseg) x->cont = q->lace[q->lh + p->nseg - 1] == 255;
  if (!xbit(x, &x->gsame, p->gran == pred)) {
    p->gran = fl_raw(&x->rc, p->gran, 64);
    if (done) x->gd = p->gran - x->cum;
  } else p->gran = pred;
  if (!xbit(x, &x->seq, first ? p->seq == 0 : p->seq == x->pseq + 1))
    p->seq = (u32) fl_raw(&x->rc, p->seq, 32);
  else p->seq = first ? 0 : x->pseq + 1;
  x->pseq = p->seq;
  if (!xbit(x, &x->crc, p->crcok)) p->crc = (u32) fl_raw(&x->rc, p->crc, 32);
  else p->crcok = 1;
}

/*  The pages from the start of f in one stream, with their segments.  */
static fpage * ogg_scan(blr_file * f, sz * np, u8 ** lace, sz * nl, sz * end) {
  fpage * pg = NULL;
  u8 * page = xmalloc(OGG_HDRMIN + 255 + 255 * 255);
  sz cap = 0, lcap = 0, at = 0;
  u32 serial = 0;
  *np = 0;  *lace = NULL;  *nl = 0;
  for (;;) {
    ogg_page p;
    sz got = ogg_read(f, at, &p, page);
    if (!got || (*np && (p.serial != serial || p.type & 2)) ||
        (!*np && !(p.type & 2)) || p.type > 7)
      break;
    if (*np && pg[*np - 1].type & 4) break;
    serial = p.serial;
    pg = xgrow(pg, &cap, *np + 1, sizeof *pg, 256);
    pg[*np].off = at;  pg[*np].type = p.type;
    pg[*np].gran = (uint64_t) p.ghi << 32 | p.glo;
    pg[*np].seq = p.seq;  pg[*np].crc = rd32le(page + 22);
    pg[*np].crcok = (u8) ogg_crc_ok(page, got);  pg[*np].nseg = (u8) p.nseg;
    *lace = xgrow(*lace, &lcap, *nl + (sz) p.nseg, 1, 4096);
    memcpy(*lace + *nl, page + OGG_HDRMIN, (sz) p.nseg);
    *nl += (sz) p.nseg;  (*np)++;  at += got;
  }
  xfree(page);
  *end = at;
  return pg;
}

/*  Reads len bytes of packet data from offset at of the pages' bodies.  */
typedef struct { const fpage * pg;  sz np, i;  uint64_t base; } fbody;

static void body_read(fx * x, fbody * c, const u8 * lace, sz * lat,
                      uint64_t at, u8 * out, sz len) {
  while (len) {
    sz bl = 0, j, off, take;
    for (;;) {
      const fpage * p = c->pg + c->i;
      bl = 0;
      Fj((sz) p->nseg, bl += lace[*lat + j]);
      if (at < c->base + bl) break;
      c->base += bl;  *lat += p->nseg;  c->i++;
      FATAL_UNLESS(c->i < c->np, "Ogg FLAC packet beyond the pages");
    }
    off = (sz) (at - c->base);
    take = MIN(len, bl - off);
    bf_read(x->in, c->pg[c->i].off + OGG_HDRMIN + c->pg[c->i].nseg + off, out, take);
    out += take;  at += take;  len -= take;
  }
}

static void ogg_enc(fx * x) {
  sz np, nl, end, i, li = 0, blat = 0;
  u8 * lace;
  fpage * pg = ogg_scan(x->in, &np, &lace, &nl, &end);
  fbody bc;
  uint64_t data = 0;
  u8 * pk = NULL;
  sz pcap = 0;
  int prev = EL_META;
  u32 serial;
  FATAL_UNLESS(np > 0, "%s: no Ogg page", x->path);
  bc.pg = pg;  bc.np = np;  bc.i = 0;  bc.base = 0;
  xnum64(x, NM_PAGES, np);
  { u8 b[4];
    bf_read(x->in, 14, b, 4);
    serial = (u32) fl_raw(&x->rc, rd32le(b), 32); }
  (void) serial;
  blr_progress_begin(x->path, "encoding", x->in->len);
  for (i = 0; i < np; i++) {
    fpage * p = pg + i;
    p->nseg = (u8) fl_sym(&x->rc, x->pseg[i ? pg[i - 1].nseg : 0], 8, p->nseg);
    while (x->q.ln - x->q.lh < p->nseg) {
      sz len = 0, j = li;
      int open;
      while (j < nl && lace[j] == 255) len += 255, j++;
      open = j == nl;
      if (!open) len += lace[j++];
      FATAL_UNLESS(j > li, "Ogg FLAC lacing ran out");
      pk = xgrow(pk, &pcap, len + 1, 1, 65536);
      body_read(x, &bc, lace, &blat, data, pk, len);
      ogg_packet(x, pk, len, open, &prev);
      data += len;  li = j;
    }
    ogg_head(x, p, i == 0);
    x->q.lh += p->nseg;
    blr_progress_update(p->off);
  }
  code_raw(x, end, NULL, x->in->len - end);
  blr_progress_end();
  xfree(pk);  xfree(pg);  xfree(lace);
}

static void ogg_dec(fx * x) {
  uint64_t np = xnum64(x, NM_PAGES, 0), i;
  u8 * page = xmalloc(OGG_HDRMIN + 255 + 255 * 255);
  u32 serial = (u32) fl_raw(&x->rc, 0, 32);
  fqueue * q = &x->q;
  int prev = EL_META;
  u8 pn = 0;
  FATAL_UNLESS(np && np <= x->out->cap / OGG_HDRMIN, "corrupt Ogg FLAC page count");
  blr_progress_begin(x->path, "decoding", x->out->cap);
  for (i = 0; i < np; i++) {
    fpage p;
    sz bl = 0, j, n;
    memset(&p, 0, sizeof p);
    p.nseg = pn = (u8) fl_sym(&x->rc, x->pseg[pn], 8, 0);
    while (q->ln - q->lh < p.nseg) ogg_packet(x, NULL, 0, 0, &prev);
    ogg_head(x, &p, i == 0);
    FATAL_UNLESS(!rc_dec_spent(x->rc.d), "corrupt Ogg FLAC archive");
    memcpy(page, "OggS", 4);  page[4] = 0;  page[5] = p.type;
    wr32le(page + 6, (u32) p.gran);  wr32le(page + 10, (u32) (p.gran >> 32));
    wr32le(page + 14, serial);  wr32le(page + 18, p.seq);
    page[26] = p.nseg;
    Fj((sz) p.nseg, page[OGG_HDRMIN + j] = q->lace[q->lh + j];  bl += q->lace[q->lh + j]);
    q->lh += p.nseg;
    FATAL_UNLESS(bl <= q->bn - q->bh, "corrupt Ogg FLAC page");
    n = OGG_HDRMIN + p.nseg;
    if (bl) memcpy(page + n, q->b + q->bh, bl);
    q->bh += bl;  n += bl;
    if (p.crcok) ogg_crc_set(page, n);
    else wr32le(page + 22, p.crc);
    x->ogg = 0;  put(x, page, n);  x->ogg = 1;
    blr_progress_update(x->out->len);
  }
  FATAL_UNLESS(q->ln == q->lh && q->bn == q->bh, "corrupt Ogg FLAC stream");
  x->ogg = 0;
  code_raw(x, 0, NULL, 0);
  blr_progress_end();
  xfree(page);
}

/*  ----  archives  ----  */

static void put_head(u8 * h, int eng, int cfg, uint64_t n) {
  memcpy(h, ARC_MAGIC, ARC_MAGLEN);
  h[ARC_MAGLEN] = ARC_VERSION;  h[ARC_MAGLEN + 1] = ARC_KFLAC;
  h[ARC_MAGLEN + 2] = (u8) eng;  h[ARC_MAGLEN + 3] = (u8) (cfg - FLAC_CFG0);
  wr64le(h + ARC_MAGLEN + 4, n);  wr32le(h + ARC_MODHDR, arc_sum_get());
}

int flac_kind(const u8 * b, sz n) {
  sz at = 0, l;
  while ((l = id3_len(b + at, n - at)) && l <= n - at) at += l;
  if (n - at >= 4 && !memcmp(b + at, "fLaC", 4)) return FLAC_NATIVE;
  if (n >= 28 && !memcmp(b, "OggS", 4)) {
    sz p = 27 + (sz) b[26];
    if (p + 5 <= n && !memcmp(b + p, "\177FLAC", 5)) return FLAC_OGG;
  }
  return 0;
}

int flac_sniff(const char * path) {
  blr_file * f;
  u8 b[64];
  int n = bf_peek(path, b, sizeof b, NULL), k;
  if (n < 4) return 0;
  if (!memcmp(b, "OggS", 4)) return flac_kind(b, (sz) n);
  if (!memcmp(b, "fLaC", 4)) return FLAC_NATIVE;
  if (n < 10 || !id3_len(b, (sz) n)) return 0;
  f = bf_open(path, 0);
  k = native_start(f) != SIZE_MAX ? FLAC_NATIVE : 0;
  bf_close(f);
  return k;
}

int flac_is_archive(const char * path) {
  u8 b[ARC_HDRLEN + 1];
  int n = bf_peek(path, b, sizeof b, NULL);
  if (n < (int) sizeof b || !arc_is_flac(b, (sz) n)) return 0;
  return b[ARC_MAGLEN + 2] & FE_OGG ? FLAC_OGG : FLAC_NATIVE;
}

static void fx_init(fx * x, int cfg) {
  int i;
  memset(x, 0, sizeof *x);
  x->cfg = cfg;
  Fi(2 * 256 * 256, (&x->bp[0][0][0])[i] = RC_PINIT);
  Fi(NM_N, mdl_init(x->nm + i, &NCFG));
}

static void fx_free(fx * x) {
  int i;
  Fi(NM_N, mdl_free(x->nm + i));
  xfree(x->q.lace);  xfree(x->q.smp);  xfree(x->q.b);
  if (x->S) { fl_side_free(x->S);  fl_blk_free(&x->k); }
  xfree(x->wb);  xfree(x->t);
}

int flac_pack(const char * in, const char * out, int cfg) {
  fx * x;
  u8 h[FLA_HDR];
  sz len;
  int kind, ogg;
  blr_file * f;
  FATAL_UNLESS(flac_config(cfg), "no FLAC configuration %d", cfg);
  f = bf_open(in, 0);
  len = f->len;
  { u8 b[64];
    sz n = MIN(len, sizeof b);
    bf_read(f, 0, b, n);
    kind = n >= 4 && !memcmp(b, "OggS", 4) ? flac_kind(b, n) : 0; }
  if (!kind) {
    sz at = native_start(f);
    kind = at != SIZE_MAX && native_valid(f, at) ? FLAC_NATIVE : 0;
  }
  if (!kind) {
    bf_close(f);
    blr_say("%s: not a valid FLAC stream", in);
    return BLR_EXIT_REFUSED;
  }
  ogg = kind == FLAC_OGG ? FE_OGG : 0;
  x = xmalloc(sizeof *x);
  fx_init(x, cfg);
  x->in = f;  x->kind = kind;  x->path = in;
  x->out = bf_open(out, 1);
  put_head(h, FE_CODE | ogg, cfg, len);
  bf_write(x->out, 0, h, FLA_HDR);
  rc_enc_file(&x->e, x->out);
  x->rc.e = &x->e;  x->rc.d = NULL;
  if (ogg) ogg_enc(x);
  else native_enc(x);
  rc_enc_finish(&x->e);
  bf_close(x->out);  bf_close(f);
  fx_free(x);  xfree(x);
  return BLR_EXIT_OK;
}

int flac_unpack(const char * in, const char * out) {
  blr_file * f = bf_open(in, 0);
  u8 h[FLA_HDR];
  uint64_t n;
  int eng, cfg;
  fx * x;
  if (f->len < FLA_HDR) { bf_close(f);  FATAL("%s: not a FLAC archive", in); }
  bf_read(f, 0, h, FLA_HDR);
  if (!arc_is(h, FLA_HDR) || h[ARC_MAGLEN + 1] != ARC_KFLAC) {
    bf_close(f);  FATAL("%s: not a FLAC archive", in);
  }
  eng = h[ARC_MAGLEN + 2];  cfg = FLAC_CFG0 + h[ARC_MAGLEN + 3];
  n = rd64le(h + ARC_MAGLEN + 4);
  FATAL_UNLESS(n <= SIZE_MAX, "%s: too large for this build", in);
  FATAL_UNLESS((eng & ~FE_OGG) == FE_CODE && flac_config(cfg),
               "%s: unknown FLAC engine %d/%d", in, eng, cfg);
  x = xmalloc(sizeof *x);
  fx_init(x, cfg);
  x->in = f;  x->path = in;
  x->out = bf_open(out, 1);
  bf_cap(x->out, (sz) n);
  rc_dec_file(&x->d, f, FLA_HDR, f->len - FLA_HDR);
  x->rc.d = &x->d;  x->rc.e = NULL;
  x->ogg = (eng & FE_OGG) != 0;
  if (x->ogg) ogg_dec(x);
  else native_dec(x);
  FATAL_UNLESS(x->out->len == n && !rc_dec_spent(&x->d),
               "%s: corrupt FLAC archive", in);
  rc_dec_free(&x->d);
  bf_close(x->out);  bf_close(f);
  fx_free(x);  xfree(x);
  return BLR_EXIT_OK;
}

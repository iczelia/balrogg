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

#include "speex/sx.h"
#include "fmt/cmt.h"
#include "fmt/rep.h"
#include "sys/file.h"

#define SP_HEAD    80
#define SP_MAXHDR  1024
#define SP_CMT     7
#define SP_STREAMS 1

#define SC_PAGE  0
#define SC_SAME  6
#define SC_HEAD  7
#define SC_BYTE  8
#define SC_N     (SC_BYTE + 256)

enum { SP_STOP, SP_NEXT, SP_LINK };

static const u8 sp_model[SP_HEAD + 1] =
  "Speex   1.2.1\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\1\0\0\0P\0\0\0\200>\0\0\1\0\0\0"
  "\4\0\0\0\1\0\0\0\377\377\377\377@\1\0\0\0\0\0\0\1\0\0\0\0\0\0\0\0\0\0\0\0\0"
  "\0";

typedef struct {
  rc_enc * e;
  rc_dec * d;
  sx_ctx sx;
  rep_ctx * rp;
  ogg_hdr h;
  u16 p[SC_N];
  int kind, nhdr, w;
  u32 step;
  const char * in;
} sp_ctx;

static int sp_bit(sp_ctx * c, int at, int v) {
  if (c->d) return rc_dec_bit(c->d, c->p + at);
  rc_enc_bit(c->e, c->p + at, v);
  return v;
}

static int sp_byte(sp_ctx * c, int v) {
  int k = 1, i;
  for (i = 7; i >= 0; i--) k = k * 2 + sp_bit(c, SC_BYTE + k, v >> i & 1);
  return k & 255;
}

static int sp_page(sp_ctx * c, int v) {
  int k = sp_bit(c, SC_PAGE + 2 * c->kind, v != SP_NEXT);
  if (k) k = sp_bit(c, SC_PAGE + 2 * c->kind + 1, v == SP_LINK) ? SP_LINK : SP_STOP;
  else k = SP_NEXT;
  c->kind = k;
  return k;
}

static int sp_nhdr(const u8 * b, sz n) {
  return 2 + (int) (n >= SP_HEAD ? MIN(rd32le(b + 68), SP_MAXHDR) : 0);
}

static void sp_params(sp_ctx * c, const u8 * b, sz n) {
  int mode = SX_NLAY - 1, fpp = 1;
  if (n >= SP_HEAD) {
    mode = (int) MIN(rd32le(b + 40), SX_NLAY - 1);
    fpp = (int) MIN(rd32le(b + 64), 255);
  }
  c->nhdr = sp_nhdr(b, n);
  c->step = (u32) MAX(fpp, 1) * ((u32) SX_FRAME << mode);
  sx_begin(&c->sx, mode + 1, fpp);
}

static void sp_head(sp_ctx * c, u8 * b, sz n) {
  sz i;
  Fi(n,
    const int m = i < SP_HEAD ? sp_model[i] : 0;
    if (sp_bit(c, SC_HEAD, b[i] != m)) b[i] = (u8) sp_byte(c, b[i]);
    else b[i] = (u8) m);
  sp_params(c, b, n);
}

typedef struct { sp_ctx * c;  u8 * b;  sz n, at; } sp_text;

static void text_read(void * p, sz at, u8 * d, sz len) {
  const sp_text * s = p;
  sz i;
  FATAL_UNLESS(at <= s->n + SP_CMT && len <= s->n + SP_CMT - at,
               "comment read beyond end");
  Fi(len,
    d[i] = at + i < SP_CMT ? (u8) "\003vorbis"[at + i]
                           : s->b[at + i - SP_CMT]);
}

static void text_write(void * p, const u8 * d, sz len) {
  sp_text * s = p;
  sz i;
  Fi(len,
    if (s->at >= SP_CMT) {
      FATAL_UNLESS(s->at - SP_CMT < s->n, "corrupt Speex comments");
      s->b[s->at - SP_CMT] = d[i];
    }
    s->at++);
}

static int text_bit(void * p, u32 prob, int bit) {
  sp_ctx * c = p;
  if (c->d) return rc_dec_bit_raw(c->d, prob);
  rc_enc_bit_raw(c->e, prob, bit);
  return bit;
}

static void sp_comment(sp_ctx * c, u8 * b, sz n) {
  sp_text s;
  cmt_io io;
  s.c = c;  s.b = b;  s.n = n;  s.at = 0;
  io.enc = c->d == NULL;  io.input = &s;  io.read = text_read;
  io.coder = c;  io.bit = text_bit;  io.output = &s;  io.write = text_write;
  cmt_code(&io, n + SP_CMT, 0);
  FATAL_UNLESS(io.enc || s.at == n + SP_CMT, "corrupt Speex comments");
}

static sz sp_packet(sp_ctx * c, u8 * b, sz n, int free_len) {
  sz i;
  if (c->w >= c->nhdr) {
    sz got = n;
    if (!c->d) {
      if (!c->rp || !rep_enc(c->rp, b, n)) sx_enc(&c->sx, c->e, b, n);
      return n;
    }
    if (!c->rp || !rep_dec(c->rp, b, n, &got)) {
      got = sx_dec(&c->sx, c->d, b, n);
      if (c->rp) rep_put(c->rp, b, got);
    }
    FATAL_UNLESS(free_len || got == n, "%s: invalid Speex packet length", c->in);
    return got;
  }
  if (!c->w) sp_head(c, b, n);
  else if (c->w == 1) sp_comment(c, b, n);
  else Fi(n, b[i] = (u8) sp_byte(c, b[i]));
  c->w++;
  return n;
}

static void sp_link(sp_ctx * c) {
  ogg_hdr_reset(&c->h);
  c->w = 0;  c->nhdr = 2;  c->step = 0;
}

static void sp_open(sp_ctx * c, rc_enc * e, rc_dec * d, int cfg,
                    const char * in) {
  c->e = e;  c->d = d;  c->kind = 0;  c->in = in;  c->rp = NULL;
  mdl_adapt();
  FATAL_UNLESS(sx_init(&c->sx, cfg), "%s: no Speex configuration %d", in, cfg);
  ogg_hdr_init(&c->h);
  rc_probs_init(c->p, SC_N);
  sp_link(c);  sp_params(c, NULL, 0);
}

static void sp_close(sp_ctx * c) {
  sx_free(&c->sx);  ogg_hdr_free(&c->h);  rep_free(c->rp);
}

static int enc_pages(blr_file * f, archive * a, int cfg, const char * in) {
  sp_ctx * c = xmalloc(sizeof *c);
  rc_enc e, er;
  u8 * page = xmalloc(OGG_MAXPAGE), * next = xmalloc(OGG_MAXPAGE), * jb = NULL,
     df[OGG_MAXSEG];
  sz at = 0, jc = 0;
  int cont = 0, j, ns;
  rc_enc_file(&e, arc_newstream(a));
  sp_open(c, &e, NULL, cfg, in);
  if (rep_worth(f, 2, NULL)) {
    rc_enc_file(&er, arc_newstream(a));  c->rp = rep_new(&er, NULL);
  }
  while (at < f->len) {
    ogg_page p;
    const sz got = ogg_read(f, at, &p, page);
    u8 * b = page + OGG_HDRMIN + p.nseg;
    const u8 * o;
    int w, nh, first;
    u32 ends = 0;
    FATAL_UNLESS(got != 0, "%s: no Ogg page at %lu", in, (unsigned long) at);
    at += got;
    first = (p.type & 2) != 0;
    if (first) { sp_link(c);  cont = 0; }
    sp_page(c, first ? SP_LINK : SP_NEXT);
    w = c->w;  nh = c->nhdr;  o = b;
    Fj(p.np,
      const int open = j == 0 && p.type & 1 && cont;
      df[j] = (u8) (ogg_whole(&p, j) && p.plen[j] && w >= nh);
      if (!w && !open && p.plen[j]) nh = sp_nhdr(o, p.plen[j]);
      if (!open && p.plen[j]) w++;
      o += p.plen[j]);
    ogg_hdr_enc(&c->h, &e, &p, first, df);
    Fj(p.np,
      const sz pl = p.plen[j];
      const int split = j == p.np - 1 && p.tail;
      if (j == 0 && p.type & 1 && cont) {
        b += pl;
        if (!split) { cont = 0;  ends++; }
        continue;
      }
      if (!pl) continue;
      if (split) {
        const sz more = ogg_cont(f, at, f->len, next, NULL);
        FATAL_UNLESS(more <= OGG_MAXPAY * (sz) OGG_MAXSEG,
                     "%s: Ogg packet is too long", in);
        jb = xgrow(jb, &jc, pl + more, 1, pl + more);
        memcpy(jb, b, pl);  ogg_cont(f, at, f->len, next, jb + pl);
        ogg_cont_enc(&c->h, &e, (u32) more);
        sp_packet(c, jb, pl + more, 0);
        cont = 1;
      } else {
        if (c->w >= c->nhdr) ends++;
        sp_packet(c, b, pl, 1);
      }
      b += pl);
    ogg_hdr_step(&c->h, ends * c->step);
    blr_progress_update(at);
  }
  sp_page(c, SP_STOP);
  rc_enc_finish(&e);
  bf_dropcache(e.file);
  rc_enc_free(&e);
  ns = SP_STREAMS + (c->rp != NULL);
  if (c->rp) { rc_enc_finish(&er);  bf_dropcache(er.file);  rc_enc_free(&er); }
  sp_close(c);
  xfree(c);  xfree(page);  xfree(next);  xfree(jb);
  return ns;
}

static void dec_pages(archive * a, sz s0, sz ns, int cfg, blr_file * o,
                      const char * in) {
  sp_ctx * c = xmalloc(sizeof *c);
  rc_dec d, dr;
  u8 * page = xcalloc(OGG_MAXPAGE, 1), * body = page + OGG_HDRMIN + OGG_MAXSEG,
     * jb = NULL, df[OGG_MAXSEG];
  sz jc = 0, jn = 0, left = 0, dirty = 0;
  int cont = 0, j, k;
  rc_dec_file(&d, a->s[s0].file, a->s[s0].off, a->s[s0].len);
  sp_open(c, NULL, &d, cfg, in);
  if (ns > SP_STREAMS) {
    rc_dec_file(&dr, a->s[s0 + 1].file, a->s[s0 + 1].off, a->s[s0 + 1].len);
    c->rp = rep_new(NULL, &dr);
  }
  while ((k = sp_page(c, 0)) != SP_STOP) {
    ogg_page q;
    sz at = 0, n;
    u32 ends = 0;
    int open;
    FATAL_UNLESS(!rc_dec_spent(&d), "%s: truncated Speex archive", in);
    if (k == SP_LINK) {
      FATAL_UNLESS(!cont, "%s: a link ends inside a packet", in);
      sp_link(c);
    }
    open = ogg_hdr_dec(&c->h, &d, &q, k == SP_LINK, df);
    FATAL_UNLESS(k == SP_LINK || !(q.type & 2), "%s: invalid Ogg page type", in);
    memset(body, 0, dirty);
    Fj(q.np,
      sz pl = q.plen[j];
      const int split = j == q.np - 1 && q.tail;
      if (!df[j])
        FATAL_UNLESS(pl <= OGG_MAXPAY - at,
                     "%s: invalid page payload size", in);
      if (j == 0 && q.type & 1 && cont) {
        FATAL_UNLESS(pl <= left && (split || pl == left),
                     "%s: invalid Ogg packet continuation", in);
        memcpy(body + at, jb + jn - left, pl);  left -= pl;  at += pl;
        if (!split) { cont = 0;  ends++; }
        continue;
      }
      if (df[j]) {
        FATAL_UNLESS(c->w >= c->nhdr, "%s: invalid header packet length", in);
        pl = sp_packet(c, body + at, OGG_MAXPAY - at, 1);
        FATAL_UNLESS(pl > 0, "%s: an empty Speex packet", in);
        q.plen[j] = (u32) pl;  at += pl;  ends++;  continue;
      }
      if (!pl) continue;
      if (split) {
        const sz more = ogg_cont_dec(&c->h, &d);
        FATAL_UNLESS(more <= OGG_MAXPAY * (sz) OGG_MAXSEG,
                     "%s: invalid Ogg packet continuation", in);
        jn = pl + more;  left = more;
        jb = xgrow(jb, &jc, jn, 1, jn);
        memset(jb, 0, jn);
        sp_packet(c, jb, jn, 0);
        memcpy(body + at, jb, pl);  cont = 1;
      } else {
        if (c->w >= c->nhdr) ends++;
        sp_packet(c, body + at, pl, 0);
      }
      at += pl);
    FATAL_UNLESS(!cont || (q.np && q.tail), "%s: invalid Ogg packet continuation",
                 in);
    if (open) ogg_pack(&q);
    dirty = at;
    { const u8 * b = ogg_wrap(&q, body, &n);
      bf_write(o, o->len, b, n); }
    ogg_hdr_step(&c->h, ends * c->step);
    blr_progress_update(MIN(d.pos, d.len));
  }
  FATAL_UNLESS(!cont, "%s: a link ends inside a packet", in);
  FATAL_UNLESS(rc_dec_exact(&d), "%s: corrupt Speex archive", in);
  bf_dropcache(d.file);
  rc_dec_free(&d);
  if (c->rp) {
    FATAL_UNLESS(rc_dec_exact(&dr), "%s: corrupt Speex archive", in);
    rc_dec_free(&dr);
  }
  sp_close(c);
  xfree(c);  xfree(page);  xfree(jb);
}

#define SPX_SMALL 65536

static const short SLEV[2][BLR_NLEV] = { {
  300, 301, 302, 303, 304, 305, 306, 307, 308, 309,
  310, 311, 312, 313, 314, 315, 316, 317, 318, 319
}, {
  300, 302, 302, 303, 304, 305, 306, 307, 308, 309,
  310, 311, 312, 313, 314, 314, 316, 317, 318, 319
} };

int spx_level_cfg(int level, sz len) {
  return SLEV[len < SPX_SMALL][level - 1];
}

void spx_sec_enc(ogg_demux * d, int i, archive * a, int cfg, const char * in) {
  ogg_sec * q = d->sec + i;
  q->cfg = cfg - SPX_CFG0;
  q->narc = (sz) enc_pages(q->view, a, cfg, in);
}

void spx_sec_dec(const ogg_sec * q, archive * a, sz first, blr_file * out,
                 const char * in) {
  FATAL_UNLESS(q->narc == SP_STREAMS || q->narc == SP_STREAMS + 1,
               "%s: invalid Speex section", in);
  dec_pages(a, first, q->narc, SPX_CFG0 + q->cfg, out, in);
}

void spx_pack(const char * in, const char * out, const ogg_cfgs * c) {
  blr_file * raw = bf_open(in, 0), * output;
  ogg_demux dx;
  archive a;
  int i;
  FATAL_UNLESS(!ogg_demux_open(&dx, raw, OGG_SPEEX | OGG_VORBIS, OGG_SPEEX),
               "%s: no complete Speex stream", in);
  output = bf_open(out, 1);
  blr_progress_begin(in, "encoding", dx.sec[0].view->len);
  arc_init(&a, 0, c->speex - SPX_CFG0);
  a.speex = 1;  a.gaps = dx.gaps.n != 0;  a.ext = (u8) ogg_demux_ext(&dx);
  a.size = raw->len;
  arc_begin(&a, output);
  enc_pages(dx.sec[0].view, &a, c->speex, in);
  Fi(dx.nsec - 1, ogg_sec_enc(&dx, i + 1, &a, c, in));
  if (dx.gaps.n) ogg_gaps_enc(&dx.gaps, raw, arc_newstream(&a));
  if (a.ext) ogg_demux_enc(&dx, arc_newstream(&a));
  arc_finish(&a);
  bf_resize(output, arc_size(&a));
  arc_free(&a);
  ogg_demux_close(&dx);
  bf_close(raw);  bf_close(output);
  blr_progress_end();
}

int spx_unpack(const char * in, const char * out) {
  blr_file * input = bf_open(in, 0), * o, * dst;
  archive a;
  ogg_ext x;
  sz gap, ext, own;
  arc_read(&a, input);
  FATAL_UNLESS(a.speex && !a.opus, "%s: not a Speex archive", in);
  blr_progress_begin(in, "decoding", input->len);
  gap = a.gaps;  ext = a.ext;
  FATAL_UNLESS(a.n >= SP_STREAMS + gap + ext, "%s: invalid Speex archive", in);
  if (ext)
    ogg_ext_load(&x, a.s[a.n - 1].file, a.s[a.n - 1].off, a.s[a.n - 1].len,
                 (sz) a.size);
  else ogg_ext_none(&x);
  own = a.n - gap - ext - ogg_sec_arcs(&x, a.n - gap - ext - SP_STREAMS);
  FATAL_UNLESS(own == SP_STREAMS || own == SP_STREAMS + 1,
               "%s: invalid Speex archive", in);
  o = bf_open(out, 1);
  dst = ogg_ext_place(&x, o, out, (sz) a.size,
                      gap ? a.s[a.n - 1 - ext].file : NULL,
                      gap ? a.s[a.n - 1 - ext].off : 0,
                      gap ? a.s[a.n - 1 - ext].len : 0);
  ogg_sec_run(&x, &a, own, 0, x.lead, dst, in);
  dec_pages(&a, 0, own, SPX_CFG0 + a.cfg, dst, in);
  ogg_sec_run(&x, &a, own, x.lead + 1, x.nsec, dst, in);
  ogg_ext_finish(&x, o);
  FATAL_UNLESS(o->len == a.size, "%s: %lu bytes decoded, expected %lu", in,
               (unsigned long) o->len, (unsigned long) a.size);
  bf_close(o);
  blr_progress_end();
  ogg_ext_free(&x);  arc_free(&a);  bf_close(input);
  return BLR_EXIT_OK;
}

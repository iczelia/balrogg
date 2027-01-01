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

#include "vorbis/vorbis.h"
#include "vorbis/xc.h"
#include "fmt/arc.h"
#include "fmt/ogg.h"
#include "fmt/oggsec.h"
#include "fmt/rep.h"
#include "vorbis/vb.h"
#include "sys/file.h"

#define C_CONT  0
#define C_SEL   2
#define C_REC   6
#define C_DUP   10
#define C_KEEP  14
#define C_NPROB 32

static const mdl_cfg BACKCFG = { 5, 0, 0, 2, 1, 0 };

typedef struct {
  sz off, len;
  u32 serial;
  int type, header;
  int skip;
} pg_t;

typedef struct {
  int a, z;
  u32 serial;
  int rep;
  int hdup;
  int rec, keep;
  int setup;
} lnk_t;

static u32 pkt_samples(const vb_ctx * v, const u8 * pk) {
  int d;
  sz j;
  u32 md = 0;
  if (pk[0] & 1) return 0;
  FATAL_UNLESS(v->cur != NULL, "vorbis: audio before setup");
  d = (int) blr_ilog(v->cur->nmd - 1);
  Fj((sz) d, md |= (u32) (pk[(1 + j) >> 3] >> ((1 + j) & 7) & 1) << j);
  return md < v->cur->nmd ? vb_half(v, md) : 0;
}

static u32 samples(const vb_ctx * v, const ogg_page * p, const u8 * body,
                   u32 * carry) {
  int i, frag = p->np > 0 && p->type & 1;
  sz at = 0;
  u32 s = 0, tl = 0;
  Fi(p->np,
    const u8 * pk = body + at;
    sz pl = p->plen[i];
    int last = i == p->np - 1;
    at += pl;
    if (!pl || (i == 0 && frag)) continue;
    if (last && p->tail) tl = pkt_samples(v, pk);
    else s += pkt_samples(v, pk));
  if (frag && !(p->np == 1 && p->tail)) { s += *carry;  *carry = 0; }
  if (tl) *carry = tl;
  return s;
}

static int allhdr(const ogg_page * p, const u8 * body) {
  int i;
  sz at = 0;
  if (p->np == 0 || p->tail || p->type & 1) return 0;
  Fi(p->np,
    if (!p->plen[i] || !(body[at] & 1)) return 0;
    at += p->plen[i]);
  return 1;
}

static void rc_exact(rc_dec * d, const char * in) {
  FATAL_UNLESS(rc_dec_exact(d), "%s: invalid stream length", in);
}

static void replay(blr_file * o, sz off, sz len, u32 serial) {
  u8 * buf = xmalloc(BLR_IO_CHUNK);
  sz at = 0;
  ogg_page q;
  while (at < len) {
    sz take = MIN(BLR_IO_CHUNK, len - at), used = 0, got;
    bf_read(o, off + at, buf, take);
    while (used < take) {
      u8 * page = buf + used;
      got = ogg_parse(&q, page, take - used);
      if (!got) break;
      wr32le(page + 14, serial);
      ogg_crc_set(page, got);
      used += got;
    }
    FATAL_UNLESS(used, "replayed run is not page-aligned");
    bf_write(o, o->len, buf, used);
    at += used;
  }
  xfree(buf);
}

static int samerun(blr_file * input, sz x, sz y, sz n) {
  u8 * a = xmalloc(MIN(n, BLR_IO_CHUNK)), * b = xmalloc(MIN(n, BLR_IO_CHUNK));
  sz at = 0;
  ogg_page q;
  int same = 1;
  while (at < n && same) {
    sz take = MIN(BLR_IO_CHUNK, n - at), used = 0, got, i;
    bf_read(input, x + at, a, take);  bf_read(input, y + at, b, take);
    while (used < take && same) {
      got = ogg_parse(&q, a + used, take - used);
      if (!got) break;
      Fi(got, if ((i < 14 || (i >= 18 && i < 22) || i >= 26) &&
                   a[used + i] != b[used + i]) { same = 0;  break; });
      used += got;
    }
    if (!used) same = 0;
    at += used;
  }
  xfree(a);  xfree(b);
  return same;
}

static void runof(const pg_t * pg, const lnk_t * l, sz * off, sz * len) {
  *off = pg[l->a].off;
  *len = pg[l->z].off + pg[l->z].len - *off;
}

static int oneserial(const pg_t * pg, const lnk_t * l) {
  int i;
  for (i = l->a; i <= l->z; i++) if (pg[i].serial != l->serial) return 0;
  return 1;
}

static int hdrrun(const pg_t * pg, const lnk_t * l, sz * off, sz * len) {
  int i, n = 0;
  sz beg = 0, end = 0;
  for (i = l->a + 1; i <= l->z && pg[i].header; i++) {
    if (!n++) beg = pg[i].off;
    end = pg[i].off + pg[i].len;
  }
  *off = beg;  *len = end - beg;
  return n;
}

#include "vorbis/cfg.c"

#define VC_HIRATE 64000
#define VC_XRATE 112000
#define VC_LRATE 24000
#define VC_SHORT 65536
#define VC_ALTMX 262144
#define VC_ALTTN 114688
#define VC_ALTTP 75
#define VC_ALTMN 768
#define VC_ALTMD 4096
#define VC_ALTLO 12
#define VC_ALTPC 42

static void enc_link(vb_ctx * v, ogg_hdr * h, archive * s, const pg_t * pg,
                     const lnk_t * l, blr_file * input, rep_ctx * rp) {
  rc_enc et, em, eb;
  u8 * page = xmalloc(OGG_MAXPAGE), * next = xmalloc(OGG_MAXPAGE);
  u8 * jb = NULL;
  u8 df[OGG_MAXSEG];
  sz jc = 0, spill = 0;
  u32 carry = 0;
  int i, j, w = 0, cont = 0;

  rc_enc_file(&et, arc_newstream(s));
  rc_enc_file(&em, arc_newstream(s));
  rc_enc_file(&eb, arc_newstream(s));
  vb_link(v);  ogg_hdr_reset(h);
  if (l->setup >= 0) vb_use(v, (u32) l->setup);
  for (i = l->a; i <= l->z; i++) {
    sz at = 0;
    ogg_page p;
    const u8 * pagebody;
    FATAL_UNLESS(ogg_read(input, pg[i].off, &p, page) == pg[i].len,
                 "input page changed");
    pagebody = page + OGG_HDRMIN + p.nseg;
    { sz o = 0;
      Fj(p.np,
        df[j] = (u8) (ogg_whole(&p, j) && p.plen[j] && !(pagebody[o] & 1));
        o += p.plen[j]); }
    if (!pg[i].skip) ogg_hdr_enc(h, &em, &p, i == l->a, df);
    Fj(p.np,
      const u8 * pk = pagebody + at;
      sz pl = p.plen[j];
      at += pl;
      if (j == 0 && p.type & 1 && cont) {
        FATAL_UNLESS(pl <= spill, "page %d takes %lu of %lu remaining bytes",
                     i, (unsigned long) pl, (unsigned long) spill);
        spill -= pl;
        if (!(p.np == 1 && p.tail)) {
          FATAL_UNLESS(!spill, "page %d closes a packet %lu bytes early", i,
                       (unsigned long) spill);
          cont = 0;
        }
        continue;
      }
      if (!pl) continue;
      if (j == p.np - 1 && p.tail) {
        sz from = pg[i].off + pg[i].len, end = pg[l->z].off + pg[l->z].len;
        FATAL_UNLESS(!pg[i].skip, "page %d continues a dropped run", i);
        spill = ogg_cont(input, from, end, next, NULL);
        FATAL_UNLESS(spill <= OGG_MAXPAY * (sz) OGG_MAXSEG,
                     "page %d: continued packet is too long", i);
        jb = xgrow(jb, &jc, pl + spill, 1, pl + spill);
        memcpy(jb, pk, pl);  ogg_cont(input, from, end, next, jb + pl);
        ogg_cont_enc(h, &em, (u32) spill);
        cont = 1;  pk = jb;  pl += spill;
      }
      if (pk[0] & 1) {
        if (!pg[i].skip) {
          FATAL_UNLESS(w < 3, "a link has over three header packets");
          vb_hdr_enc(v, &eb, w, pk, pl);
        }
        w++;
      } else {
        FATAL_UNLESS(w == 3, "page %d has audio before the setup header", i);
        if (!rp || !rep_enc(rp, pk, pl))
          vb_aud_enc(v, &eb, &em, &et, pk, pl, p.type & 1, df[j]);
      });
    ogg_hdr_step(h, samples(v, &p, pagebody, &carry));
    blr_progress_update(pg[i].off + pg[i].len);
  }
  FATAL_UNLESS(!cont, "continued packet is %lu bytes short",
               (unsigned long) spill);
  xfree(jb);  xfree(page);  xfree(next);
  vb_endlink(v);
  rc_enc_finish(&et);  rc_enc_finish(&em);  rc_enc_finish(&eb);
  bf_dropcache(et.file);  bf_dropcache(em.file);  bf_dropcache(eb.file);
  rc_enc_free(&et);  rc_enc_free(&em);  rc_enc_free(&eb);
}

static int enc_links(blr_file * input, const char * in, int cfg,
                     archive * s, int rep, int * xrep) {
  vb_tune tu;
  int lev, tonal;
  sz len = input->len;
  u8 * page = xmalloc(OGG_MAXPAGE);
  pg_t * pg = NULL;
  lnk_t * lk = NULL;
  vb_ctx v;
  ogg_hdr h;
  model lrep, hrep;
  rc_enc e0, er;
  rep_ctx * rp = NULL;
  u8 * sk;
  u16 cp[C_NPROB];
  sz at = 0, got, cap = 0, lcap = 0;
  int np = 0, nl = 0, i, j, k, eos = 1, prev = 0;
  int nrec = 0, nkeep = 0, * recl, * keepl;

  while (at < len) {
    ogg_page p;
    FATAL_UNLESS(np < INT_MAX, "%s: too many Ogg pages", in);
    pg = xgrow(pg, &cap, (sz) np + 1, sizeof *pg, 64);
    got = ogg_read(input, at, &p, page);
    FATAL_UNLESS(got != 0, "%s: no Ogg page at %lu", in, (unsigned long) at);
    pg[np].off = at;  pg[np].len = got;  pg[np].skip = 0;
    pg[np].type = p.type;  pg[np].serial = p.serial;
    pg[np].header = allhdr(&p, page + OGG_HDRMIN + p.nseg);
    at += got;  np++;
  }
  xfree(page);
  FATAL_UNLESS(np > 0, "%s: not an Ogg bitstream", in);
  pg = xrealloc(pg, (sz) np * sizeof *pg);

  Fk(np,
    if (pg[k].type & 2) {
      lk = xgrow(lk, &lcap, (sz) nl + 1, sizeof *lk, 8);
      lk[nl].a = lk[nl].z = (int) k;  lk[nl].serial = pg[k].serial;
      lk[nl].rep = lk[nl].hdup = -1;  lk[nl].rec = lk[nl].keep = 0;
      lk[nl].setup = -1;  nl++;  eos = 0;
    }
    FATAL_UNLESS(nl > 0, "%s: page %lu precedes any bitstream", in,
                 (unsigned long) k);
    FATAL_UNLESS(!eos, "%s: page %lu follows end of stream", in,
                 (unsigned long) k);
    lk[nl - 1].z = (int) k;
    if (pg[k].type & 4) eos = 1);

  Fi(nl,
    sz xo, xn, yo, yn;
    runof(pg, lk + i, &xo, &xn);
    if (!oneserial(pg, lk + i)) continue;
    Fj(i,
      if (lk[j].rep >= 0) continue;
      runof(pg, lk + j, &yo, &yn);
      if (xn == yn && samerun(input, xo, yo, xn)) {
        lk[i].rep = j;  lk[j].rec = 1;  break;
      });
    if (lk[i].rep >= 0) continue;
    if (hdrrun(pg, lk + i, &xo, &xn) > 0)
      Fj(i,
        if (lk[j].rep >= 0 || lk[j].hdup >= 0) continue;
        if (hdrrun(pg, lk + j, &yo, &yn) > 0 && xn == yn &&
            samerun(input, xo, yo, xn)) {
          lk[i].hdup = j;  lk[j].keep = 1;  break;
        });
    if (lk[i].hdup >= 0)
      for (k = lk[i].a + 1; k <= lk[i].z && pg[k].header; k++)
        pg[k].skip = 1);

  lev = vb_config_tune(cfg, &tu);
  mdl_adapt();
  vb_init(&v);  vb_tune_set(&v, &tu);  v.olen = s->size;  vb_level(&v, lev);
  ogg_hdr_init(&h);
  mdl_init(&lrep, &BACKCFG);  mdl_init(&hrep, &BACKCFG);
  rc_enc_file(&e0, arc_newstream(s));
  sk = xmalloc((sz) nl + 1);
  Fi(nl, sk[i] = (u8) (lk[i].rep >= 0));
  if (rep && rep_worth(input, 3, sk)) {
    rc_enc_file(&er, arc_newstream(s));  rp = rep_new(&er, NULL);
  }
  if (xrep) *xrep = rp != NULL;
  xfree(sk);
  rc_probs_init(cp, C_NPROB);
  recl = xmalloc((sz) nl * sizeof *recl);
  keepl = xmalloc((sz) nl * sizeof *keepl);

  Fi(nl,
    rc_enc_bit(&e0, cp + C_CONT + prev, 1);
    prev = 1;
    if (lk[i].rep >= 0) {
      Fj(nrec, if (recl[j] == lk[i].rep) break);
      if (j >= nrec)
        FATAL_CODE(BLR_EXIT_INTERNAL,
                   "internal: link %d replays an unrecorded run", i);
      rc_enc_bit(&e0, cp + C_SEL, 1);
      mdl_enc(&lrep, &e0, (u32) (nrec - 1 - j));
      mdl_enc(h.f + 3, &e0, lk[i].serial);
      continue;
    }
    rc_enc_bit(&e0, cp + C_SEL, 0);
    rc_enc_bit(&e0, cp + C_REC, lk[i].rec);
    rc_enc_bit(&e0, cp + C_DUP, lk[i].hdup >= 0);
    if (lk[i].hdup >= 0) {
      Fj(nkeep, if (keepl[j] == lk[i].hdup) break);
      if (j >= nkeep)
        FATAL_CODE(BLR_EXIT_INTERNAL,
                   "internal: link %d replays an unkept header", i);
      mdl_enc(&hrep, &e0, (u32) (nkeep - 1 - j));
    } else rc_enc_bit(&e0, cp + C_KEEP, lk[i].keep);
    { u32 pages = 0;
      for (k = lk[i].a; k <= lk[i].z; k++) if (!pg[k].skip) pages++;
      rc_enc_bits(&e0, pages, 32); }
    { u32 had = v.nsu;
      lk[i].setup = lk[i].hdup >= 0 ? lk[lk[i].hdup].setup : -1;
      enc_link(&v, &h, s, pg, lk + i, input, rp);
      if (v.nsu > had) lk[i].setup = (int) v.nsu - 1; }
    if (lk[i].rec) recl[nrec++] = i;
    if (lk[i].keep) keepl[nkeep++] = i);
  rc_enc_bit(&e0, cp + C_CONT + prev, 0);

  rc_enc_finish(&e0);
  if (rp) {
    rc_enc_finish(&er);  bf_dropcache(er.file);  rc_enc_free(&er);
    rep_free(rp);
  }

  xfree(recl);  xfree(keepl);
  tonal = v.xc && vbx_tonal(v.xc);
  rc_enc_free(&e0);  mdl_free(&lrep);  mdl_free(&hrep);
  vb_free(&v);  ogg_hdr_free(&h);
  xfree(lk);  xfree(pg);
  return tonal;
}

static archive pack_once(blr_file * input, const char * in, int cfg,
                         const ogg_demux * dx, blr_file * output,
                         int * tonal, int rep, int * xrep) {
  archive a;
  arc_init(&a, 0, cfg - VB_CFG0);  a.gaps = dx->gaps.n != 0;
  a.ext = (u8) ogg_demux_ext(dx);  a.size = dx->raw->len;
  arc_begin(&a, output);
  *tonal = enc_links(input, in, cfg, &a, rep, xrep);
  if (dx->gaps.n) ogg_gaps_enc(&dx->gaps, dx->raw, arc_newstream(&a));
  if (a.ext) ogg_demux_enc(dx, arc_newstream(&a));
  arc_finish(&a);
  return a;
}

enum { VK_STD, VK_LOW, VK_MANY };

static int class_at(blr_file * f, sz at, int * kind) {
  u8 h[30];
  i32 nominal;
  int ch;
  *kind = VK_STD;
  if (f->len < at || f->len - at < sizeof h) return VC_MULTI;
  bf_read(f, at, h, sizeof h);
  if (memcmp(h, "\001vorbis", 7)) return VC_MULTI;
  ch = h[11];
  *kind = ch > 2 ? VK_MANY : rd32le(h + 12) < VC_LRATE ? VK_LOW : VK_STD;
  nominal = (i32) rd32le(h + 20);
  if (ch == 7 || ch == 8) return VC_SURR;
  if (ch > 1 && nominal >= (i32) VC_XRATE * ch) return VC_MULTI_X;
  return (ch == 1 ? VC_MONO : VC_MULTI) + (nominal >= (i32) VC_HIRATE * ch);
}

void vb_sec_enc(ogg_demux * d, int i, archive * a, const int * cfg,
                const char * in) {
  ogg_sec * q = d->sec + i;
  u8 * page = xmalloc(OGG_MAXPAGE);
  ogg_page p;
  sz n0 = a->n, got = ogg_read(q->view, 0, &p, page);
  int kind, c = cfg[got ? class_at(q->view, OGG_HDRMIN + (sz) p.nseg, &kind)
                        : VC_MULTI];
  xfree(page);
  FATAL_UNLESS(cfg_find(c) != NULL && c - VB_CFG0 >= 0 && c - VB_CFG0 < 256,
               "%s: no Vorbis configuration %d", in, c);
  q->cfg = c - VB_CFG0;
  enc_links(q->view, in, c, a, 1, NULL);
  q->narc = a->n - n0;
}

static int first_class(blr_file * f, int * kind) {
  sz at = 0;
  *kind = VK_STD;
  return ogg_probe(f, &at) == OGG_VORBIS ? class_at(f, at, kind) : VC_MULTI;
}

int vb_classify(const char * in) {
  blr_file * f = bf_open(in, 0);
  int kind, c = first_class(f, &kind);
  bf_close(f);
  return c;
}

static sz pack_heap(blr_file * input, const char * in, int cfg,
                    const ogg_demux * dx, blr_file ** out, int * tonal) {
  archive a;
  blr_file * b;
  sz n, m;
  int x, t;
  *out = bf_heap();
  a = pack_once(input, in, cfg, dx, *out, tonal, 1, &x);
  n = arc_size(&a);
  arc_free(&a);
  if (!x) return n;
  b = bf_heap();
  a = pack_once(input, in, cfg, dx, b, &t, 0, NULL);
  m = arc_size(&a);
  arc_free(&a);
  if (m >= n) { bf_close(b);  return n; }
  bf_close(*out);  *out = b;  *tonal = t;
  return m;
}

static int alt_try(const int * cfg, sz len, sz n, int kind, int tonal) {
  if (cfg[VC_MANY] && kind == VK_MANY) return 1;
  if (len >= VC_SHORT)
    return cfg[VC_MANY] && tonal && len < VC_ALTTN &&
           n < len * (sz) VC_ALTTP / 100;
  return n >= VC_ALTMN &&
         n < len * (sz) (n < VC_ALTMD ? VC_ALTLO : VC_ALTPC) / 100;
}

static void pack_best(blr_file * input, const char * in, int c,
                      const int * cfg, int kind, const ogg_demux * dx,
                      blr_file * output) {
  blr_file * a, * b = NULL;
  int tonal;
  sz na = pack_heap(input, in, c, dx, &a, &tonal), nb = na;
  if (alt_try(cfg, input->len, na, kind, tonal))
    nb = pack_heap(input, in, cfg[VC_ALT], dx, &b, &tonal);
  bf_copy(output, nb < na ? b : a, 0, MIN(na, nb));
  bf_close(a);
  if (b) bf_close(b);
}

void vb_pack_level(const char * in, const char * out, const int * cfg) {
  blr_file * raw = bf_open(in, 0), * output, * view;
  ogg_demux dx;
  archive a;
  sz len;
  int c, kind, tonal;

  FATAL_UNLESS(!ogg_demux_open(&dx, raw, OGG_VORBIS, OGG_VORBIS),
               "%s: no complete Vorbis stream", in);
  view = dx.sec[0].view;  len = view->len;
  c = first_class(raw, &kind);
  c = cfg[kind != VK_STD && len < VC_ALTMX && cfg[VC_RARE] ? VC_RARE : c];
  output = bf_open(out, 1);
  blr_progress_begin(in, "encoding", len);
  if (cfg[VC_ALT] && (len < VC_SHORT || (cfg[VC_MANY] && len < VC_ALTMX)))
    pack_best(view, in, c, cfg, kind, &dx, output);
  else if (len < VC_SHORT) {
    blr_file * b;
    sz n = pack_heap(view, in, c, &dx, &b, &tonal);
    bf_copy(output, b, 0, n);
    bf_close(b);
  } else {
    a = pack_once(view, in, c, &dx, output, &tonal, 1, NULL);
    bf_resize(output, arc_size(&a));
    arc_free(&a);
  }
  ogg_demux_close(&dx);
  bf_close(raw);  bf_close(output);
  blr_progress_end();
}

void vb_pack(const char * in, const char * out, int cfg) {
  int i, c[VC_N] = { 0 };
  Fi(VC_RARE, c[i] = cfg);
  vb_pack_level(in, out, c);
}

typedef struct { sz off, len;  int setup, npk; } run_t;

static void aud_dec(vb_ctx * v, rep_ctx * rp, rc_dec * db, rc_dec * dm,
                    rc_dec * dt, u8 * pk, sz len, int cont, const char * in) {
  sz n;
  if (rp && rep_dec(rp, pk, len, &n)) {
    FATAL_UNLESS(n == len, "%s: corrupt packet repeat", in);
    return;
  }
  vb_aud_dec(v, db, dm, dt, pk, len, cont, NULL);
  if (rp) rep_put(rp, pk, len);
}

static void dec_links(archive * a, sz s0, sz ns, int cfg, blr_file * ob,
                      const char * in) {
  sz progress_base = 0;
  u8 * pagebuf, * body, * jb = NULL, * page = xmalloc(OGG_MAXPAGE);
  sz jc = 0, dirty = 0, crec = 0, ckeep = 0;
  rc_dec d0, dr;
  rep_ctx * rp = NULL;
  u16 cp[C_NPROB];
  vb_ctx v;
  ogg_hdr h;
  model lrep, hrep;
  run_t * rec = NULL, * keep = NULL;
  sz si = s0 + 1;
  int prev = 0, nrec = 0, nkeep = 0;

  rc_dec_file(&d0, a->s[s0].file, a->s[s0].off, a->s[s0].len);
  if (ns % 3 == 2) {
    rc_dec_file(&dr, a->s[si].file, a->s[si].off, a->s[si].len);
    rp = rep_new(NULL, &dr);  si++;
  }
  rc_probs_init(cp, C_NPROB);
  mdl_adapt();
  vb_init(&v);  v.olen = a->size;
  { vb_tune tu;
    int lev;
    FATAL_UNLESS(cfg_find(cfg) != NULL,
                 "%s: no Vorbis configuration %d", in, cfg);
    lev = vb_config_tune(cfg, &tu);
    vb_tune_set(&v, &tu);  vb_level(&v, lev); }
  ogg_hdr_init(&h);
  mdl_init(&lrep, &BACKCFG);  mdl_init(&hrep, &BACKCFG);
  pagebuf = xcalloc(OGG_MAXPAGE, 1);
  body = pagebuf + OGG_HDRMIN + OGG_MAXSEG;

  for (;;) {
    rc_dec dt, dm, db;
    ogg_page q;
    sz mark, hoff = 0, hlen = 0, jn = 0, spill = 0;
    u32 carry = 0;
    int isrec, isdup, iskeep = 0, w = 0, first = 1, done = 0, cur, r,
        cont = 0, hpk = 0, nopen;
    u8 df[OGG_MAXSEG];
    u32 ser = 0, pages = 0, had = v.nsu;

    FATAL_UNLESS(!rc_dec_spent(&d0), "%s: truncated control stream", in);
    if (!rc_dec_bit(&d0, cp + C_CONT + prev)) break;
    prev = 1;
    if (rc_dec_bit(&d0, cp + C_SEL)) {
      u32 back = mdl_dec(&lrep, &d0);
      u32 srl = mdl_dec(h.f + 3, &d0);
      FATAL_UNLESS(back < (u32) nrec, "%s: run reference %lu of %d",
                   in, (unsigned long) back, nrec);
      r = nrec - 1 - (int) back;
      replay(ob, rec[r].off, rec[r].len, srl);
      continue;
    }
    isrec = rc_dec_bit(&d0, cp + C_REC);
    isdup = rc_dec_bit(&d0, cp + C_DUP);
    if (isdup) {
      u32 back = mdl_dec(&hrep, &d0);
      FATAL_UNLESS(back < (u32) nkeep, "%s: header back-reference %lu of %d",
                   in, (unsigned long) back, nkeep);
      cur = nkeep - 1 - (int) back;
      hoff = keep[cur].off;  hlen = keep[cur].len;  hpk = keep[cur].npk;
      cur = keep[cur].setup;
    } else { iskeep = rc_dec_bit(&d0, cp + C_KEEP);  cur = -1; }

    pages = (u32) rc_dec_bits(&d0, 32);
    FATAL_UNLESS(pages, "%s: a link has no coded pages", in);
    FATAL_UNLESS(si + 2 < s0 + ns, "%s: incomplete stream chain", in);
    rc_dec_file(&dt, a->s[si].file, a->s[si].off, a->s[si].len);
    rc_dec_file(&dm, a->s[si + 1].file, a->s[si + 1].off, a->s[si + 1].len);
    rc_dec_file(&db, a->s[si + 2].file, a->s[si + 2].off, a->s[si + 2].len);
    si += 3;
    vb_link(&v);  ogg_hdr_reset(&h);
    if (cur >= 0) vb_use(&v, (u32) cur);
    mark = ob->len;

    while (!done) {
      sz at = 0, pgl;
      int j;
      FATAL_UNLESS(!rc_dec_spent(&dm) && !rc_dec_spent(&db),
                   "%s: link streams end before the final page", in);
      nopen = ogg_hdr_dec(&h, &dm, &q, first, df);
      FATAL_UNLESS(nopen || q.blen <= OGG_MAXPAY,
                   "%s: invalid page payload size %lu", in,
                   (unsigned long) q.blen);
      memset(body, 0, nopen ? dirty : MAX(dirty, q.blen));
      Fj(q.np,
        sz pl = q.plen[j];
        if (j == 0 && q.type & 1 && cont) {
          FATAL_UNLESS(pl <= spill, "%s: page takes %lu of %lu remaining bytes",
                       in, (unsigned long) pl, (unsigned long) spill);
          if (pl) memcpy(body + at, jb + jn - spill, pl);
          spill -= pl;
          if (!(q.np == 1 && q.tail)) {
            FATAL_UNLESS(!spill, "%s: a page closes a packet %lu bytes early",
                         in, (unsigned long) spill);
            cont = 0;
          }
          at += pl;  continue;
        }
        if (df[j]) {
          FATAL_UNLESS(w >= 3,
                       "%s: invalid header packet length", in);
          FATAL_UNLESS(at < OGG_MAXPAY,
                       "%s: packets exceed the page size", in);
          if (!rp || !rep_dec(rp, body + at, OGG_MAXPAY - at, &pl)) {
            vb_aud_dec(&v, &db, &dm, &dt, body + at, OGG_MAXPAY - at,
                       q.type & 1, &pl);
            FATAL_UNLESS(pl > 0, "%s: an empty audio packet", in);
            if (rp) rep_put(rp, body + at, pl);
          }
          q.plen[j] = (u32) pl;  at += pl;  continue;
        }
        if (!pl) continue;
        FATAL_UNLESS(pl <= OGG_MAXPAY - at,
                     "%s: packets exceed the page size", in);
        if (j == q.np - 1 && q.tail) {
          sz ex = ogg_cont_dec(&h, &dm), tot;
          FATAL_UNLESS(ex <= OGG_MAXPAY * (sz) OGG_MAXSEG,
                       "%s: invalid packet continuation of %lu bytes", in,
                       (unsigned long) ex);
          tot = pl + ex;
          jb = xgrow(jb, &jc, tot, 1, tot);
          memset(jb, 0, tot);  jn = tot;
          if (w < 3) { vb_hdr_dec(&v, &db, w, jb, tot);  w++; }
          else aud_dec(&v, rp, &db, &dm, &dt, jb, tot, q.type & 1, in);
          memcpy(body + at, jb, pl);
          spill = ex;  cont = 1;  at += pl;  continue;
        }
        if (w < 3) { vb_hdr_dec(&v, &db, w, body + at, pl);  w++; }
        else aud_dec(&v, rp, &db, &dm, &dt, body + at, pl, q.type & 1, in);
        at += pl);
      if (nopen) ogg_pack(&q);
      dirty = at;
      { const u8 * pq = ogg_wrap(&q, body, &pgl);
        bf_write(ob, ob->len, pq, pgl); }
      if (first) {
        ser = q.serial;
        if (isdup) { replay(ob, hoff, hlen, ser);  w += hpk; }
        first = 0;
      }
      ogg_hdr_step(&h, samples(&v, &q, body, &carry));
      blr_progress_update(progress_base + MIN(dt.pos, dt.len)
                          + MIN(dm.pos, dm.len) + MIN(db.pos, db.len));
      done = !--pages;
      FATAL_UNLESS(!(q.type & 4) || done,
                   "%s: page count extends past end of stream", in);
    }
    FATAL_UNLESS(!cont, "%s: link ends in a continued packet", in);
    rc_exact(&dt, in);  rc_exact(&dm, in);  rc_exact(&db, in);
    vb_endlink(&v);
    if (v.nsu > had) cur = (int) v.nsu - 1;
    progress_base += dt.len + dm.len + db.len;
    bf_dropcache(dt.file);  bf_dropcache(dm.file);  bf_dropcache(db.file);
    rc_dec_free(&dt);  rc_dec_free(&dm);  rc_dec_free(&db);

    if (isrec) {
      rec = xgrow(rec, &crec, (sz) nrec + 1, sizeof *rec, 16);
      rec[nrec].off = mark;  rec[nrec].len = ob->len - mark;
      rec[nrec].setup = cur;  nrec++;
    }
    if (iskeep) {
      sz o2, e2, got;
      int npk = 0;
      ogg_page t;
      got = ogg_read(ob, mark, &t, page);
      FATAL_UNLESS(got != 0, "%s: cannot reparse first link page", in);
      o2 = e2 = mark + got;
      while (e2 < ob->len) {
        got = ogg_read(ob, e2, &t, page);
        if (!got || !allhdr(&t, page + OGG_HDRMIN + t.nseg)) break;
        e2 += got;  npk += t.np;
      }
      keep = xgrow(keep, &ckeep, (sz) nkeep + 1, sizeof *keep, 16);
      keep[nkeep].off = o2;  keep[nkeep].len = e2 - o2;
      keep[nkeep].setup = cur;  keep[nkeep].npk = npk;  nkeep++;
    }
  }
  FATAL_UNLESS(si == s0 + ns, "%s: %lu unused streams", in,
               (unsigned long) (s0 + ns - si));
  rc_exact(&d0, in);
  if (rp) { rc_exact(&dr, in);  rc_dec_free(&dr);  rep_free(rp); }
  xfree(rec);  xfree(keep);  xfree(pagebuf);  xfree(jb);  xfree(page);
  mdl_free(&lrep);  mdl_free(&hrep);
  vb_free(&v);  ogg_hdr_free(&h);
  rc_dec_free(&d0);
}

void vb_sec_dec(const ogg_sec * q, archive * a, sz first, blr_file * ob,
                const char * in) {
  dec_links(a, first, q->narc, VB_CFG0 + q->cfg, ob, in);
}

void vb_unpack(const char * in, const char * out) {
  blr_file * input = bf_open(in, 0), * ob, * dst;
  archive a;
  ogg_ext x;
  sz gap, ext, n0;

  arc_read(&a, input);
  blr_progress_begin(in, "decoding", input->len);
  FATAL_UNLESS(!a.opus, "%s: not a Vorbis archive", in);
  gap = a.gaps;  ext = a.ext;
  FATAL_UNLESS(a.n >= 1 + gap + ext, "%s: %lu streams, expected %d + 3k", in,
               (unsigned long) a.n, (int) (1 + gap + ext));
  if (ext)
    ogg_ext_load(&x, a.s[a.n - 1].file, a.s[a.n - 1].off, a.s[a.n - 1].len,
                 (sz) a.size);
  else ogg_ext_none(&x);
  n0 = a.n - gap - ext - ogg_sec_arcs(&x, a.n - gap - ext - 1);
  FATAL_UNLESS(n0 % 3 != 0, "%s: %lu streams, expected %d + 3k", in,
               (unsigned long) a.n, (int) (1 + gap + ext));
  ob = bf_open(out, 1);
  dst = ogg_ext_place(&x, ob, out, (sz) a.size,
                      gap ? a.s[a.n - 1 - ext].file : NULL,
                      gap ? a.s[a.n - 1 - ext].off : 0,
                      gap ? a.s[a.n - 1 - ext].len : 0);
  ogg_sec_run(&x, &a, n0, 0, x.lead, dst, in);
  dec_links(&a, 0, n0, VB_CFG0 + a.cfg, dst, in);
  ogg_sec_run(&x, &a, n0, x.lead + 1, x.nsec, dst, in);
  ogg_ext_finish(&x, ob);
  FATAL_UNLESS(ob->len == a.size,
               "%s: %lu bytes decoded, expected %lu", in,
               (unsigned long) ob->len, (unsigned long) a.size);
  bf_close(ob);
  blr_progress_end();
  ogg_ext_free(&x);  arc_free(&a);  bf_close(input);
}

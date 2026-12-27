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

#include "theora/theora.h"
#include "theora/model.h"
#include "theora/known.h"
#include "dispatch.h"
#include "fmt/arc.h"
#include "fmt/ogg.h"
#include "sys/op.h"

#define THA_HDR  (ARC_MODHDR + ARC_SUMLEN)
#define PGMAX    (OGG_HDRMIN + OGG_MAXSEG + OGG_MAXSEG * OGG_MAXSEG)
#define NSLOT    4
#define NINNER   8
#define NFMAX    ((sz) 1 << 20)
#define SNIFFPG  64
#define WORK0    ((uint64_t) 1 << 27)
#define WORKB    ((uint64_t) 4096)

enum { I_END, I_RAW, I_NEW, I_VID, I_SUB = I_VID + NSLOT,
       I_N = I_SUB + NINNER };
enum { P_FRAME, P_EMPTY, P_RAW, P_OPEN };
enum { S_NONE, S_VID, S_SUB };
enum { N_RUN, N_LEN, N_AVAIL, N_TAIL, N_INNER };

typedef struct { sz off;  u32 len;  i32 st;  i32 next; } tpage;
typedef struct {
  u32 serial;
  int kind, k, bad, gone;
  i32 first, last;
} tserial;

typedef struct {
  int live, stage, first, have, open, prev, hold, lag;
  uint64_t gran;
  th_setup s;
  th_frame f;
  th_state * st;
  u32 serial, seq, pbytes;
  int64_t fr, keys[4], base;
  u8 * q;
  sz qh, qn, qcap, rem;
  i32 pg;
  int seg;
  u8 * img;
  sz at, room;
  ogg_page p;
  u8 * pk;
  sz pcap;
} tvid;

typedef struct {
  blr_file * in, * out;
  sz size;
  th_model * m;
  rc_enc e;
  rc_dec d;
  int dec, a, b, nv;
  tpage * pg;
  sz npg, cpg;
  tserial * sr;
  sz nsr, csr;
  i32 * sh, sl[NSLOT];
  u32 shm, shk;
  tvid v[NSLOT];
  u8 * sub[NINNER];
  sz subn[NINNER], subat[NINNER];
  int nsub;
  u8 * img;
  uint64_t work, seen;
} tx;

static int vcodec(const u8 * b, sz n) {
  if (n >= 7 && !memcmp(b, "\200theora", 7)) return S_VID;
  if (n >= 7 && !memcmp(b, "\001vorbis", 7)) return S_SUB;
  return n >= 8 && !memcmp(b, "OpusHead", 8) ? S_SUB : S_NONE;
}

int theora_sniff(const char * path) {
  blr_file * f;
  u8 h[4], * b;
  sz at = 0;
  int i, r = 0;
  if (bf_peek(path, h, 4, NULL) < 4 || memcmp(h, "OggS", 4)) return 0;
  f = bf_open(path, 0);
  b = xmalloc(PGMAX);
  Fi(SNIFFPG,
    ogg_page p;
    sz n = ogg_read(f, at, &p, b);
    if (!n || !(p.type & 2)) break;
    if (vcodec(b + OGG_HDRMIN + p.nseg, p.blen) == S_VID) { r = 1;  break; }
    at += n);
  xfree(b);  bf_close(f);
  return r;
}

int theora_is_archive(const char * path) {
  u8 b[ARC_HDRLEN];
  int n = bf_peek(path, b, sizeof b, NULL);
  return n > 0 && arc_is_theora(b, (sz) n);
}

static sz page_at(blr_file * f, sz at, ogg_page * p, u8 * img, int * cut) {
  u8 * h = img;
  sz n = f->len - at, hl, i;
  *cut = 0;
  if (n < OGG_HDRMIN) return 0;
  bf_read(f, at, h, OGG_HDRMIN);
  if (memcmp(h, "OggS", 4) || h[4] || h[5] > 7) return 0;
  hl = OGG_HDRMIN + (sz) h[26];
  if (n < hl) return 0;
  bf_read(f, at, h, hl);
  p->type = h[5];  p->glo = rd32le(h + 6);  p->ghi = rd32le(h + 10);
  p->serial = rd32le(h + 14);  p->seq = rd32le(h + 18);
  p->nseg = h[26];  p->blen = 0;
  Fi((sz) p->nseg, p->lace[i] = h[OGG_HDRMIN + i];  p->blen += p->lace[i]);
  if (n < hl + p->blen) {
    *cut = 1;
    bf_read(f, at + hl, h + hl, n - hl);
    memset(h + n, 0, hl + p->blen - n);
    return n;
  }
  bf_read(f, at + hl, h + hl, p->blen);
  return ogg_crc_ok(h, hl + p->blen) ? hl + p->blen : 0;
}

static sz next_page(blr_file * f, sz at, u8 * blk) {
  while (at < f->len) {
    sz n = MIN((sz) 65536 + 3, f->len - at), i;
    if (n < 4) break;
    bf_read(f, at, blk, n);
    Fi(n - 3, if (blk[i] == 'O' && !memcmp(blk + i, "OggS", 4)) return at + i);
    at += n - 3;
  }
  return f->len;
}

static void add_page(tx * x, sz off, sz len, i32 st) {
  tpage * p;
  if (st < 0 && x->npg && x->pg[x->npg - 1].st < 0 &&
      x->pg[x->npg - 1].len <= 0x40000000 && len <= 0x40000000) {
    x->pg[x->npg - 1].len += (u32) len;  return;
  }
  while (st < 0 && len > 0x40000000) {
    add_page(x, off, 0x40000000, -1);  off += 0x40000000;  len -= 0x40000000;
  }
  FATAL_UNLESS(x->npg < 0x7FFFFFFF, "too many Ogg pages");
  x->pg = xgrow(x->pg, &x->cpg, x->npg + 1, sizeof *x->pg, 1024);
  p = x->pg + x->npg;
  p->off = off;  p->len = (u32) len;  p->st = st;  p->next = -1;
  if (st >= 0) {
    tserial * s = x->sr + st;
    if (s->first < 0) s->first = (i32) x->npg;
    else x->pg[s->last].next = (i32) x->npg;
    s->last = (i32) x->npg;
  }
  x->npg++;
}

static u32 sr_at(const tx * x, u32 serial) {
  u32 h = (serial ^ x->shk) * 0x9E3779B1u;
  h = (h ^ h >> 16) * 0x85EBCA6Bu;
  h = (h ^ h >> 13) & x->shm;
  while (x->sh[h] >= 0 && x->sr[x->sh[h]].serial != serial)
    h = (h + 1) & x->shm;
  return h;
}

static void sr_add(tx * x) {
  sz i;
  if (2 * x->nsr >= x->shm) {
    xfree(x->sh);
    x->shm = MAX(x->shm, 63) * 2 + 1;
    FATAL_UNLESS(x->shm < 0x7FFFFFFF, "too many Ogg streams");
    x->sh = xmalloc(((sz) x->shm + 1) * sizeof *x->sh);
    Fi((sz) x->shm + 1, x->sh[i] = -1);
    Fi(x->nsr, x->sh[sr_at(x, x->sr[i].serial)] = (i32) i);
  }
  x->sh[sr_at(x, x->sr[x->nsr].serial)] = (i32) x->nsr;
}

static void scan(tx * x) {
  sz at = 0, n, i;
  u8 * blk = xmalloc(65536 + 3);
  int slot = 0, nother = 1;
  Fi(NSLOT, x->sl[i] = -1);
  x->shk = (u32) (uintptr_t) (void *) blk;
  while (at < x->in->len) {
    ogg_page p;
    int cut;
    i32 st = -1;
    n = page_at(x->in, at, &p, x->img, &cut);
    if (!n) {
      sz to = next_page(x->in, at + 1, blk);
      add_page(x, at, to - at, -1);  at = to;
      continue;
    }
    if (p.type & 2 && !cut) {
      int c = vcodec(x->img + OGG_HDRMIN + p.nseg, p.blen);
      tserial * s;
      x->sr = xgrow(x->sr, &x->csr, x->nsr + 1, sizeof *x->sr, 16);
      s = x->sr + x->nsr;
      s->serial = p.serial;  s->bad = s->gone = 0;  s->first = s->last = -1;
      s->kind = c == S_VID ? S_VID : S_SUB;
      if (c == S_VID) {
        s->k = slot;  slot = (slot + 1) % NSLOT;
        if (x->sl[s->k] >= 0) x->sr[x->sl[s->k]].gone = 1;
        x->sl[s->k] = (i32) x->nsr;
      } else if (c == S_SUB) s->k = 0;
      else if (nother < NINNER) s->k = nother++;
      else s->gone = 1, s->k = 0;
      sr_add(x);
      st = (i32) x->nsr++;
    } else if (x->nsr) st = x->sh[sr_at(x, p.serial)];
    if (st >= 0 && x->sr[st].gone) st = -1;
    add_page(x, at, n, st);
    at += n;
  }
  xfree(blk);  xfree(x->sh);  x->sh = NULL;
}

static void inner_enc(tx * x, int k, int level) {
  sz n = 0, i, w = 0, got = 0;
  u8 * b, * o;
  int any = 0;
  Fi(x->npg,
    i32 s = x->pg[i].st;
    if (s >= 0 && x->sr[s].kind == S_SUB && x->sr[s].k == k) n += x->pg[i].len);
  if (n) {
    b = xmalloc(n);  o = xmalloc(n);
    Fi(x->npg,
      i32 s = x->pg[i].st;
      if (s >= 0 && x->sr[s].kind == S_SUB && x->sr[s].k == k) {
        bf_read(x->in, x->pg[i].off, b + w, x->pg[i].len);  w += x->pg[i].len;
      });
    any = blr_mem_enc(b, n, level, o, n - 1, &got);
    xfree(b);
    if (any) { x->sub[k] = o;  x->subn[k] = got; }
    else xfree(o);
  }
  if (!any)
    Fi(x->nsr, if (x->sr[i].kind == S_SUB && x->sr[i].k == k) x->sr[i].bad = 1);
}

static void vid_free(tvid * v) {
  if (!v->live) return;
  tm_state_free(v->st);
  if (v->stage == 2) th_frame_free(&v->f);
  if (v->stage) th_setup_free(&v->s);
  xfree(v->q);  xfree(v->img);  xfree(v->pk);
  memset(v, 0, sizeof *v);
}

static void vid_new(tvid * v, i32 first) {
  vid_free(v);
  v->live = v->first = 1;  v->pg = first;  v->prev = P_RAW;
}

static int own(const u8 * b, sz n, int t) {
  return n >= 7 && b[0] == t && !memcmp(b + 1, "theora", 6);
}

static void feed(tx * x, tvid * v, const u8 * b, sz n) {
  sz most = MIN(NFMAX, 4096 + 2 * x->size);
  if (own(b, n, 0x80) && !v->stage) {
    if (!th_ident(&v->s, b, n)) return;
    v->stage = 1;
    if (v->s.ver >= TH_ONE) return;
  } else if (!own(b, n, 0x82) || v->stage != 1) return;
  if (th_tables(&v->s, b, n) && th_size(&v->s, most)) {
    v->stage = 2;  v->base = v->s.ver < 0x030201 ? -1 : 0;
  } else { th_setup_free(&v->s);  v->stage = 0; }
}

static void vid_alloc(tx * x, tvid * v) {
  if (v->st) return;
  th_geom(&v->s, NFMAX);
  th_frame_init(&v->f, &v->s);
  v->st = tm_state(x->m, &v->s);
}

static int work_ok(tx * x, tvid * v, sz n) {
  const uint64_t w = x->work + (uint64_t) v->s.nf;
  if (w > WORK0 + WORKB * (x->seen + n)) return 0;
  x->work = w;
  vid_alloc(x, v);
  return 1;
}

static int seg_load(tx * x, tvid * v) {
  int cut;
  while (v->pg >= 0) {
    const tpage * p = x->pg + v->pg;
    if (!v->img) v->img = xmalloc(PGMAX);
    if (v->seg < 0) {
      page_at(x->in, p->off, &v->p, v->img, &cut);
      v->at = OGG_HDRMIN + (sz) v->p.nseg;  v->room = p->len;  v->seg = 0;
    }
    if (v->seg < v->p.nseg) return 1;
    v->pg = p->next;  v->seg = -1;
  }
  return 0;
}

static sz fetch(tx * x, tvid * v, int * open, sz * avail) {
  sz n = 0;
  *open = 1;  *avail = 0;
  while (seg_load(x, v)) {
    sz l = v->p.lace[v->seg++], ok;
    v->pk = xgrow(v->pk, &v->pcap, n + l + 1, 1, 65536);
    memcpy(v->pk + n, v->img + v->at, l);
    ok = v->at >= v->room ? 0 : MIN(l, v->room - v->at);
    if (*avail == n) *avail += ok;
    n += l;  v->at += l;
    if (l < 255) { *open = 0;  break; }
  }
  return n;
}

static int cut_frame(tx * x, tvid * v, sz n) {
  sz k = 0;
  int ok = 0;
  if (v->stage < 2) return 0;
  if (!x->dec && n > 16 && !(v->pk[0] & 0x80) && work_ok(x, v, n)) {
    v->f.cut = 1;
    ok = th_parse(&v->f, &v->s, v->pk, n) && (k = th_write(&v->f, &v->s)) >= n &&
         !memcmp(v->f.out, v->pk, n);
  }
  if (!tm_sym(x->m, 43, 1, (u32) ok, 0)) return 0;
  if (x->dec) FATAL_UNLESS(work_ok(x, v, n), "corrupt Theora archive");
  tm_frame(x->m, v->st, &v->s, &v->f);
  if (x->dec) {
    k = th_write(&v->f, &v->s);
    FATAL_UNLESS(k >= n, "corrupt Theora frame");
    memcpy(v->pk, v->f.out, n);
  }
  return 1;
}

static int setup_known(tx * x, tvid * v, sz n) {
  int i, k = 0;
  sz at = 0;
  if (!x->dec)
    Fi(TH_NKNOWN,
      if (n == TH_KNOWNLEN[i] && !memcmp(v->pk, TH_KNOWN + at, n)) k = i + 1;
      at += TH_KNOWNLEN[i]);
  k = tm_sym(x->m, 42, 3, (u32) k, 0);
  if (!k) return 0;
  FATAL_UNLESS(k <= TH_NKNOWN && n == TH_KNOWNLEN[k - 1], "corrupt Theora setup");
  at = 0;
  Fi(k - 1, at += TH_KNOWNLEN[i]);
  memcpy(v->pk, TH_KNOWN + at, n);
  return 1;
}

static void packet(tx * x, tvid * v) {
  th_model * m = x->m;
  int kind = P_RAW, open = 0, inter = 1;
  sz n = 0, avail = 0, k = 0;
  u8 * b;
  if (!x->dec) {
    n = fetch(x, v, &open, &avail);
    FATAL_UNLESS(n || !open, "internal: Theora packet list");
    if (open || avail < n) kind = P_OPEN;
    else if (!n) kind = P_EMPTY;
    else if (v->stage == 2 && !(v->pk[0] & 0x80) && work_ok(x, v, n)) {
      v->f.cut = 0;
      if (th_parse(&v->f, &v->s, v->pk, n)) {
        k = th_write(&v->f, &v->s);
        if (k && k <= n && !memcmp(v->f.out, v->pk, k)) kind = P_FRAME;
        else k = 0;
      }
    }
  }
  kind = tm_sym(m, 30, 2, (u32) kind, (u32) (v->prev * 4 + v->stage));
  v->prev = kind;
  if (kind == P_FRAME) {
    FATAL_UNLESS(v->stage == 2, "corrupt Theora archive");
    vid_alloc(x, v);
    tm_frame(m, v->st, &v->s, &v->f);
    inter = v->f.inter;
    if (x->dec) {
      k = th_write(&v->f, &v->s);
      FATAL_UNLESS(k > 0, "corrupt Theora frame");
      n = k;
      v->pk = xgrow(v->pk, &v->pcap, k + 1, 1, 65536);
      memcpy(v->pk, v->f.out, k);
    }
    { sz t = (sz) tm_num(m, N_TAIL, n - k);
      if (x->dec) {
        FATAL_UNLESS(t <= x->size, "corrupt Theora archive");
        n = k + t;
        v->pk = xgrow(v->pk, &v->pcap, n + 1, 1, 65536);
      }
      if (t) tm_bytes(m, v->pk + k, t); }
    if (x->dec) {
      x->work += (uint64_t) v->s.nf;
      FATAL_UNLESS(x->work <= WORK0 + WORKB * (x->seen + n) && !rc_dec_spent(&x->d),
                   "corrupt Theora archive");
    }
  } else if (kind != P_EMPTY) {
    n = (sz) tm_num(m, N_LEN, n);
    FATAL_UNLESS(n <= x->size + PGMAX, "corrupt Theora archive");
    if (kind == P_OPEN) {
      open = tm_sym(m, 31, 1, (u32) open, 0);
      avail = n - (sz) tm_num(m, N_AVAIL, n - avail);
      FATAL_UNLESS(avail <= n && n - avail <= OGG_MAXSEG * OGG_MAXSEG &&
                   (!open || (n && n % 255 == 0)), "corrupt Theora archive");
    } else avail = n;
    if (x->dec) {
      v->pk = xgrow(v->pk, &v->pcap, n + 1, 1, 65536);
      memset(v->pk + avail, 0, n - avail);
    }
    if (kind == P_OPEN) k = (sz) cut_frame(x, v, avail);
    if (kind == P_RAW && v->stage == 1) k = (sz) setup_known(x, v, n);
    if (!k) tm_bytes(m, v->pk, avail);
    b = v->pk;
    if (kind == P_RAW) feed(x, v, b, n);
    if (n && b[0] & 0x80) inter = 2;
    else if (n) inter = b[0] >> 6 & 1;
  } else n = 0;
  if (v->stage == 2 && inter < 2) {
    v->fr++;
    v->keys[v->fr & 3] = inter ? v->keys[(v->fr - 1) & 3] : v->fr;
  }
  if (x->dec) {
    if (v->qh) {
      memmove(v->q, v->q + v->qh, v->qn - v->qh);
      v->qn -= v->qh;  v->qh = 0;
    }
    v->q = xgrow(v->q, &v->qcap, v->qn + n + 1, 1, 65536);
    if (n) memcpy(v->q + v->qn, v->pk, n);
    v->qn += n;
  }
  x->seen += n;
  v->have = 1;  v->open = open;  v->rem = n;
}

static uint64_t gran_at(const tvid * v, int lag) {
  int64_t n = v->fr - lag, k = v->keys[n & 3];
  if (v->stage < 2 || !v->fr) return 0;
  return ((uint64_t) v->base + (uint64_t) k) << v->s.shift | (uint64_t) (n - k);
}

static void page(tx * x, tvid * v, const tpage * tp) {
  th_model * m = x->m;
  ogg_page p;
  int cut = 0, n = 0, done = 0, np = 0, i, mid = v->have, crcok = 1;
  u8 * b = x->img;
  sz bl = 0;
  uint64_t g = 0, w;
  memset(&p, 0, sizeof p);
  if (!x->dec) {
    page_at(x->in, tp->off, &p, b, &cut);
    g = (uint64_t) p.ghi << 32 | p.glo;
    crcok = !cut && ogg_crc_ok(b, OGG_HDRMIN + (sz) p.nseg + p.blen);
  }
  p.type = (u8) tm_sym(m, 32, 3, p.type, (u32) (v->first * 2 + mid));
  if (!tm_sym(m, 33, 1, p.nseg == 0, (u32) v->stage))
    for (;;) {
      sz segs, take, room = (sz) (255 - n), most;
      if (!v->have) packet(x, v);
      segs = v->rem / 255 + !v->open;
      most = MIN(segs, room);
      take = x->dec ? most : MIN(most, (sz) (p.nseg - n));
      if (tm_sym(m, 34, 1, take < most, (u32) (segs > room)))
        take = 1 + (sz) tm_sym(m, 35, 8, (u32) take - 1, 0);
      FATAL_UNLESS(take && take <= most, "corrupt Theora page");
      Fi((int) take,
        u8 l = (u8) MIN(v->rem, 255);
        p.lace[n++] = l;  bl += l;  v->rem -= l);
      if (take < segs) { mid = 1;  break; }
      v->have = 0;  mid = 0;  done += !v->open;  np++;
      if (n == 255) break;
      if (v->open) {
        FATAL_UNLESS(x->dec || n == p.nseg, "internal: Theora page");
        break;
      }
      if (tm_sym(m, 36, 1, n == p.nseg,
                 (u32) (((v->stage == 2) * 4 + MIN(np, 3)) * 64 +
                        blr_ilog((u32) (bl + 1)) * 2 + (bl > 4096)))) break;
    }
  p.nseg = n;
  w = !done ? (v->hold ? v->gran : ~(uint64_t) 0) : gran_at(v, v->lag);
  if (tm_sym(m, 37, 1, g != w, (u32) ((done > 0) * 2 + (v->fr > 0)))) {
    uint64_t o = v->hold ? ~(uint64_t) 0 : v->gran;
    int l = 0;
    if (!done && tm_sym(m, 44, 1, g == o, 0)) { g = o;  v->hold = !v->hold; }
    else {
      if (!x->dec) while (l < 3 && (!done || g != gran_at(v, l))) l++;
      l = tm_sym(m, 45, 2, (u32) l, (u32) (done > 0));
      if (l < 3) { v->lag = l;  g = gran_at(v, l); }
      else {
        g = tm_raw(m, g, 64);
        if (done && v->stage == 2 && v->fr)
          v->base = (int64_t) ((g >> v->s.shift) -
                               (uint64_t) v->keys[(v->fr - v->lag) & 3]);
      }
    }
  } else g = w;
  v->gran = g;
  { u32 e = v->first ? 0 : v->seq + 1;
    if (tm_sym(m, 38, 1, p.seq != e, 0)) p.seq = (u32) tm_raw(m, p.seq, 32);
    else p.seq = e;
    v->seq = p.seq; }
  crcok = !tm_sym(m, 39, 1, !crcok, 0);
  v->first = 0;
  if (!x->dec) {
    if (!crcok) tm_raw(m, rd32le(b + 22), 32);
    return;
  }
  FATAL_UNLESS(bl <= v->qn - v->qh, "corrupt Theora page");
  memcpy(b, "OggS", 4);  b[4] = 0;  b[5] = p.type;
  wr64le(b + 6, g);  wr32le(b + 14, v->serial);  wr32le(b + 18, p.seq);
  b[26] = (u8) n;
  Fi(n, b[OGG_HDRMIN + i] = p.lace[i]);
  if (bl) memcpy(b + OGG_HDRMIN + n, v->q + v->qh, bl);
  v->qh += bl;
  bl += OGG_HDRMIN + (sz) n;
  if (crcok) ogg_crc_set(b, bl);
  else wr32le(b + 22, (u32) tm_raw(m, 0, 32));
  bl = MIN(bl, x->size - x->out->len);
  if (bl) bf_write(x->out, x->out->len, b, bl);
}

static int item(tx * x, int v) {
  v = tm_sym(x->m, 40, 4, (u32) v, (u32) (x->a * 16 + x->b));
  x->a = x->b;  x->b = v;
  return v;
}

static void raw_run(tx * x, sz off, sz n) {
  u8 * b = xmalloc(65536);
  n = (sz) tm_num(x->m, N_RUN, n);
  if (x->dec)
    FATAL_UNLESS(n && n <= x->size - x->out->len, "corrupt Theora archive");
  while (n) {
    sz k = MIN(n, 65536);
    if (!x->dec) bf_read(x->in, off, b, k);
    tm_bytes(x->m, b, k);
    if (x->dec) bf_write(x->out, x->out->len, b, k);
    off += k;  n -= k;
  }
  xfree(b);
}

static void sub_page(tx * x, int k) {
  const u8 * b = x->sub[k] + x->subat[k];
  sz n = x->subn[k] - x->subat[k], l, i;
  FATAL_UNLESS(n, "corrupt Theora archive");
  l = n < OGG_HDRMIN ? n : OGG_HDRMIN + (sz) b[26];
  if (l < n) Fi((sz) b[26], l += b[OGG_HDRMIN + i]);
  l = MIN(l, n);
  FATAL_UNLESS(l <= x->size - x->out->len, "corrupt Theora archive");
  bf_write(x->out, x->out->len, b, l);
  x->subat[k] += l;
}

static void run_enc(tx * x) {
  sz i;
  Fi(x->npg,
    const tpage * p = x->pg + i;
    tserial * s = p->st < 0 ? NULL : x->sr + p->st;
    blr_progress_update(p->off);
    if (!s || s->bad) {
      sz n = p->len;
      while (i + 1 < x->npg && (x->pg[i + 1].st < 0 || x->sr[x->pg[i + 1].st].bad))
        n += x->pg[++i].len;
      item(x, I_RAW);  raw_run(x, p->off, n);
    } else if (s->kind == S_SUB) item(x, I_SUB + s->k);
    else {
      if (s->first == (i32) i) {
        u8 b[4];
        bf_read(x->in, p->off + 14, b, 4);
        item(x, I_NEW);
        tm_sym(x->m, 41, 2, (u32) s->k, 0);  tm_raw(x->m, rd32le(b), 32);
        vid_new(x->v + s->k, (i32) i);
        x->v[s->k].serial = rd32le(b);  x->v[s->k].seg = -1;
      }
      item(x, I_VID + s->k);
      page(x, x->v + s->k, p);
    });
  item(x, I_END);
}

static void run_dec(tx * x) {
  for (;;) {
    int k = item(x, 0);
    FATAL_UNLESS(k < I_N && !rc_dec_spent(&x->d), "corrupt Theora archive");
    if (k == I_END) break;
    if (k == I_RAW) raw_run(x, 0, 0);
    else if (k >= I_SUB) {
      FATAL_UNLESS(k - I_SUB < x->nsub, "corrupt Theora archive");
      sub_page(x, k - I_SUB);
    }
    else if (k == I_NEW) {
      int s = tm_sym(x->m, 41, 2, 0, 0);
      vid_new(x->v + s, -1);
      x->v[s].serial = (u32) tm_raw(x->m, 0, 32);
    } else {
      FATAL_UNLESS(x->v[k - I_VID].live && x->out->len < x->size,
                   "corrupt Theora archive");
      page(x, x->v + k - I_VID, NULL);
    }
    blr_progress_update(x->out->len);
  }
}

int theora_pack(const char * in, const char * out, int level) {
  tx * x = xcalloc(1, sizeof *x);
  u8 h[THA_HDR + 1], b[8];
  int i, map[NINNER], cfg = tm_level_cfg(level);
  sz j;
  x->in = bf_open(in, 0);  x->size = x->in->len;
  FATAL_UNLESS(x->size < SIZE_MAX / 4, "%s: too large for this build", in);
  x->img = xmalloc(PGMAX);
  scan(x);
  Fi(NINNER, inner_enc(x, i, level));
  x->out = bf_open(out, 1);
  Fi(NINNER, map[i] = 0;  if (x->sub[i]) map[i] = x->nsub++);
  Fj(x->nsr, if (x->sr[j].kind == S_SUB) x->sr[j].k = map[x->sr[j].k]);
  memcpy(h, ARC_MAGIC, ARC_MAGLEN);
  h[ARC_MAGLEN] = ARC_VERSION;  h[ARC_MAGLEN + 1] = ARC_KTHEO;
  h[ARC_MAGLEN + 2] = (u8) cfg;  h[ARC_MAGLEN + 3] = 0;
  wr64le(h + ARC_MAGLEN + 4, x->size);  wr32le(h + ARC_MODHDR, arc_sum_get());
  h[THA_HDR] = (u8) x->nsub;
  bf_write(x->out, 0, h, sizeof h);
  Fi(NINNER,
    if (x->sub[i]) {
      wr64le(b, x->subn[i]);
      bf_write(x->out, x->out->len, b, 8);
      bf_write(x->out, x->out->len, x->sub[i], x->subn[i]);
      xfree(x->sub[i]);  x->sub[i] = NULL;
    });
  rc_enc_file(&x->e, x->out);
  x->m = tm_new(cfg, &x->e, NULL);
  blr_progress_begin(in, "encoding", x->size);
  run_enc(x);
  blr_progress_end();
  wr64le(b, rc_enc_finish(&x->e));
  bf_write(x->out, x->out->len, b, 8);
  tm_free(x->m);
  Fi(NSLOT, vid_free(x->v + i));
  bf_close(x->out);  bf_close(x->in);
  xfree(x->pg);  xfree(x->sr);  xfree(x->img);  xfree(x);
  return BLR_EXIT_OK;
}

int theora_unpack(const char * in, const char * out, int level) {
  tx * x = xcalloc(1, sizeof *x);
  u8 h[THA_HDR + 1], b[8];
  uint64_t n;
  sz at = THA_HDR + 1;
  int i, j, rc = BLR_EXIT_OK;
  x->dec = 1;
  x->in = bf_open(in, 0);
  FATAL_UNLESS(x->in->len >= at, "%s: not a Theora archive", in);
  bf_read(x->in, 0, h, at);
  n = rd64le(h + ARC_MAGLEN + 4);
  FATAL_UNLESS(arc_is_theora(h, at) && !h[ARC_MAGLEN + 3] &&
               tm_cfg_ok(h[ARC_MAGLEN + 2]) && h[THA_HDR] <= NINNER,
               "%s: corrupt Theora archive", in);
  FATAL_UNLESS(n < SIZE_MAX / 4, "%s: too large for this build", in);
  x->size = (sz) n;  x->nsub = h[THA_HDR];
  Fi(x->nsub,
    u8 * a;
    FATAL_UNLESS(x->in->len - at >= 8, "%s: corrupt Theora archive", in);
    bf_read(x->in, at, b, 8);
    n = rd64le(b);  at += 8;
    FATAL_UNLESS(n && n <= x->in->len - at, "%s: corrupt Theora archive", in);
    a = xmalloc((sz) n);
    bf_read(x->in, at, a, (sz) n);  at += (sz) n;
    FATAL_UNLESS(!arc_is_nest(a, (sz) n), "%s: corrupt Theora archive", in);
    rc = blr_mem_dec(a, (sz) n, level, x->sub + i, x->subn + i);
    xfree(a);
    if (rc) {
      Fj(i, xfree(x->sub[j]));
      bf_close(x->in);  xfree(x);
      return rc;
    });
  FATAL_UNLESS(x->in->len - at >= 8, "%s: corrupt Theora archive", in);
  bf_read(x->in, x->in->len - 8, b, 8);
  n = rd64le(b);
  FATAL_UNLESS(n == x->in->len - at - 8, "%s: corrupt Theora archive", in);
  x->out = bf_open(out, 1);
  bf_cap(x->out, x->size);
  x->img = xmalloc(PGMAX);
  rc_dec_file(&x->d, x->in, at, (sz) n);
  x->m = tm_new(h[ARC_MAGLEN + 2], NULL, &x->d);
  blr_progress_begin(in, "decoding", x->size);
  run_dec(x);
  blr_progress_end();
  FATAL_UNLESS(x->out->len == x->size, "%s: corrupt Theora archive", in);
  Fi(x->nsub, FATAL_UNLESS(x->subat[i] == x->subn[i],
                           "%s: corrupt Theora archive", in));
  rc_dec_free(&x->d);
  tm_free(x->m);
  Fi(NSLOT, vid_free(x->v + i));
  Fi(x->nsub, xfree(x->sub[i]));
  bf_close(x->out);  bf_close(x->in);
  xfree(x->img);  xfree(x);
  return BLR_EXIT_OK;
}

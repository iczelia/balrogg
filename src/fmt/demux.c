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

/*  Part of ogg.c.  The demultiplexer decides what the Vorbis or Opus coder
    sees of a physical Ogg stream.  Every logical stream that starts with
    the coder's header is kept; the pages of each kept stream are put one
    stream after another, which the coders read as a chain of links.  Bytes
    that are not pages, the pages of other streams (Theora, Skeleton, FLAC,
    anything else) and pages past an end of stream become gaps, coded as
    bytes.  A packet cut off at the end of a stream, or a continuation with
    no packet to continue, is stripped from its page, so the coder sees only
    whole packets; the stripped segments are coded beside the gaps.  The
    extension stream records the strips and, when kept streams interleave,
    the order of their pages.  Expanding reverses the steps: the coder
    writes its pages, the strips go back, the pages return to their order,
    and the gaps are put in.  A model for another codec can take over the
    pages of its streams from the gaps later.  */

#define DX_SPAN   65536
#define DX_LIVE   64
#define DX_PAGE   (OGG_HDRMIN + OGG_MAXSEG + OGG_MAXSEG * OGG_MAXSEG)
#define DX_PATCH  1
#define DX_MUX    2

struct ogg_dxpage {
  sz off, len;
  u32 seq;
  int stream, next;
  u8 type, nseg, lead, trail, ends, x, pre, suf;
};

typedef struct { u32 serial;  int first, last; } dx_stream;

static int dx_head(const ogg_page * p, const u8 * body) {
  if (!(p->type & 2) || p->type & 1 || !p->np) return 0;
  if (p->plen[0] >= 7 && !memcmp(body, "\001vorbis", 7)) return OGG_VORBIS;
  if (p->plen[0] >= 8 && !memcmp(body, "OpusHead", 8)) return OGG_OPUS;
  return 0;
}

static sz id3_end(blr_file * f) {
  u8 h[10];
  sz n;
  if (f->len < sizeof h) return 0;
  bf_read(f, 0, h, sizeof h);
  if (memcmp(h, "ID3", 3) || h[3] == 0xFF || h[4] == 0xFF ||
      (h[6] | h[7] | h[8] | h[9]) & 0x80) return 0;
  n = (sz) h[6] << 21 | (sz) h[7] << 14 | (sz) h[8] << 7 | h[9];
  n += sizeof h + (h[5] & 0x10 ? sizeof h : 0);
  return MIN(n, f->len);
}

int ogg_probe(blr_file * f, sz * head) {
  u8 * image = xmalloc(DX_PAGE), * blk = xmalloc(GAP_BLK + 3);
  sz x = id3_end(f), lim;
  int k = 0;
  ogg_page p;
  lim = x < f->len - MIN(f->len, DX_SPAN) ? x + DX_SPAN : f->len;
  if (!valid_at(f, x, &p, image)) x = resync(f, x, lim, &p, image, blk);
  while (x < f->len) {
    sz n = valid_at(f, x, &p, image);
    if (!n) {
      lim = x < f->len - MIN(f->len, DX_SPAN) ? x + DX_SPAN : f->len;
      x = resync(f, x, lim, &p, image, blk);  continue;
    }
    if (!(p.type & 2)) break;
    k = dx_head(&p, image + OGG_HDRMIN + p.nseg);
    if (k) { *head = x + OGG_HDRMIN + (sz) p.nseg;  break; }
    x += n;
  }
  xfree(image);  xfree(blk);
  return k;
}

static void dx_fill(ogg_dxpage * q, const ogg_page * p, const u8 * image,
                    sz off, sz len) {
  const u8 * lace = image + OGG_HDRMIN;
  int i, n = p->nseg;
  q->off = off;  q->len = len;  q->seq = p->seq;  q->type = p->type;
  q->nseg = (u8) n;  q->stream = q->next = -1;  q->pre = q->suf = 0;
  q->lead = q->trail = q->ends = q->x = 0;
  Fi(n, if (lace[i] < OGG_MAXSEG) q->ends++);
  for (i = 0; i < n && lace[i] == OGG_MAXSEG; i++) ;
  q->lead = (u8) (i < n ? i + 1 : n);
  if (i < n) q->x = lace[i];
  for (i = n; i > 0 && lace[i - 1] == OGG_MAXSEG; i--) ;
  q->trail = (u8) (n - i);
}

static void dx_drop(ogg_demux * d, int i) { d->pg[i].stream = -1; }

static void dx_cut(ogg_demux * d, int from, int upto) {
  int j;
  d->pg[from].suf = d->pg[from].trail;
  for (j = d->pg[from].next; j >= 0 && j != upto; j = d->pg[j].next)
    dx_drop(d, j);
}

static void dx_repair(ogg_demux * d, const dx_stream * s) {
  int i, prev = -1, open = 0, start = -1, lost = 0;
  u32 pseq = 0;
  for (i = s->first; i >= 0; i = d->pg[i].next) {
    ogg_dxpage * q = d->pg + i;
    int cont = q->type & 1, disc = prev >= 0 && q->seq != pseq + 1;
    prev = i;  pseq = q->seq;
    lost |= disc;
    if (open && (!cont || lost || !q->nseg)) { dx_cut(d, start, i);  open = 0; }
    if (cont && !open && lost) {
      if (q->lead == q->nseg) { dx_drop(d, i);  continue; }
      q->pre = q->lead;
    }
    lost = 0;
    if (!q->trail) { open = 0;  continue; }
    if (!(open && cont && !q->ends)) { open = 1;  start = i; }
  }
  if (open) dx_cut(d, start, -1);
}

static int dx_whole(const ogg_demux * d, const dx_stream * s, int codec) {
  int i, n = 0;
  if (d->pg[s->first].stream < 0) return 0;
  for (i = s->first; i >= 0; i = d->pg[i].next) {
    const ogg_dxpage * q = d->pg + i;
    if (q->stream < 0) continue;
    n += q->ends - (q->pre != 0);
  }
  return n >= (codec == OGG_VORBIS ? 3 : 2);
}

static sz dx_strip(blr_file * raw, const ogg_dxpage * q, u8 * image,
                   u8 * out) {
  sz i, head, tail = (sz) q->suf * OGG_MAXSEG, nseg = q->nseg, n;
  bf_read(raw, q->off, image, q->len);
  head = 0;
  Fi(q->pre, head += image[OGG_HDRMIN + i]);
  memcpy(out, image, OGG_HDRMIN);
  if (q->pre) out[5] = (u8) (out[5] & ~1);
  n = nseg - q->pre - q->suf;
  out[26] = (u8) n;
  memcpy(out + OGG_HDRMIN, image + OGG_HDRMIN + q->pre, n);
  i = q->len - OGG_HDRMIN - nseg - head - tail;
  memcpy(out + OGG_HDRMIN + n, image + OGG_HDRMIN + nseg + head, i);
  n += OGG_HDRMIN + i;
  ogg_crc_set(out, n);
  return n;
}

static blr_file * dx_view(ogg_demux * d) {
  u8 * image = NULL, * page = NULL;
  blr_file * v;
  sz from = 0, n = 0;
  int k;
  if (!d->gaps.n && !d->mux && !d->npatch) return d->raw;
  v = bf_splice(d->raw);
  if (d->npatch) {
    image = xmalloc(DX_PAGE);  page = xmalloc(DX_PAGE);
    d->strip = bf_heap();  bf_splice_more(v, d->strip);
  }
  Fk(d->nkept,
    const ogg_dxpage * q = d->pg + d->order[k];
    sz at = q->off, len = q->len;
    if (q->pre || q->suf) {
      at = d->raw->len + d->strip->len;
      len = dx_strip(d->raw, q, image, page);
      bf_write(d->strip, d->strip->len, page, len);
    }
    if (n && from + n == at) n += len;
    else { bf_splice_add(v, from, n);  from = at;  n = len; });
  bf_splice_add(v, from, n);
  xfree(image);  xfree(page);
  return v;
}

int ogg_demux_open(ogg_demux * d, blr_file * raw, int codec) {
  u8 * image = xmalloc(DX_PAGE), * blk = NULL;
  dx_stream * st = NULL;
  int live[DX_LIVE], * id = NULL;
  int nlive = 0, nst = 0, foreign = 0, i, j, k;
  sz at = 0, cap = 0, scap = 0, clean = 0, end = 0;

  memset(d, 0, sizeof *d);
  d->raw = raw;
  while (at < raw->len) {
    ogg_page p;
    ogg_dxpage * q;
    sz n = valid_at(raw, at, &p, image);
    int s = -1, h;
    if (!n) {
      if (!blk) blk = xmalloc(GAP_BLK + 3);
      at = resync(raw, at, raw->len, &p, image, blk);  continue;
    }
    FATAL_UNLESS(d->npg < INT_MAX, "too many Ogg pages");
    d->pg = xgrow(d->pg, &cap, (sz) d->npg + 1, sizeof *d->pg, 256);
    q = d->pg + d->npg;
    dx_fill(q, &p, image, at, n);
    h = dx_head(&p, image + OGG_HDRMIN + p.nseg);
    Fj(nlive, if (st[live[j]].serial == p.serial) break);
    if (p.type & 2 && h) {
      if (j < nlive) live[j] = live[--nlive];
      if (h == codec && nlive < DX_LIVE) {
        st = xgrow(st, &scap, (sz) nst + 1, sizeof *st, 8);
        st[nst].serial = p.serial;  st[nst].first = st[nst].last = -1;
        live[nlive++] = s = nst++;
      } else foreign = 1;
    } else if (j < nlive) s = live[j];
    else if (p.type & 2) foreign = 1;
    else if (codec == OGG_VORBIS && nlive == 1 && !foreign) s = live[0];
    if (s >= 0) {
      q->stream = s;
      if (st[s].last >= 0) d->pg[st[s].last].next = d->npg;
      else st[s].first = d->npg;
      st[s].last = d->npg;
      if (p.type & 4 && codec == OGG_VORBIS)
        Fj(nlive, if (live[j] == s) { live[j] = live[--nlive];  break; });
    }
    d->npg++;  at += n;
  }
  xfree(image);  xfree(blk);

  id = xmalloc((sz) (nst ? nst : 1) * sizeof *id);
  Fi(nst,
    dx_repair(d, st + i);
    for (j = st[i].first; j >= 0; j = d->pg[j].next) {
      const ogg_dxpage * q = d->pg + j;
      if ((q->pre || q->suf) && q->pre + q->suf >= q->nseg) dx_drop(d, j);
    }
    id[i] = -1;
    if (!dx_whole(d, st + i, codec))
      for (j = st[i].first; j >= 0; j = d->pg[j].next) dx_drop(d, j);
    else id[i] = d->nstream++);
  d->order = xmalloc((sz) (d->npg ? d->npg : 1) * sizeof *d->order);
  Fi(nst,
    if (id[i] < 0) continue;
    for (j = st[i].first; j >= 0; j = d->pg[j].next)
      if (d->pg[j].stream >= 0) {
        d->pg[j].stream = id[i];  d->order[d->nkept++] = j;
        if (d->pg[j].pre || d->pg[j].suf) d->npatch++;
      });
  Fk(d->nkept, if (k && d->order[k] < d->order[k - 1]) d->mux = 1);
  xfree(id);  xfree(st);

  Fi(d->npg,
    const ogg_dxpage * q = d->pg + i;
    if (q->off > end) gap_add(&d->gaps, clean, end, q->off - end);
    if (q->stream >= 0) clean += q->len;
    else gap_add(&d->gaps, clean, q->off, q->len);
    end = q->off + q->len);
  if (raw->len > end) gap_add(&d->gaps, clean, end, raw->len - end);
  if (!d->nkept) return 1;
  d->view = dx_view(d);
  return 0;
}

int ogg_demux_ext(const ogg_demux * d) { return d->mux || d->npatch; }

void ogg_demux_close(ogg_demux * d) {
  if (d->view && d->view != d->raw) bf_close(d->view);
  bf_close(d->strip);
  ogg_gaps_free(&d->gaps);
  xfree(d->pg);  xfree(d->order);
  memset(d, 0, sizeof *d);
}

#define DX_CTX 32
static int dx_ctx(sz prev, sz run) { return (int) (prev & 7) * 4 + (int) MIN(run, 3); }

void ogg_demux_enc(const ogg_demux * d, blr_file * stream) {
  rc_enc e;
  gap_model m;
  u8 * image = xmalloc(DX_PAGE);
  int k, prev = -1;
  rc_enc_file(&e, stream);  gm_init(&m);
  rc_enc_bits(&e, (uint64_t) ((d->npatch ? DX_PATCH : 0) |
                              (d->mux ? DX_MUX : 0)), 2);
  if (d->npatch) {
    gap_num_enc(&e, (sz) d->npatch);
    Fk(d->nkept,
      const ogg_dxpage * q = d->pg + d->order[k];
      sz i, head = 0, tail = (sz) q->suf * OGG_MAXSEG;
      if (!q->pre && !q->suf) continue;
      gap_num_enc(&e, (sz) (k - prev - 1));  prev = k;
      rc_enc_bits(&e, q->pre, 8);  rc_enc_bits(&e, q->suf, 8);
      if (q->pre) rc_enc_bits(&e, q->x, 8);
      bf_read(d->raw, q->off, image, q->len);
      Fi(q->pre, head += image[OGG_HDRMIN + i]);
      Fi(head, gm_enc(&m, &e, image[OGG_HDRMIN + q->nseg + i]));
      Fi(tail, gm_enc(&m, &e, image[q->len - tail + i])));
  }
  if (d->mux) {
    sz * cnt = xcalloc((sz) d->nstream, sizeof *cnt);
    u16 sp[DX_CTX];
    int nb = d->nstream > 2 ? (int) blr_ilog((u32) d->nstream - 2) : 0;
    int run = 0, s;
    prev = 0;
    Fk(d->nkept, cnt[d->pg[d->order[k]].stream]++);
    gap_num_enc(&e, (sz) d->nstream);
    Fk(d->nstream, gap_num_enc(&e, cnt[k]));
    rc_probs_init(sp, DX_CTX);
    Fk(d->npg,
      int same;
      s = d->pg[k].stream;
      if (s < 0) continue;
      same = s == prev;
      rc_enc_bit(&e, sp + dx_ctx((sz) prev, (sz) run), same);
      if (!same && nb) rc_enc_bits(&e, (uint64_t) (s < prev ? s : s - 1), nb);
      run = same ? run + 1 : 0;  prev = s);
    xfree(cnt);
  }
  rc_enc_finish(&e);  rc_enc_free(&e);  xfree(image);
}

typedef struct { sz idx, at;  u8 pre, suf, x; } dx_patch;

static sz dx_grow(const dx_patch * t) {
  return (sz) t->pre + t->suf + (sz) t->suf * OGG_MAXSEG +
         (t->pre ? (sz) (t->pre - 1) * OGG_MAXSEG + t->x : 0);
}

static sz dx_unstrip(const dx_patch * t, const u8 * pb, const u8 * c, u8 * o) {
  sz nseg = c[26], body = 0, i, nn = nseg + t->pre + t->suf;
  sz head = t->pre ? (sz) (t->pre - 1) * OGG_MAXSEG + t->x : 0;
  sz tail = (sz) t->suf * OGG_MAXSEG, n;
  u8 * b;
  FATAL_UNLESS(nn <= OGG_MAXSEG, "a stripped Ogg page has %lu segments",
               (unsigned long) nn);
  Fi(nseg, body += c[OGG_HDRMIN + i]);
  memcpy(o, c, OGG_HDRMIN);
  if (t->pre) o[5] |= 1;
  o[26] = (u8) nn;
  memset(o + OGG_HDRMIN, OGG_MAXSEG, nn);
  if (t->pre) o[OGG_HDRMIN + t->pre - 1] = t->x;
  memcpy(o + OGG_HDRMIN + t->pre, c + OGG_HDRMIN, nseg);
  b = o + OGG_HDRMIN + nn;
  memcpy(b, pb + t->at, head);
  memcpy(b + head, c + OGG_HDRMIN + nseg, body);
  memcpy(b + head + body, pb + t->at + head, tail);
  n = OGG_HDRMIN + nn + head + body + tail;
  ogg_crc_set(o, n);
  return n;
}

void ogg_demux_dec(blr_file * out, blr_file * f, sz off, sz len) {
  rc_dec d;
  gap_model m;
  dx_patch * pt = NULL;
  u8 * pb = NULL, * c = xmalloc(DX_PAGE), * o = xmalloc(DX_PAGE),
     hdr[OGG_HDRMIN + OGG_MAXSEG];
  sz * po = NULL, * cnt = NULL, * first = NULL, npt = 0, nb = 0, bcap = 0,
     pcap = 0, npg = 0, at = 0, ns = 0, grow = 0, i, j, k,
     most = out->len / OGG_HDRMIN;
  int flags;
  rc_dec_file(&d, f, off, len);  gm_init(&m);
  flags = (int) rc_dec_bits(&d, 2);
  FATAL_UNLESS(flags, "an empty Ogg extension");
  if (flags & DX_PATCH) {
    npt = gap_num_dec(&d);
    FATAL_UNLESS(npt && npt <= most, "invalid Ogg strip table");
    pt = xmalloc(npt * sizeof *pt);
    Fi(npt,
      sz dl = gap_num_dec(&d), b;
      dx_patch * t = pt + i;
      FATAL_UNLESS(dl <= most && (!i || pt[i - 1].idx < most - dl),
                   "invalid Ogg strip");
      t->idx = i ? pt[i - 1].idx + 1 + dl : dl;
      t->pre = (u8) rc_dec_bits(&d, 8);  t->suf = (u8) rc_dec_bits(&d, 8);
      t->x = t->pre ? (u8) rc_dec_bits(&d, 8) : 0;
      FATAL_UNLESS(!rc_dec_spent(&d), "the Ogg strip table ran out");
      FATAL_UNLESS((t->pre || t->suf) && t->x < OGG_MAXSEG &&
                   t->pre + t->suf <= OGG_MAXSEG, "invalid Ogg strip");
      b = dx_grow(t) - t->pre - t->suf;
      pb = xgrow(pb, &bcap, nb + b + 1, 1, 4096);
      t->at = nb;
      Fj(b, pb[nb + j] = (u8) gm_dec(&m, &d));
      nb += b;  grow += dx_grow(t);
      FATAL_UNLESS(!rc_dec_spent(&d) && nb / GAP_RATIO <= len + RC_SPENT_SLACK,
                   "the Ogg strips claim more bytes than their stream codes"));
  }
  if (flags & DX_MUX) {
    sz total = 0;
    ns = gap_num_dec(&d);
    FATAL_UNLESS(ns && ns <= most, "invalid Ogg stream count");
    cnt = xmalloc(ns * sizeof *cnt);  first = xmalloc(ns * sizeof *first);
    Fi(ns,
      cnt[i] = gap_num_dec(&d);
      FATAL_UNLESS(!rc_dec_spent(&d) && cnt[i] && cnt[i] <= most - total,
                   "invalid Ogg page count");
      first[i] = total;  total += cnt[i]);
  }

  while (at < out->len) {
    sz nseg, body = 0;
    FATAL_UNLESS(out->len - at >= OGG_HDRMIN, "a coded Ogg page is cut short");
    bf_read(out, at, hdr, OGG_HDRMIN);
    nseg = hdr[26];
    FATAL_UNLESS(!memcmp(hdr, "OggS", 4) &&
                 out->len - at - OGG_HDRMIN >= nseg,
                 "a coded Ogg page is cut short");
    bf_read(out, at + OGG_HDRMIN, hdr + OGG_HDRMIN, nseg);
    Fi(nseg, body += hdr[OGG_HDRMIN + i]);
    FATAL_UNLESS(out->len - at - OGG_HDRMIN - nseg >= body,
                 "a coded Ogg page is cut short");
    po = xgrow(po, &pcap, npg + 2, sizeof *po, 256);
    po[npg++] = at;  at += OGG_HDRMIN + nseg + body;
  }
  po = xgrow(po, &pcap, npg + 1, sizeof *po, 256);
  po[npg] = at;
  FATAL_UNLESS(!npt || pt[npt - 1].idx < npg,
               "Ogg strips name pages past the last");

  if (!(flags & DX_MUX)) {
    sz end = out->len, shift = grow;
    bf_resize(out, out->len + grow);
    for (k = npt; k-- > 0;) {
      const dx_patch * t = pt + k;
      sz s = po[t->idx], e = po[t->idx + 1], n;
      bf_move(out, e + shift, e, end - e);
      end = s;  shift -= dx_grow(t);
      bf_read(out, s, c, e - s);
      n = dx_unstrip(t, pb, c, o);
      bf_write(out, s + shift, o, n);
    }
  } else {
    u8 * g = xmalloc(out->len + grow + 1);
    sz * go = xmalloc((npg + 1) * sizeof *go), gl = 0, w = 0, prev = 0,
       run = 0, s, * used = xcalloc(ns, sizeof *used);
    u16 sp[DX_CTX];
    int nbit = ns > 2 ? (int) blr_ilog((u32) ns - 2) : 0;
    FATAL_UNLESS(first[ns - 1] + cnt[ns - 1] == npg,
                 "the Ogg page order covers %lu pages, the coder wrote %lu",
                 (unsigned long) (first[ns - 1] + cnt[ns - 1]),
                 (unsigned long) npg);
    for (i = k = 0; i < npg; i++) {
      sz n = po[i + 1] - po[i];
      go[i] = gl;
      if (k < npt && pt[k].idx == i) {
        bf_read(out, po[i], c, n);
        gl += dx_unstrip(pt + k++, pb, c, g + gl);
      } else { bf_read(out, po[i], g + gl, n);  gl += n; }
    }
    go[npg] = gl;
    rc_probs_init(sp, DX_CTX);
    Fi(npg,
      sz t;
      if (rc_dec_bit(&d, sp + dx_ctx(prev, run))) s = prev;
      else if (nbit) {
        s = (sz) rc_dec_bits(&d, nbit);
        if (s >= prev) s++;
      } else s = 1 - prev;
      FATAL_UNLESS(!rc_dec_spent(&d) && s < ns && used[s] < cnt[s],
                   "invalid Ogg page order");
      run = s == prev ? run + 1 : 0;  prev = s;
      t = first[s] + used[s]++;
      bf_write(out, w, g + go[t], go[t + 1] - go[t]);
      w += go[t + 1] - go[t]);
    xfree(g);  xfree(go);  xfree(used);
  }
  xfree(c);  xfree(o);  xfree(po);  xfree(pt);  xfree(pb);  xfree(cnt);
  xfree(first);
  rc_dec_free(&d);
}

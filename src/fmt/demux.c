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

/*  Part of ogg.c. Group the logical streams of each codec into a section
    for its coder; store other bytes as gaps. Save incomplete packet segments
    and the page order for decoding.  */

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

typedef struct { u32 serial;  int first, last, codec; } dx_stream;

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

static int dx_whole(const ogg_demux * d, const dx_stream * s) {
  int i, n = 0;
  if (d->pg[s->first].stream < 0) return 0;
  for (i = s->first; i >= 0; i = d->pg[i].next) {
    const ogg_dxpage * q = d->pg + i;
    if (q->stream < 0) continue;
    n += q->ends - (q->pre != 0);
  }
  return n >= (s->codec == OGG_VORBIS ? 3 : 2);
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

static blr_file * dx_view(ogg_demux * d, int k0, int k1) {
  u8 * image = NULL, * page = NULL;
  blr_file * v;
  sz from = 0, n = 0;
  int k;
  if (!d->gaps.n && !d->mux && !d->npatch) return d->raw;
  v = bf_splice(d->raw);
  if (d->npatch) {
    image = xmalloc(DX_PAGE);  page = xmalloc(DX_PAGE);
    bf_splice_more(v, d->strip);
  }
  for (k = k0; k < k1; k++) {
    const ogg_dxpage * q = d->pg + d->order[k];
    sz at = q->off, len = q->len;
    if (q->pre || q->suf) {
      at = d->raw->len + d->strip->len;
      len = dx_strip(d->raw, q, image, page);
      bf_write(d->strip, d->strip->len, page, len);
    }
    if (n && from + n == at) n += len;
    else { bf_splice_add(v, from, n);  from = at;  n = len; }
  }
  bf_splice_add(v, from, n);
  xfree(image);  xfree(page);
  return v;
}

/*  The most streams open at once when pages are taken in file order: the
    decoder keeps a read buffer for each.  */
static int dx_active(const ogg_demux * d) {
  int * left = xcalloc((sz) d->nstream, sizeof *left), * seen,
      i, open = 0, most = 0;
  seen = xcalloc((sz) d->nstream, sizeof *seen);
  Fi(d->nkept, left[d->pg[d->order[i]].stream]++);
  Fi(d->npg,
    int s = d->pg[i].stream;
    if (s < 0) continue;
    if (!seen[s]++ && ++open > most) most = open;
    if (seen[s] == left[s]) open--);
  xfree(left);  xfree(seen);
  return most;
}

int ogg_demux_open(ogg_demux * d, blr_file * raw, int codecs, int lead) {
  u8 * image = xmalloc(DX_PAGE), * blk = NULL;
  dx_stream * st = NULL;
  int live[DX_LIVE], cs[OGG_NSEC], k0[OGG_NSEC], k1[OGG_NSEC], * id = NULL;
  int nlive = 0, nst = 0, foreign = 0, nc = 0, i, j, k;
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
      if (h & codecs && nlive < DX_LIVE) {
        st = xgrow(st, &scap, (sz) nst + 1, sizeof *st, 8);
        st[nst].serial = p.serial;  st[nst].first = st[nst].last = -1;
        st[nst].codec = h;
        live[nlive++] = s = nst++;
      } else foreign = 1;
    } else if (j < nlive) s = live[j];
    else if (p.type & 2) foreign = 1;
    else if (nlive == 1 && st[live[0]].codec == OGG_VORBIS && !foreign)
      s = live[0];
    if (s >= 0) {
      q->stream = s;
      if (st[s].last >= 0) d->pg[st[s].last].next = d->npg;
      else st[s].first = d->npg;
      st[s].last = d->npg;
      if (p.type & 4 && st[s].codec == OGG_VORBIS)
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
    if (!dx_whole(d, st + i))
      for (j = st[i].first; j >= 0; j = d->pg[j].next) dx_drop(d, j);
    else id[i] = 0);
  cs[nc++] = lead;
  for (k = 1; k <= codecs; k <<= 1)
    if (k & codecs && k != lead && nc < OGG_NSEC) cs[nc++] = k;
  d->order = xmalloc((sz) (d->npg ? d->npg : 1) * sizeof *d->order);
  Fk(nc,
    ogg_sec * q = d->sec + d->nsec;
    q->codec = cs[k];  q->first = d->nstream;  q->n = 0;
    k0[d->nsec] = d->nkept;
    Fi(nst,
      if (id[i] < 0 || st[i].codec != cs[k]) continue;
      id[i] = d->nstream++;  q->n++;
      for (j = st[i].first; j >= 0; j = d->pg[j].next)
        if (d->pg[j].stream >= 0) {
          d->pg[j].stream = id[i];  d->order[d->nkept++] = j;
          if (d->pg[j].pre || d->pg[j].suf) d->npatch++;
        });
    if (q->n) { k1[d->nsec++] = d->nkept;  d->codecs |= cs[k]; });
  d->mux = d->nsec > 1;
  Fk(d->nkept, if (k && d->order[k] < d->order[k - 1]) d->mux = 1);
  xfree(id);  xfree(st);
  if (d->mux) {
    d->active = dx_active(d);
    if (d->active > DX_LIVE)
      FATAL_CODE(BLR_EXIT_INTERNAL, "internal: %d Ogg streams open at once",
                 d->active);
  }

  Fi(d->npg,
    const ogg_dxpage * q = d->pg + i;
    if (q->off > end) gap_add(&d->gaps, clean, end, q->off - end);
    if (q->stream >= 0) clean += q->len;
    else gap_add(&d->gaps, clean, q->off, q->len);
    end = q->off + q->len);
  if (raw->len > end) gap_add(&d->gaps, clean, end, raw->len - end);
  if (!d->nkept || d->sec[0].codec != lead) return 1;
  if (d->npatch) d->strip = bf_heap();
  Fi(d->nsec, d->sec[i].view = dx_view(d, k0[i], k1[i]));
  return 0;
}

int ogg_demux_ext(const ogg_demux * d) { return d->mux || d->npatch; }

void ogg_demux_close(ogg_demux * d) {
  int i;
  Fi(d->nsec,
    if (d->sec[i].view && d->sec[i].view != d->raw) bf_close(d->sec[i].view));
  bf_close(d->strip);
  ogg_gaps_free(&d->gaps);
  xfree(d->pg);  xfree(d->order);
  memset(d, 0, sizeof *d);
}

#define DX_CTX OGG_DXCTX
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
    gap_num_enc(&e, (sz) d->nsec - 1);
    for (k = 1; k < d->nsec; k++) {
      const ogg_sec * q = d->sec + k;
      if (!q->narc || q->cfg < 0 || q->cfg > 255)
        FATAL_CODE(BLR_EXIT_INTERNAL, "internal: Ogg section %d is unset", k);
      rc_enc_bits(&e, blr_ilog((u32) q->codec), 4);
      rc_enc_bits(&e, (uint64_t) q->cfg, 8);
      gap_num_enc(&e, (sz) q->n);  gap_num_enc(&e, q->narc);
    }
    gap_num_enc(&e, (sz) d->active);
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

struct ogg_strip { sz idx, at;  u8 pre, suf, x; };
typedef struct ogg_strip dx_patch;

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

void ogg_ext_none(ogg_ext * x) {
  int i;
  memset(x, 0, sizeof *x);  x->nsec = 1;
  Fi(OGG_NSEC, x->sorder[i] = i);
}

/*  The page order of an interleaved file, a stream for each page.  */
static void dx_order(ogg_ext * x) {
  sz * used = xcalloc(x->ns, sizeof *used), cap = 0, prev = 0, run = 0,
     open = 0, k, s;
  int nbit = x->ns > 2 ? (int) blr_ilog((u32) x->ns - 2) : 0;
  FATAL_UNLESS(x->ns <= 0xFFFFFFFFu, "invalid Ogg stream count");
  rc_probs_init(x->sp, DX_CTX);
  for (k = 0; k < x->npg; k++) {
    if (rc_dec_bit(&x->d, x->sp + dx_ctx(prev, run))) s = prev;
    else if (nbit) {
      s = (sz) rc_dec_bits(&x->d, nbit);
      if (s >= prev) s++;
    } else s = 1 - prev;
    FATAL_UNLESS(!rc_dec_spent(&x->d) && s < x->ns && used[s] < x->cnt[s],
                 "invalid Ogg page order");
    run = s == prev ? run + 1 : 0;  prev = s;
    FATAL_UNLESS(used[s] || open++ < x->active,
                 "the Ogg page order opens more streams than it records");
    if (++used[s] == x->cnt[s]) open--;
    x->ord = xgrow(x->ord, &cap, k + 1, sizeof *x->ord, 1024);
    x->ord[k] = (u32) s;
  }
  xfree(used);
}

static int dx_secof(const ogg_ext * x, sz s) {
  int i;
  for (i = x->nsec - 1; i > 0 && s < (sz) x->sec[i].first; i--);
  return i;
}

/*  When each stream is one run of pages and each section one run of
    streams, the sections can be decoded in the order they come in the file,
    straight to the output: the strips are renumbered to match.  */
static void dx_direct(ogg_ext * x) {
  sz * nat, * out, * base, k, run = 0, at = 0, j, n = 0, p;
  int seen = 0, i, m = 0, so[OGG_NSEC];
  dx_patch * pt;
  for (k = 0; k < x->npg; k++) {
    sz s = x->ord[k], q = k ? x->ord[k - 1] : 0;
    int c = dx_secof(x, s), cq = dx_secof(x, q);
    if (k && s == q) { run++;  continue; }
    if (k && run != x->cnt[q]) return;
    if (!k || c != cq) {
      if (k && q + 1 != (sz) (x->sec[cq].first + x->sec[cq].n)) return;
      if (seen & 1 << c || s != (sz) x->sec[c].first) return;
      seen |= 1 << c;  so[m++] = c;
    } else if (s != q + 1) return;
    run = 1;
  }
  if (run != x->cnt[x->ord[x->npg - 1]] || m != x->nsec) return;
  x->direct = 1;
  Fi(x->nsec, x->sorder[i] = so[i];  if (!so[i]) x->lead = i);
  nat = xmalloc(x->ns * sizeof *nat);  out = xmalloc(x->ns * sizeof *out);
  base = xmalloc(x->ns * sizeof *base);
  for (k = 0; k < x->ns; k++) { base[k] = at;  at += x->cnt[k]; }
  at = 0;
  Fi(x->nsec,
    const ogg_sec * q = x->sec + x->sorder[i];
    for (j = 0; j < (sz) q->n; j++) {
      out[q->first + j] = at;  at += x->cnt[q->first + j];
    });
  for (k = 0, p = 0, at = 0; k < x->ns; k++) {
    nat[k] = p;
    while (p < x->npt && x->pt[p].idx - at < x->cnt[k]) p++;
    at += x->cnt[k];
  }
  pt = xmalloc((x->npt ? x->npt : 1) * sizeof *pt);
  Fi(x->nsec,
    const ogg_sec * q = x->sec + x->sorder[i];
    for (j = 0; j < (sz) q->n; j++) {
      sz st = q->first + j, e = st + 1 < x->ns ? nat[st + 1] : x->npt;
      for (p = nat[st]; p < e; p++) {
        pt[n] = x->pt[p];  pt[n++].idx = out[st] + x->pt[p].idx - base[st];
      }
    });
  xfree(x->pt);  x->pt = pt;
  xfree(nat);  xfree(out);  xfree(base);  xfree(x->ord);  x->ord = NULL;
}

void ogg_ext_load(ogg_ext * x, blr_file * f, sz off, sz len, sz size) {
  gap_model m;
  sz most = size / OGG_HDRMIN, nb = 0, bcap = 0, i, j;
  ogg_ext_none(x);
  rc_dec_file(&x->d, f, off, len);  x->live = 1;  gm_init(&m);
  x->flags = (int) rc_dec_bits(&x->d, 2);
  FATAL_UNLESS(x->flags, "an empty Ogg extension");
  if (x->flags & DX_PATCH) {
    x->npt = gap_num_dec(&x->d);
    FATAL_UNLESS(x->npt && x->npt <= most, "invalid Ogg strip table");
    x->pt = xmalloc(x->npt * sizeof *x->pt);
    Fi(x->npt,
      sz dl = gap_num_dec(&x->d), b;
      dx_patch * t = x->pt + i;
      FATAL_UNLESS(dl <= most && (!i || x->pt[i - 1].idx < most - dl),
                   "invalid Ogg strip");
      t->idx = i ? x->pt[i - 1].idx + 1 + dl : dl;
      t->pre = (u8) rc_dec_bits(&x->d, 8);  t->suf = (u8) rc_dec_bits(&x->d, 8);
      t->x = t->pre ? (u8) rc_dec_bits(&x->d, 8) : 0;
      FATAL_UNLESS(!rc_dec_spent(&x->d), "the Ogg strip table ran out");
      FATAL_UNLESS((t->pre || t->suf) && t->x < OGG_MAXSEG &&
                   t->pre + t->suf <= OGG_MAXSEG, "invalid Ogg strip");
      b = dx_grow(t) - t->pre - t->suf;
      x->pb = xgrow(x->pb, &bcap, nb + b + 1, 1, 4096);
      t->at = nb;
      Fj(b, x->pb[nb + j] = (u8) gm_dec(&m, &x->d));
      nb += b;  x->grow += dx_grow(t);
      FATAL_UNLESS(!rc_dec_spent(&x->d) &&
                   nb / GAP_RATIO <= len + RC_SPENT_SLACK,
                   "the Ogg strips claim more bytes than their stream codes"));
  }
  if (x->flags & DX_MUX) {
    sz rest, v;
    x->ns = gap_num_dec(&x->d);
    FATAL_UNLESS(x->ns && x->ns <= most, "invalid Ogg stream count");
    x->cnt = xmalloc(x->ns * sizeof *x->cnt);
    Fi(x->ns,
      x->cnt[i] = gap_num_dec(&x->d);
      FATAL_UNLESS(!rc_dec_spent(&x->d) && x->cnt[i] &&
                   x->cnt[i] <= most - x->npg, "invalid Ogg page count");
      x->npg += x->cnt[i]);
    v = gap_num_dec(&x->d);
    FATAL_UNLESS(!rc_dec_spent(&x->d) && v < OGG_NSEC,
                 "invalid Ogg section count");
    x->nsec = (int) v + 1;  rest = x->ns;
    for (i = 1; i < (sz) x->nsec; i++) {
      ogg_sec * q = x->sec + i;
      int c = (int) rc_dec_bits(&x->d, 4);
      FATAL_UNLESS(c >= 1 && c <= OGG_NCODEC, "invalid Ogg section codec");
      q->codec = 1 << (c - 1);  q->cfg = (int) rc_dec_bits(&x->d, 8);
      v = gap_num_dec(&x->d);  q->narc = gap_num_dec(&x->d);
      FATAL_UNLESS(!rc_dec_spent(&x->d) && v && v < rest && q->narc &&
                   q->narc <= most, "invalid Ogg section");
      q->n = (int) v;  rest -= v;
    }
    x->sec[0].n = (int) rest;
    for (i = 1; i < (sz) x->nsec; i++)
      x->sec[i].first = x->sec[i - 1].first + x->sec[i - 1].n;
    x->active = gap_num_dec(&x->d);
    FATAL_UNLESS(!rc_dec_spent(&x->d) && x->active &&
                 x->active <= MIN(x->ns, (sz) DX_LIVE),
                 "invalid Ogg stream overlap");
    FATAL_UNLESS(!x->npt || x->pt[x->npt - 1].idx < x->npg,
                 "Ogg strips name pages past the last");
    dx_order(x);
    dx_direct(x);
  }
}

void ogg_ext_free(ogg_ext * x) {
  if (x->live) rc_dec_free(&x->d);
  if (x->stage) bf_close(x->dst);
  xfree(x->pt);  xfree(x->pb);  xfree(x->cnt);  xfree(x->ord);
  ogg_ext_none(x);
}

blr_file * ogg_ext_place(ogg_ext * x, blr_file * out, const char * path,
                         sz size, blr_file * gaps, sz goff, sz glen) {
  x->size = size;  x->path = path;
  x->gsrc = gaps;  x->goff = goff;  x->glen = glen;
  bf_cap(out, size);
  x->stage = (x->flags & DX_MUX && !x->direct) ||
             (bf_inorder(out) && (gaps || x->flags & DX_PATCH));
  if (!x->stage) return x->dst = out;
  x->dst = bf_scratch(path);
  bf_cap(x->dst, size);
  return x->dst;
}

static sz dx_pagelen(blr_file * f, sz at, sz end, u8 * hdr) {
  sz nseg, body = 0, i;
  FATAL_UNLESS(at <= end && end - at >= OGG_HDRMIN,
               "a coded Ogg page is cut short");
  bf_read(f, at, hdr, OGG_HDRMIN);
  nseg = hdr[26];
  FATAL_UNLESS(!memcmp(hdr, "OggS", 4) && end - at - OGG_HDRMIN >= nseg,
               "a coded Ogg page is cut short");
  bf_read(f, at + OGG_HDRMIN, hdr + OGG_HDRMIN, nseg);
  Fi(nseg, body += hdr[OGG_HDRMIN + i]);
  FATAL_UNLESS(end - at - OGG_HDRMIN - nseg >= body,
               "a coded Ogg page is cut short");
  return OGG_HDRMIN + nseg + body;
}

/*  Cut files without interleaving: grow the stripped pages in place, from
    the last, keeping only their offsets.  */
static void dx_patch_all(const ogg_ext * x, blr_file * out) {
  u8 * c = xmalloc(DX_PAGE), * o = xmalloc(DX_PAGE),
     hdr[OGG_HDRMIN + OGG_MAXSEG];
  sz * po = xmalloc(2 * x->npt * sizeof *po), at = 0, npg = 0, k = 0, end,
     shift = x->grow;
  while (at < out->len) {
    sz n = dx_pagelen(out, at, out->len, hdr);
    if (k < x->npt && x->pt[k].idx == npg) {
      po[2 * k] = at;  po[2 * k + 1] = at + n;  k++;
    }
    at += n;  npg++;
  }
  FATAL_UNLESS(k == x->npt, "Ogg strips name pages past the last");
  end = out->len;
  bf_resize(out, out->len + x->grow);
  while (k-- > 0) {
    const dx_patch * t = x->pt + k;
    sz s = po[2 * k], e = po[2 * k + 1], n;
    bf_move(out, e + shift, e, end - e);
    end = s;  shift -= dx_grow(t);
    bf_read(out, s, c, e - s);
    n = dx_unstrip(t, x->pb, c, o);
    bf_write(out, s + shift, o, n);
  }
  xfree(c);  xfree(o);  xfree(po);
}

/*  Pages for an output written in order. The coders wrote to a scratch
    file: for interleaved files each stream's pages in a run, taken in file
    order through one read buffer for each open stream. The codec states are
    freed before this runs. The encoder held an ogg_dxpage for every page
    while it coded; the buffers here stay below that, DX_BUDGET and a
    quarter of what the operation's memory cap leaves. Strips are restored
    as pages pass and the gaps, spooled to a scratch file of their own, are
    put between them.  */
#define DX_BUDGET ((sz) 4 << 20)
#define DX_RMIN   ((sz) 4096)
#define DX_OUT    ((sz) 256 << 10)

typedef struct {
  blr_file * out, * gf;
  const ogg_gap * g;
  sz ng, gi, clean, wat, wn, size;
  u8 * w;
} dx_emit;

static void em_raw(dx_emit * e, const u8 * p, sz n) {
  FATAL_UNLESS(n <= e->size - e->wat - e->wn,
               "the Ogg pages outgrow the length the archive records");
  while (n) {
    sz k = MIN(n, DX_OUT - e->wn);
    memcpy(e->w + e->wn, p, k);  e->wn += k;  p += k;  n -= k;
    if (e->wn == DX_OUT) {
      bf_write(e->out, e->wat, e->w, e->wn);  e->wat += e->wn;  e->wn = 0;
    }
  }
}

static void em_gaps(dx_emit * e) {
  while (e->gi < e->ng && e->g[e->gi].at == e->clean) {
    const ogg_gap * g = e->g + e->gi++;
    sz j, k;
    FATAL_UNLESS(g->len <= e->size - e->wat - e->wn,
                 "the Ogg gaps outgrow the length the archive records");
    for (j = 0; j < g->len; j += k) {
      if (e->wn == DX_OUT) {
        bf_write(e->out, e->wat, e->w, e->wn);  e->wat += e->wn;  e->wn = 0;
      }
      k = MIN(g->len - j, DX_OUT - e->wn);
      bf_read(e->gf, g->src + j, e->w + e->wn, k);  e->wn += k;
    }
  }
}

static void em_page(dx_emit * e, const u8 * p, sz n) {
  while (n) {
    sz k = n;
    em_gaps(e);
    if (e->gi < e->ng) k = MIN(n, e->g[e->gi].at - e->clean);
    em_raw(e, p, k);  e->clean += k;  p += k;  n -= k;
  }
}

typedef struct { sz end, cur, used, idx, pt, at, len, cap;  u8 * b; } dx_lane;

static void dx_take(blr_file * f, dx_lane * l, u8 * dst, sz n) {
  while (n) {
    sz take;
    if (l->cur < l->at || l->cur - l->at >= l->len) {
      l->at = l->cur;  l->len = MIN(l->cap, l->end - l->cur);
      FATAL_UNLESS(l->len, "a coded Ogg page is cut short");
      bf_read(f, l->at, l->b, l->len);
    }
    take = MIN(n, l->len - (l->cur - l->at));
    memcpy(dst, l->b + (l->cur - l->at), take);
    dst += take;  n -= take;  l->cur += take;
  }
}

static sz dx_next(blr_file * f, dx_lane * l, u8 * c) {
  sz nseg, body = 0, i;
  dx_take(f, l, c, OGG_HDRMIN);
  nseg = c[26];
  dx_take(f, l, c + OGG_HDRMIN, nseg);
  Fi(nseg, body += c[OGG_HDRMIN + i]);
  dx_take(f, l, c + OGG_HDRMIN + nseg, body);
  return OGG_HDRMIN + nseg + body;
}

static sz dx_lanesize(const ogg_ext * x, sz active) {
  blr_op * op = blr_op_cur();
  sz lane = MIN(DX_BUDGET, MAX(x->npg, (sz) 1) * sizeof(ogg_dxpage));
  if (op->cap) lane = MIN(lane, op->cap > op->used ? (op->cap - op->used) / 4
                                                   : 0);
  return CLAMP(lane / active, DX_RMIN, BLR_IO_CHUNK);
}

/*  Interleaved: decode the order and take each page from its stream.  */
static void dx_reorder(ogg_ext * x, blr_file * v, dx_emit * e, u8 * c,
                       u8 * o) {
  dx_lane * ln = xcalloc(x->ns, sizeof *ln);
  u8 hdr[OGG_HDRMIN + OGG_MAXSEG];
  sz at = 0, idx = 0, p = 0, lane, i, k, s;
  Fi(x->ns,
    dx_lane * l = ln + i;
    l->cur = at;  l->idx = idx;
    while (p < x->npt && x->pt[p].idx < idx) p++;
    l->pt = p;
    Fk(x->cnt[i], at += dx_pagelen(v, at, v->len, hdr));
    l->end = at;  idx += x->cnt[i]);
  FATAL_UNLESS(at == v->len,
               "the Ogg coders wrote %lu bytes past the pages they count",
               (unsigned long) (v->len - at));
  lane = dx_lanesize(x, x->active);
  Fk(x->npg,
    dx_lane * l;
    const u8 * src = c;
    sz n;
    s = x->ord[k];
    l = ln + s;
    if (!l->used) {
      l->cap = MIN(lane, l->end - l->cur);  l->b = xmalloc(l->cap);
    }
    n = dx_next(v, l, c);
    if (l->pt < x->npt && x->pt[l->pt].idx == l->idx + l->used)
      n = dx_unstrip(x->pt + l->pt++, x->pb, c, o), src = o;
    em_page(e, src, n);
    if (++l->used == x->cnt[s]) { xfree(l->b);  l->b = NULL; });
  Fi(x->ns, xfree(ln[i].b));
  xfree(ln);
}

/*  In file order already: pages pass through, stripped ones restored.  */
static void dx_inorder(const ogg_ext * x, blr_file * v, dx_emit * e, u8 * c,
                       u8 * o) {
  dx_lane l;
  sz p = 0;
  memset(&l, 0, sizeof l);
  l.end = v->len;  l.cap = MIN(dx_lanesize(x, 1), MAX(v->len, (sz) 1));
  l.b = xmalloc(l.cap);
  if (!x->npt)
    for (l.cur = 0; l.cur < l.end; ) {
      sz n = MIN(l.cap, l.end - l.cur);
      bf_read(v, l.cur, l.b, n);  em_page(e, l.b, n);  l.cur += n;
    }
  else
    for (; l.cur < l.end; l.used++) {
      sz n = dx_next(v, &l, c);
      const u8 * src = c;
      if (p < x->npt && x->pt[p].idx == l.used)
        n = dx_unstrip(x->pt + p++, x->pb, c, o), src = o;
      em_page(e, src, n);
    }
  FATAL_UNLESS(p == x->npt, "Ogg strips name pages past the last");
  xfree(l.b);
}

static void dx_emit_all(ogg_ext * x, blr_file * out) {
  dx_emit e;
  ogg_gaps gs;
  u8 * c = xmalloc(DX_PAGE), * o = xmalloc(DX_PAGE);
  blr_file * v = x->dst;
  memset(&e, 0, sizeof e);  memset(&gs, 0, sizeof gs);
  FATAL_UNLESS(v->len <= SIZE_MAX - x->grow, "invalid Ogg strips");
  if (x->gsrc)
    e.gf = ogg_gaps_spool(&gs, x->gsrc, x->goff, x->glen, v->len + x->grow,
                          x->path);
  e.out = out;  e.g = gs.g;  e.ng = gs.n;  e.size = x->size;
  e.w = xmalloc(DX_OUT);
  if (x->flags & DX_MUX && !x->direct) dx_reorder(x, v, &e, c, o);
  else dx_inorder(x, v, &e, c, o);
  em_gaps(&e);
  FATAL_UNLESS(e.gi == e.ng, "invalid Ogg gap");
  bf_write(out, e.wat, e.w, e.wn);
  xfree(e.w);  xfree(c);  xfree(o);  xfree(gs.g);
  bf_close(e.gf);
}

void ogg_ext_finish(ogg_ext * x, blr_file * out) {
  if (!x->stage) {
    if (x->flags & DX_PATCH) dx_patch_all(x, out);
    if (x->gsrc) ogg_gaps_dec(out, x->gsrc, x->goff, x->glen);
    return;
  }
  dx_emit_all(x, out);
  bf_close(x->dst);  x->dst = NULL;  x->stage = 0;
}

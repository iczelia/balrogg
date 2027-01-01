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

static void pvq_choice(void) {
  int i, own = 1;
  if (!pvq_free) return;
  Fi(PVQ_MIXMAX, own &= pvq_opt[i] == pvq_dflt[i]);
  om_bit(K_CHOICE, 0x2000, &own);
  if (!own)
    Fi(PVQ_MIXMAX,
      int v = pvq_opt[i];
      ctx_code(ctx_find(K_CHOICE | (okey) (i + 1), prior_uniform(PO_N, 256)),
               24, 8192, &v);
      pvq_opt[i] = (u8) v);
  pvq_ext = 0;
  Fi(PVQ_MIXMAX, pvq_ext |= pvq_opt[i] == PO_MIXX);
  if (om_stat) pvq_ext = pvq_xok;
  if (pvq_ext) px_reset();
}

#define OM_RETRY (-1)

static int pack_pass(blr_file * input, const char * in, const char * out,
                     ogg_demux * dx, archive * a, blr_file ** output,
                     const ogg_cfgs * mix, int rep) {
  ostream s;
  rc_enc e, er;
  rep_ctx * rp = NULL;
  oc_state cs, * cx = xcalloc(256, sizeof *cx);
  OpusDecoder ** dec = NULL;
  u8 * packet = xmalloc(OPUS_MAXPKT), * msb = xmalloc(2 * OPUS_MAXPKT);
  sz off = 0;
  int i, err = 0, rc = BLR_EXIT_REFUSED, more, ndec = 0;
  u32 u;
  memset(&e, 0, sizeof e);
  if (parse_stream(input, &off, &s)) goto done;
  blr_progress_begin(in, om_stat ? "tuning" : "encoding", input->len);
  om_init();
  if (om_stat) {
    rc_enc_init(&e);  st_lginit();
    memset(st_cost, 0, sizeof st_cost);  memset(st_n, 0, sizeof st_n);
  } else {
    *output = bf_open(out, 1);  arc_begin(a, *output);
    rc_enc_file(&e, arc_newstream(a));
    if (oz_on) zr_start(arc_newstream(a), 0, 0);
  }
  if (rep) {
    if (om_stat) rc_enc_init(&er);
    else rc_enc_file(&er, arc_newstream(a));
    rp = rep_new(&er, NULL);
  }
  om_mode = OM_ENC;  E = &e;  D = NULL;
  memset(&cs, 0, sizeof cs);
  pvq_choice();
  for (;;) {
    if (s.npk > 1L << 24 || s.npg > 1L << 24) {
      blr_say("%s: %d packets on %d pages, limit %ld", in, s.npk, s.npg,
              1L << 24);
      goto done;
    }
    more = 1;  om_bit(K_LINK, 0x8000, &more);
    om_reset();
    u = (u32) s.npk;  oc_count(K_COUNT, &u);
    u = (u32) s.npg;  oc_count(K_COUNT | 0x100, &u);
    u = s.serial;  oc_u32(&u);
    Fi(s.npg, oc_page(&cs, s.pg + i));
    { int n = s.pk[0].len;
      packet_read(input, s.pk, packet);  oc_blob(packet, &n); }
    { cmt_io c;
      tag_reader r;
      u = (u32) s.pk[1].len;  oc_count(K_COUNT | 0x200, &u);
      tag_open(&r, input, s.pk + 1);
      { u8 vb[16];  u32 vn = 0;
        gap_cls = GAP_OTHER;
        if (r.len >= 12) {
          tag_read(&r, 8, vb, 4);
          vn = (u32) MIN((sz) rd32le(vb), MIN(r.len - 12, sizeof vb));
          tag_read(&r, 12, vb, vn);
          gap_cls = gap_class(vb, vn);
        }
        om_int(K_GAPCLS, GAP_NCLS, &gap_cls); }
      c.enc = 1;  c.input = &r;  c.read = tag_read;
      c.coder = NULL;  c.bit = comment_bit;  c.output = NULL;  c.write = NULL;
      cmt_code(&c, u, om_feat & OF_TAGS ? CMT_OPUS | CMT_ODICT : CMT_OPUS);
      xfree(r.ext);
    }
    dec = decs_open(&s, in);  ndec = s.nstreams;
    if (!dec) goto done;
    for (i = 2; i < s.npk; i++) {
      int at = 0, k, len = s.pk[i].len;
      packet_read(input, s.pk + i, packet);
      if ((om_top && rp_code(om_top, packet, &len, s.nstreams, &cs)) ||
          (rp && rep_enc(rp, packet, (sz) len))) {
        blr_progress_update(s.pk[i].off + (sz) s.pk[i].len);
        continue;
      }
      Fk(s.nstreams,
        unsigned char toc;
        const unsigned char * frames[48];
        opus_int16 sizes[48];
        u8 * sub = packet + at;
        int poff = 0, nf, j, sum = 0, L = len - at, used = L;
        if (k < s.nstreams - 1) {
          used = ms_split(packet + at, len - at, msb, &L, msb + OPUS_MAXPKT);
          if (used < 0) {
            blr_say("%s: packet %d stream %d is not self-delimited", in, i,
                    k);
            goto done;
          }
          sub = msb;
        }
        nf = opus_packet_parse(sub, L, &toc, frames, sizes, &poff);
        if (nf < 0) {
          blr_say("%s: packet %d parse failed (%d)", in, i, nf);
          goto done;
        }
        if (poff < 1 || poff > L) {
          blr_say("%s: packet %d header is %d bytes, limit %d",
                  in, i, poff, L);
          goto done;
        }
        Fj(nf, sum += sizes[j]);
        oc_packet_hdr(k ? cx + k : &cs, &poff, sub, &L);
        oc_packet_trailer(L - poff - sum, sub + poff + sum);
        oe_begin();  orec_mode = OREC_ANALYZE;
        err = opus_decode(dec[k], sub, L);
        oe_end();  orec_mode = OREC_OFF;
        if (err < 0) {
          blr_say("%s: packet %d decode failed (%d)", in, i, err);
          goto done;
        }
        if (orec_lost) { rc = OM_RETRY;  goto done; }
        at += used);
      if (om_top) rp_push(om_top, packet, len);
      if (om_stat && e.len > 1UL << 16) e.len = 1;
      if (om_stat && rp && er.len > 1UL << 16) er.len = 1;
      blr_progress_update(s.pk[i].off + (sz) s.pk[i].len);
    }
    decs_close(dec, ndec);  dec = NULL;
    if (off >= input->len) break;
    st_free(&s);
    if (parse_stream(input, &off, &s)) goto done;
  }
  more = 0;  om_bit(K_LINK, 0x8000, &more);
  if (!om_stat) {
    rc_enc_finish(&e);
    if (oz_on) zr_finish();
    if (rp) rc_enc_finish(&er);
    Fi(dx->nsec - 1, ogg_sec_enc(dx, i + 1, a, mix, in));
    if (dx->gaps.n) ogg_gaps_enc(&dx->gaps, dx->raw, arc_newstream(a));
    if (a->ext) ogg_demux_enc(dx, arc_newstream(a));
    arc_finish(a);
  }
  rc = BLR_EXIT_OK;
done:
  if (rc) blr_progress_cancel();
  decs_close(dec, ndec);
  rc_enc_free(&e);  xfree(packet);  xfree(msb);  xfree(cx);  st_free(&s);
  if (rp) { rc_enc_free(&er);  rep_free(rp); }
  if (!om_stat || rc) om_free();
  if (!rc) blr_progress_end();
  return rc;
}

static void om_coders(const ocfg * c) {
  if (c->acm == OA_ACM) {
    om_acm = opa_new(om_opaf(c->feat));  opa_bind(om_acm, om_acm_bit, NULL);
  }
  if (c->acm >= OA_TOP) om_top = tx_new(c->acm - OA_TOP);
}

static void om_drop(void) {
  opa_free(om_acm);  om_acm = NULL;
  tx_free(om_top);  om_top = NULL;
}

static void om_close(blr_file * raw, ogg_demux * dx) {
  ogg_demux_close(dx);  bf_close(raw);
}

static int om_open(ogg_demux * dx, blr_file * raw, const char * in, int mix) {
  if (!ogg_demux_open(dx, raw, OGG_OPUS | (mix ? OGG_VORBIS | OGG_SPEEX : 0),
                       OGG_OPUS))
    return 0;
  blr_say("%s: no complete Opus stream", in);
  return 1;
}

int opus_classify(const char * in) {
  blr_file * raw;
  ostream s;
  ogg_demux dx;
  sz off = 0;
  int k = -1;
  memset(&s, 0, sizeof s);
  opus_enter();
  raw = bf_open(in, 0);
  if (!om_open(&dx, raw, in, 0) && !parse_stream(dx.sec[0].view, &off, &s))
    k = st_class(dx.sec[0].view, &s);
  st_free(&s);  om_close(raw, &dx);
  return k;
}

int opus_pack_mix(const char * in, const char * out, const int * cfg,
                  const ogg_cfgs * mix) {
  blr_file * raw, * input, * output = NULL;
  archive a;
  ostream s;
  ogg_demux dx;
  sz off = 0;
  const ocfg * cf;
  int rc = BLR_EXIT_OK, act = RA_OWN, i, id, rep;
  opus_enter();
  raw = bf_open(in, 0);
  om_length(raw->len);
  memset(&s, 0, sizeof s);
  if (om_open(&dx, raw, in, mix != NULL) ||
      parse_stream(dx.sec[0].view, &off, &s)) {
    st_free(&s);  om_close(raw, &dx);
    return BLR_EXIT_REFUSED;
  }
  input = dx.sec[0].view;
  id = cfg[st_class(input, &s)];  cf = om_cfg(id);
  FATAL_UNLESS(cf != NULL, "opus: no configuration %d", id);
  if (cf->act) act = cf->act >> 2 * st_rate(&s) & 3;
  rep = cf->acm < OA_TOP && rep_worth(input, 2, NULL);
  st_free(&s);
  orec_log = bf_special(out);  orec_lost = 0;
  for (;;) {
    om_level(cf);
    if (act == RA_RULE)
      Fi(PVQ_MIXMAX, pvq_opt[i] = (u8) (i >= cf->hi ? PO_BLEND
                                        : cf->ext ? PO_MIXX : PO_MIX));
    arc_init(&a, 1, id - OM_CFG0);
    a.gaps = dx.gaps.n != 0;  a.ext = (u8) ogg_demux_ext(&dx);
    a.size = raw->len;
    om_coders(cf);
    if (act == RA_COST) {
      om_stat = 1;
      rc = pack_pass(input, in, out, &dx, &a, &output, mix, rep);
      om_stat = 0;
      if (!rc) pvq_pick(cf->lam);
    }
    if (!rc) rc = pack_pass(input, in, out, &dx, &a, &output, mix, rep);
    if (rc != OM_RETRY) break;
    arc_free(&a);  bf_close(output);  output = NULL;  om_drop();
    orec_log = 1;  orec_lost = 0;  rc = BLR_EXIT_OK;
  }
  orec_log = 0;
  arc_free(&a);  bf_close(output);  om_close(raw, &dx);  om_drop();
  return rc;
}

int opus_pack(const char * in, const char * out, int n) {
  int cfg[OC_N], i;
  Fi(OC_N, cfg[i] = n);
  return opus_pack_mix(in, out, cfg, NULL);
}

int opus_unpack(const char * in, const char * out) {
  ostream s;
  rc_dec d, dr;
  rep_ctx * rp = NULL;
  oc_state cs;
  archive a;
  OpusDecoder ** dec = NULL;
  oc_state * cx;
  u8 * packet, * msb;
  blr_file * input, * output = NULL;
  page_writer w;
  const ocfg * cf;
  ogg_ext x;
  int i, err = 0, rc = BLR_EXIT_REFUSED, links = 0, more, ndec = 0, gap, ext;
  u32 u = 0;
  sz own = 0;
  opus_enter();
  cx = xcalloc(256, sizeof *cx);
  packet = xmalloc(2 * OPUS_MAXPKT);  msb = xmalloc(OPUS_MAXPKT);
  input = bf_open(in, 0);
  memset(&w, 0, sizeof w);  memset(&d, 0, sizeof d);
  memset(&s, 0, sizeof s);  ogg_ext_none(&x);
  arc_read(&a, input);
  gap = a.gaps;  ext = a.ext;
  if (a.opus && a.n >= (sz) 1 + (sz) (gap + ext)) {
    if (ext)
      ogg_ext_load(&x, a.s[a.n - 1].file, a.s[a.n - 1].off, a.s[a.n - 1].len,
                   (sz) a.size);
    own = a.n - (sz) (gap + ext) - ogg_sec_arcs(&x, a.n - (sz) (gap + ext) - 1);
  }
  cf = om_cfg(OM_CFG0 + a.cfg);
  if (!a.opus || own < 1 || own > 3 ||
      (cf && own - (sz) (cf->oz != 0) - 1 > 1)) {
    blr_say("%s: invalid Opus archive (%lu streams)", in, (unsigned long) a.n);
    goto done;
  }
  if (!cf) { blr_say("%s: unknown Opus configuration", in);  goto done; }
  rc_dec_file(&d, a.s[0].file, a.s[0].off, a.s[0].len);
  om_length((sz) a.size);
  om_level(cf);  om_init();  om_mode = OM_DEC;  E = NULL;  D = &d;
  memset(&cs, 0, sizeof cs);
  pvq_choice();
  if (oz_on) zr_start(a.s[1].file, a.s[1].off, a.s[1].len);
  if (own > (sz) 1 + (sz) oz_on) {
    rc_dec_file(&dr, a.s[own - 1].file, a.s[own - 1].off, a.s[own - 1].len);
    rp = rep_new(NULL, &dr);
  }
  om_coders(cf);
  blr_progress_begin(in, "decoding", a.s[0].len);
  output = bf_open(out, 1);
  w.output = ogg_ext_place(&x, output, out, (sz) a.size,
                           gap ? a.s[a.n - 1 - ext].file : NULL,
                           gap ? a.s[a.n - 1 - ext].off : 0,
                           gap ? a.s[a.n - 1 - ext].len : 0);
  ogg_sec_run(&x, &a, own, 0, x.lead, w.output, in);
  w.page = xmalloc(OGG_MAXPAGE);
  for (;;) {
    FATAL_UNLESS(!rc_dec_spent(&d), "%s: truncated Opus archive", in);
    more = 0;  om_bit(K_LINK, 0x8000, &more);
    if (!more) break;
    om_reset();
    st_free(&s);
    w.stream = &s;  w.pg = w.seg = 0;  w.body = w.partial = 0;

    oc_count(K_COUNT, &u);
    if (u < 2 || u > 1UL << 24) {
      blr_say("%s: invalid packet count %lu", in, (unsigned long) u);
      goto done;
    }
    s.npk = (int) u;
    oc_count(K_COUNT | 0x100, &u);
    if (u < 1 || u > 1UL << 24) {
      blr_say("%s: invalid page count %lu", in, (unsigned long) u);
      goto done;
    }
    s.npg = (int) u;
    oc_u32(&u);  s.serial = u;

    Fi(s.npg,
      FATAL_UNLESS(!rc_dec_spent(&d), "%s: truncated Opus archive", in);
      s.pg = xgrow(s.pg, &s.pgcap, (sz) i + 1, sizeof *s.pg, 1024);
      memset(s.pg + i, 0, sizeof *s.pg);
      oc_page(&cs, s.pg + i));
    { int n = 0;
      oc_blob(packet, &n);
      if (n < 19 || memcmp(packet, "OpusHead", 8)) {
        blr_say("%s: missing OpusHead", in);  goto done;
      }
      if (head_streams(packet, n, &s)) {
        blr_say("%s: invalid Opus channel mapping", in);  goto done;
      }
      page_packet(&w, packet, (sz) n);
    }
    { cmt_io c;
      oc_count(K_COUNT | 0x200, &u);
      FATAL_UNLESS(u <= CMT_MAXLEN, "opus: comments exceed 120 MiB");
      c.enc = 0;  c.input = NULL;  c.read = NULL;
      c.coder = NULL;  c.bit = comment_bit;
      c.output = &w;  c.write = page_bytes;
      gap_cls = 0;  om_int(K_GAPCLS, GAP_NCLS, &gap_cls);
      FATAL_UNLESS(gap_cls < GAP_NCLS, "opus: invalid encoder class");
      cmt_code(&c, u, om_feat & OF_TAGS ? CMT_OPUS | CMT_ODICT : CMT_OPUS);
      page_endpacket(&w);
    }
    dec = decs_open(&s, in);  ndec = s.nstreams;
    if (!dec) goto done;
    for (i = 2; i < s.npk; i++) {
      int at = 0, k;
      sz n;
      FATAL_UNLESS(!rc_dec_spent(&d), "%s: truncated Opus archive", in);
      if (om_top && rp_code(om_top, packet, &at, s.nstreams, &cs)) {
        page_packet(&w, packet, (sz) at);
        blr_progress_update(MIN(d.pos, d.len));
        continue;
      }
      if (rp && rep_dec(rp, packet, OPUS_MAXPKT, &n)) {
        page_packet(&w, packet, n);
        blr_progress_update(MIN(d.pos, d.len));
        continue;
      }
      Fk(s.nstreams,
        unsigned char toc;
        const unsigned char * frames[48];
        opus_int16 sizes[48];
        int nhdr = 0, L = 0, nf, j, sum = 0, poff = 0;
        int last = k == s.nstreams - 1;
        u8 * sub = last ? packet + at : msb;
        oc_packet_hdr(k ? cx + k : &cs, &nhdr, sub, &L);
        if (L < 1 || (!orec_defer && L > OPUS_MAXPKT - at - 2 * !last) ||
            nhdr < 1 || nhdr > L) {
          blr_say("%s: packet %d has header %d and length %d",
                  in, i, nhdr, L);
          goto done;
        }
        memset(sub + nhdr, 0, (sz) (L - nhdr));
        nf = opus_packet_parse(sub, L, &toc, frames, sizes, &poff);
        if (nf < 0 || poff != nhdr) {
          blr_say("%s: packet %d header mismatch "
                  "(parse %d, size %d, expected %d)",
                  in, i, nf, poff, nhdr);
          goto done;
        }
        Fj(nf, sum += sizes[j]);
        oc_packet_trailer(L - nhdr - sum, sub + nhdr + sum);
        oe_begin();  orec_mode = OREC_SYNTH;
        err = opus_decode(dec[k], sub, L);
        oe_end();  orec_mode = OREC_OFF;
        if (err < 0) {
          blr_say("%s: cannot rebuild packet %d (%d)", in, i, err);
          goto done;
        }
        if (orec_defer) L = 1 + orec_paylen;
        FATAL_UNLESS(L <= OPUS_MAXPKT - at - 2 * !last,
                     "opus: invalid packet length");
        at += last ? L : ms_join(sub, L, packet + at));
      if (om_top) rp_push(om_top, packet, at);
      if (rp) rep_put(rp, packet, (sz) at);
      page_packet(&w, packet, (sz) at);
      blr_progress_update(MIN(d.pos, d.len));
    }
    decs_close(dec, ndec);  dec = NULL;
    page_empty(&w);
    FATAL_UNLESS(w.pg == s.npg && !w.seg, "opus: page layout exceeds packets");
    links++;
  }
  if (!links) { blr_say("%s: no Opus stream", in);  goto done; }
  if (!rc_dec_exact(&d) || (oz_on && !zr_whole()) ||
      (rp && !rc_dec_exact(&dr))) {
    blr_say("%s: corrupt Opus archive", in);  goto done;
  }
  om_free();  om_drop();
  ogg_sec_run(&x, &a, own, x.lead + 1, x.nsec, w.output, in);
  ogg_ext_finish(&x, output);
  FATAL_UNLESS(output->len == a.size,
               "%s: %lu bytes decoded, expected %lu", in,
               (unsigned long) output->len, (unsigned long) a.size);
  rc = BLR_EXIT_OK;
done:
  if (rc) blr_progress_cancel();
  decs_close(dec, ndec);
  bf_close(output);  xfree(w.page);
  bf_close(input);  xfree(packet);  xfree(msb);  xfree(cx);  rc_dec_free(&d);
  if (rp) { rc_dec_free(&dr);  rep_free(rp); }
  arc_free(&a);  st_free(&s);  om_free();  ogg_ext_free(&x);  om_drop();
  if (!rc) blr_progress_end();
  return rc;
}

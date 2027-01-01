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

#include "mod/mi.h"
#include "mod/lstm.h"

enum { F_NP0, F_NPS, F_NP, F_STD, F_NX0, F_NX, F_AV };

static const u16 EXT[60] = {
  1712, 1616, 1524, 1440, 1356, 1280, 1208, 1140, 1076, 1016, 960, 906,
  856, 808, 762, 720, 678, 640, 604, 570, 538, 508, 480, 453,
  428, 404, 381, 360, 340, 320, 302, 285, 269, 254, 240, 226,
  214, 202, 190, 180, 170, 160, 151, 143, 135, 127, 120, 113,
  107, 101, 95, 90, 85, 80, 76, 71, 67, 64, 60, 57
};

static const mcfg CFG[] = {
  [1] = { PE_FAST, 0 },  [23] = { PE_CM, 15 },  [25] = { PE_CM, 128 },
};
#define NCFG ((int) ARRAY_LEN(CFG))

static const scfgt SCFG[] = {
  [2] = { SE_FAST, 1 },  [4] = { SE_FAST, 3 },  [6] = { SE_FAST, 5 },
  [7] = { SE_FAST, 6 },  [9] = { SE_FAST, 8 },  [10] = { SE_FAST, 9 },
  [11] = { SE_FAST, 10 },  [12] = { SE_FAST, 11 },
  [31] = { SE_LS, 0x14033a88 },  [33] = { SE_LS, 0x14034318 },
  [34] = { SE_LS, 0x14034320 },  [36] = { SE_LS, 0x89bc320 },
  [37] = { SE_LS, 0x13fc320 },  [38] = { SE_LS, 0x17fc43c },
  [40] = { SE_LS, 0x17fc450 },  [41] = { SE_LS, 0x17fc3d0 },
  [42] = { SE_LS, 0x14023a88 },
};
#define NSCFG ((int) ARRAY_LEN(SCFG))

int mod_sconfig(int scfg) {
  scfg -= MOD_SCFG0;
  return scfg >= 0 && scfg < NSCFG && SCFG[scfg].se != SE_NONE;
}

const scfgt * mod_scfg_get(int scfg) { return &SCFG[scfg - MOD_SCFG0]; }

int mod_config(int cfg) {
  cfg -= MOD_CFG0;
  return cfg >= 0 && cfg < NCFG && CFG[cfg].pe != PE_NONE;
}

static u32 num(mx * m, u32 v, u32 n, int f, acm_h c0, acm_h c1, acm_h c2) {
  acm_dec * d = m->d;
  d->cx[0] = PH2(f, 0);  d->cx[1] = PH3(f, 1, c0);  d->cx[2] = PH3(f, 2, c1);
  d->cx[3] = PH3(f, 3, c2);  d->cx[4] = PH4(f, 4, c0, c1);
  use(m, T_SNUM, 5, PH2(f, c0), f, PH2(f, c1), PH2(f, c2));
  return val(m, v, n, PH2(T_SNUM, f));
}

static void header(mx * m, int ns, u8 * t) {
  acm_dec * d = m->d;
  sz hl = ns == 31 ? MOD_HDR31 : MOD_HDR15, i;
  mlstm s;
  i32 x[ML_NI];
  int pf = -1, seen = 0, j;
  ml_reset(&s);
  Fi(hl,
    int fp, si, f = mod_field(ns, t, i, &fp, &si), sf, tok = 0;
    u32 prev = i ? t[i - 1] : 0, ab, node = 1;
    if (!i || f != pf || (f == MF_NAME && !fp)) seen = 0;
    sf = f >= MF_NAME && f <= MF_LLL && si > 0;
    ab = sf ? t[i - 30] : 0;
    Fj(8,
      x[j] = (i32) ((prev >> (7 - j)) & 1) * 256;
      x[8 + j] = (i32) ((ab >> (7 - j)) & 1) * 256);
    Fj(MF_N, x[16 + j] = j == f ? 256 : 0);
    x[31] = f == MF_NAME || f == MF_TITLE ? (fp * 512 + 21) / 42 : 0;
    x[32] = seen ? 256 : 0;
    x[33] = si >= 0 ? (si * 512 + 30) / 60 : 0;
    ml_step(&s, x);
    use(m, T_HDR, 0, f, 0, f, PH2(f, fp));
    if (!m->dec) tok = t[i];
    Fj(8,
      int bit = (tok >> (7 - j)) & 1;
      d->apm[0] = PH2(f, node);
      bit = acm_bit(m->q, bit, ml_p1(&s, node) * 16 + 8, PH2(T_HDR, node));
      node = node * 2 + (u32) bit);
    t[i] = (u8) node;
    if ((f == MF_NAME || f == MF_TITLE) && !t[i]) seen = 1;
    pf = f);
}

static int frame(mx * m, sz n) {
  u8 * h = m->h, t[MOD_HDR31];
  u32 np = m->L.np, p0;
  acm_dec * d = m->d;
  int ns;
  sz hl;
  d->cx[0] = 0;
  use(m, T_KIND, 1, 0, 0, 0, 0);
  d->apm[0] = 0;
  ns = acm_bit(m->q, m->L.ns == 31, 32768, 1) ? 31 : 15;
  hl = ns == 31 ? MOD_HDR31 : MOD_HDR15;
  memcpy(t, h, hl);
  if (!m->dec) mod_xform(t, ns, 0);
  header(m, ns, t);
  mod_xform(t, ns, 1);
  memcpy(h, t, hl);
  if ((ns == 31 && !mod_tag_ch(h + 1080)) || n < hl) return -1;
  p0 = mod_p0(h, ns);
  if (!num(m, np == p0, 2, F_NP0, 0, 0, 0)) {
    int neg = (int) num(m, np < p0, 2, F_NPS, 0, 0, 0);
    u32 mag = num(m, (neg ? p0 - np : np - p0) - 1, MOD_MAXPAT, F_NP, neg,
                  0, 0) + 1;
    if (neg ? mag > p0 : p0 + mag > MOD_MAXPAT) return -1;
    np = neg ? p0 - mag : p0 + mag;
  } else np = p0;
  mod_layout(&m->L, h, ns, np, n);
  return 0;
}

static int alphabet(mx * m) {
  u8 seen[4096];
  int s, ps = 0, px = 0;
  sz i, na = 0;
  memset(seen, 0, sizeof seen);
  if (!m->dec)
    Fi(m->L.ncell, seen[cell_per(m->in + m->L.pat + 4 * i)] = 1);
  for (s = 0; s < MOD_NSEMI; s++) {
    u32 lo = mod_semi_lo(s), hi = mod_semi_hi(s), sd = m->std[s], v, c = 0,
        at = lo, j;
    int hs = 0;
    if (sd) hs = (int) num(m, seen[sd], 2, F_STD, (acm_h) s, ps, px);
    if (!m->dec) Fi(hi - lo + 1, c += seen[lo + i] && lo + i != sd);
    if (num(m, c > 0, 2, F_NX0, (acm_h) s, hs, px)) {
      c = 1 + num(m, c - 1, hi - lo + 1, F_NX, (acm_h) s, hs, 0);
      for (j = 0; j < c; j++) {
        if (at > hi) return -1;
        v = at;
        if (!m->dec) while (!seen[v] || v == sd) v++;
        v = at + num(m, v - at, hi - at + 1, F_AV, (acm_h) s, j, 0);
        if (v > hi || v == sd) return -1;
        seen[v] = 1;
        at = v + 1;
      }
    } else c = 0;
    if (hs) seen[sd] = 1;
    m->aoff[s] = (u16) na;
    for (v = lo; v <= hi; v++) if (seen[v]) m->aper[na++] = (u16) v;
    ps = hs;  px = c > 0;
  }
  m->aoff[MOD_NSEMI] = (u16) na;
  return 0;
}

static void bytes(mx * m, u8 * b, const u8 * src, sz len, int id) {
  acm_dec * d = m->d;
  sz j;
  Fj(len,
    u32 p1, p2, p3;
    if (m->dec && !(j & 4095) && rc_dec_spent(&m->r)) return;
    p1 = j ? b[j - 1] : 256;  p2 = j > 1 ? b[j - 2] : 256;
    p3 = j > 2 ? b[j - 3] : 256;
    d->cx[0] = PH2(1, id);
    d->cx[1] = PH3(2, id, p1);
    d->cx[2] = PH3(3, p1, p2);
    d->cx[3] = PH4(4, p1, p2, p3);
    d->cx[4] = PH3(5, id, MIN(j, 32));
    use(m, T_TAIL, 5, PH2(id, j < 16), p1 >> 4, p1, PH2(id, MIN(j, 32)));
    b[j] = (u8) val(m, m->dec ? 0 : src[j], 256, T_TAIL));
}

void mt_init(mtrk * t, sz ncell, sz rowc) {
  sz i;
  t->rowc = rowc;
  t->mb = CLAMP((int) blr_ilog((u32) ncell) + 1, 8, 22);
  t->mp = xmalloc(rowc * sizeof *t->mp);
  t->mt = xcalloc((sz) 1 << t->mb, sizeof *t->mt);
  t->ml = xcalloc(rowc, sizeof *t->ml);
  Fi(rowc, t->mp[i] = NOC);
}

void mt_free(mtrk * t) { xfree(t->mp);  xfree(t->mt);  xfree(t->ml); }

void mt_next(mtrk * t, const mx * m, int c, sz i, sz pr) {
  const sz rowc = t->rowc;
  if (pr != NOC && ckey(m, pr) == ckey(m, i)) t->ml[c]++;
  else t->ml[c] = 0;
  if (pr != NOC && t->ml[c]) t->mp[c] = pr + rowc;
  else if (i >= rowc) {
    u32 j = t->mt[chash(ckey(m, i - rowc), ckey(m, i), t->mb)];
    t->mp[c] = j ? j - 1 : NOC;
  } else t->mp[c] = NOC;
  if (i >= rowc)
    t->mt[chash(ckey(m, i - rowc), ckey(m, i), t->mb)] = (u32) (i + rowc + 1);
}

void rt_init(rtrk * t, sz ncell, sz rowc) {
  t->rowc = rowc;  t->rp = NOC;  t->rml = 0;  t->rok = 1;
  t->mb = CLAMP((int) blr_ilog((u32) ncell) + 1, 8, 22);
  t->rt = xcalloc((sz) 1 << t->mb, sizeof *t->rt);
}

void rt_row(rtrk * t, const mx * m, sz i) {
  u32 hk = 0, k;
  if (i % t->rowc || i < t->rowc) return;
  Fk((u32) t->rowc, hk = chash(hk, ckey(m, i - t->rowc + k), 32));
  hk >>= 32 - t->mb;
  if (t->rp != NOC && t->rok) { t->rp += t->rowc;  t->rml++; }
  else { t->rp = t->rt[hk] ? t->rt[hk] - 1 : NOC;  t->rml = 0; }
  t->rt[hk] = (u32) i + 1;
  t->rok = 1;
}

static void init(mx * m, int dec, u8 * h, int cfg, int scfg) {
  static const u8 EC[] = { T_HDR, T_KIND, T_SNUM, T_TAIL };
  int i;
  memset(m, 0, sizeof *m);
  memset(h, 0, MOD_HDR31);
  m->dec = dec;  m->h = h;  m->cf = &CFG[cfg - MOD_CFG0];
  m->sc = &SCFG[scfg - MOD_SCFG0];
  m->q = acm_new(ACM_VLITE | ACM_APMS);
  m->d = acm_d(m->q);
  acm_bind(m->q, mx_code, m);
  Fi(4, acm_class(m->q, EC[i], ACM_EAPM, 0));
  Fi(60, { int s = mod_semi(EXT[i]);  if (!m->std[s]) m->std[s] = EXT[i]; });
}

static void finish(mx * m) {
  acm_free(m->q);
  xfree(m->nt);  xfree(m->sm);  xfree(m->ef);  xfree(m->pa);
}

static void rest(mx * m) {
  const mod_lay * L = &m->L;
  sz pb = L->ncell * 4, pr = L->plen - pb;
  u8 tmp[4];
  if (pr)
    bytes(m, m->out ? m->out + L->pat + pb : tmp,
          m->in ? m->in + L->pat + pb : NULL, pr, 1);
  if (L->tlen) {
    u8 * t = m->out ? m->out + L->tail : xmalloc(L->tlen);
    bytes(m, t, m->in ? m->in + L->tail : NULL, L->tlen, 2);
    if (!m->out) xfree(t);
  }
}

void * smp_new(mx * m) {
  return m->sc->se == SE_LS ? smp_ls_new(m) : smp_fast_new(m);
}

void smp_one(mx * m, void * st, const u8 * src, u8 * dst, sz n) {
  if (m->sc->se == SE_LS) smp_ls_one(m, st, 0, src, dst, n);
  else smp_fast_one(m, st, 0, src, dst, n);
}

void smp_free(const mx * m, void * st) {
  if (m->sc->se == SE_LS) smp_ls_free(st);
  else smp_fast_free(st);
}

#define SMP_BUDGET ((sz) 1 << 16)
#define SMP_MIN ((sz) 1 << 20)

static sz strial(int scfg, const u8 * const * s, const sz * n, int k, sz cap) {
  mx * t = xcalloc(1, sizeof *t);
  void * st;
  sz len;
  int i;
  t->sc = &SCFG[scfg - MOD_SCFG0];
  rc_enc_init(&t->e);
  st = smp_new(t);
  Fi(k, if (n[i]) smp_one(t, st, s[i], NULL, MIN(n[i], cap)));
  smp_free(t, st);
  len = t->e.len + t->e.pending;
  rc_enc_free(&t->e);
  xfree(t);
  return len;
}

static int smp_pick(int a, int b, const u8 * const * s, const sz * n, int k) {
  sz tot = 0, cap;
  int i, j = 0;
  if (b == a || !mod_sconfig(b)) return a;
  Fi(k, tot += n[i];  j += n[i] > 0);
  if (tot < SMP_MIN) return a;
  cap = MAX(SMP_BUDGET / (sz) j, 512);
  return strial(b, s, n, k, cap) < strial(a, s, n, k, cap) ? b : a;
}

static void samples(mx * m) {
  const mod_lay * L = &m->L;
  void * st = smp_new(m);
  int i;
  Fi(L->ns,
    const u8 * src = m->in ? m->in + L->sat[i] : NULL;
    u8 * dst = m->out ? m->out + L->sat[i] : NULL;
    if (L->slen[i]) smp_one(m, st, src, dst, L->slen[i]));
  smp_free(m, st);
}

static void body(mx * m) {
  sz nc = m->L.ncell + 1;
  m->nt = xmalloc(nc);  m->sm = xmalloc(nc);
  m->ef = xmalloc(nc);  m->pa = xmalloc(nc);
  if (m->cf->pe == PE_FAST) pat_fast(m);
  else pat_cm(m);
  rest(m);
  samples(m);
}

sz mod_code(const u8 * b, sz n, int cfg, int scfg, int alt, u8 ** out) {
  mx * m = xmalloc(sizeof *m);
  u8 h[MOD_HDR31];
  const u8 * s[31];
  int ns = mod_kind(b, n, n), i;
  sz len;
  FATAL_UNLESS(ns && mod_config(cfg) && mod_sconfig(scfg),
               "internal: not a MOD");
  init(m, 0, h, cfg, scfg);
  memcpy(h, b, ns == 31 ? MOD_HDR31 : MOD_HDR15);
  rc_enc_init(&m->e);
  m->in = b;
  mod_layout(&m->L, b, ns, 0, n);
  m->L.np = mod_pick_np(b, ns, m->L.ch, n);
  FATAL_UNLESS(!frame(m, n), "internal: MOD framing");
  FATAL_UNLESS(!memcmp(h, b, m->L.hdr), "internal: MOD header transform");
  FATAL_UNLESS(!alphabet(m), "internal: MOD period alphabet");
  Fi(m->L.ns, s[i] = b + m->L.sat[i]);
  scfg = smp_pick(scfg, alt, s, m->L.slen, m->L.ns);
  m->sc = &SCFG[scfg - MOD_SCFG0];
  body(m);
  len = rc_enc_finish(&m->e);
  *out = xmalloc(5 + len);
  (*out)[0] = (u8) (scfg - MOD_SCFG0);
  wr32le(*out + 1, (u32) len);
  memcpy(*out + 5, rc_enc_data(&m->e), len);
  len += 5;
  rc_enc_free(&m->e);
  finish(m);
  xfree(m);
  return len;
}

int mod_decode(const u8 * a, sz alen, sz n, int cfg, u8 * out) {
  mx * m;
  u8 h[MOD_HDR31];
  int bad;
  if (alen < 5 || rd32le(a + 1) != alen - 5 || !mod_config(cfg) ||
      !mod_sconfig(MOD_SCFG0 + a[0]))
    return -1;
  m = xmalloc(sizeof *m);
  init(m, 1, h, cfg, MOD_SCFG0 + a[0]);
  rc_dec_init(&m->r, a + 5, alen - 5);
  m->out = out;
  m->L.ns = 31;
  bad = frame(m, n) || alphabet(m);
  if (!bad) {
    memcpy(out, h, m->L.hdr);
    body(m);
    bad = rc_dec_spent(&m->r);
  }
  finish(m);
  xfree(m);
  return bad ? -1 : 0;
}

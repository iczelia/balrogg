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

#include "fmt/rep.h"
#include "fmt/ogg.h"
#include "sys/crc.h"

#define REP_W    ((sz) 1 << 22)
#define REP_NPK  ((u32) 1 << 16)
#define REP_MAXL ((sz) 1 << 16)
#define REP_HB   14
#define REP_WALK 64
#define REP_PCT  1
#define REP_MINW 512

enum { P_HIT = 0, P_SAME = 4, P_N = 6 };

typedef struct { sz at;  u32 len, hs, nx; } rep_pk;

struct rep_ctx {
  rc_enc * e;  rc_dec * d;
  u8 * b;  sz bcap, end;
  rep_pk * pk;  sz pcap;
  u32 * head;
  u32 n, last;
  int hist;
  u16 p[P_N];  u8 c[P_N];
  model dist;
};

static const mdl_cfg DISTCFG = { 5, 0, 0, 4, 1, 0 };

rep_ctx * rep_new(rc_enc * e, rc_dec * d) {
  rep_ctx * r = xcalloc(1, sizeof *r);
  r->e = e;  r->d = d;
  mdl_adapt();
  rc_probs_init(r->p, P_N);
  mdl_init(&r->dist, &DISTCFG);
  if (!d) r->head = xcalloc((sz) 1 << REP_HB, sizeof *r->head);
  return r;
}

void rep_free(rep_ctx * r) {
  if (!r) return;
  xfree(r->b);  xfree(r->pk);  xfree(r->head);  mdl_free(&r->dist);
  xfree(r);
}

static rep_pk * slot(rep_ctx * r, u32 m) { return r->pk + (m & (REP_NPK - 1)); }

static int live(const rep_ctx * r, const rep_pk * s) {
  return s->len && r->end - s->at <= REP_W;
}

static void load(const rep_ctx * r, sz at, u8 * out, sz n) {
  sz a = at & (REP_W - 1), k = MIN(n, REP_W - a);
  memcpy(out, r->b + a, k);  memcpy(out + k, r->b, n - k);
}

static int same(const rep_ctx * r, const rep_pk * s, const u8 * pk, sz n) {
  sz a = s->at & (REP_W - 1), k = MIN(n, REP_W - a);
  return s->len == n && live(r, s) && blr_same(r->b + a, pk, k) &&
         blr_same(r->b, pk + k, n - k);
}

static void store(rep_ctx * r, const u8 * pk, sz n) {
  sz a = r->end & (REP_W - 1), k = MIN(n, REP_W - a);
  if (r->bcap < REP_W && r->end + n > r->bcap)
    r->b = xgrow(r->b, &r->bcap, MIN(r->end + n, REP_W), 1, 4096);
  memcpy(r->b + a, pk, k);  memcpy(r->b, pk + k, n - k);
  r->end += n;
}

static u32 find(rep_ctx * r, const u8 * pk, sz n, u32 h) {
  u32 lim = MIN(r->n, REP_NPK), m = r->head[h & ((1u << REP_HB) - 1)];
  int k;
  if (!n || n > REP_MAXL) return 0;
  if (r->last && r->last <= lim && same(r, slot(r, r->n - r->last), pk, n))
    return r->last;
  for (k = 0; m && k < REP_WALK; k++) {
    rep_pk * s;
    if (r->n - --m > lim) break;
    s = slot(r, m);
    if (s->hs == h && same(r, s, pk, n)) return r->n - m;
    m = s->nx;
  }
  return 0;
}

static void note(rep_ctx * r, const u8 * pk, sz n, u32 d, u32 h) {
  rep_pk * s;
  if (r->n < REP_NPK && r->n >= r->pcap)
    r->pk = xgrow(r->pk, &r->pcap, (sz) r->n + 1, sizeof *r->pk, 1024);
  s = slot(r, r->n);
  if (d) *s = *slot(r, r->n - d);
  else {
    s->at = r->end;  s->len = n <= REP_MAXL ? (u32) n : 0;
    if (s->len) store(r, pk, n);
  }
  if (r->head) {
    u32 * b = r->head + (h & ((1u << REP_HB) - 1));
    s->hs = h;  s->nx = *b;  *b = r->n + 1;
  }
  r->n++;
}

static int bit(rep_ctx * r, int at, int v) {
  if (r->d) return rc_dec_bit_ad(r->d, r->p + at, r->c + at, RC_ALIM);
  rc_enc_bit_ad(r->e, r->p + at, r->c + at, RC_ALIM, v);
  return v;
}

static u32 code(rep_ctx * r, u32 d) {
  int c = r->hist, hit = bit(r, P_HIT + c, d != 0);
  r->hist = (c << 1 & 2) | hit;
  if (!hit) return 0;
  if (r->last && bit(r, P_SAME + (c & 1), d == r->last)) return r->last;
  if (r->d) {
    u32 v = mdl_dec(&r->dist, r->d);
    FATAL_UNLESS(v < MIN(r->n, REP_NPK), "corrupt packet repeat");
    d = v + 1;
  } else mdl_enc(&r->dist, r->e, d - 1);
  return r->last = d;
}

int rep_enc(rep_ctx * r, const u8 * pk, sz n) {
  u32 h = crc32c(0, pk, n), d = find(r, pk, n, h);
  if (r->e) code(r, d);
  else if (d) r->last = d;
  note(r, pk, n, d, h);
  return d != 0;
}

int rep_dec(rep_ctx * r, u8 * pk, sz room, sz * n) {
  u32 d = code(r, 0);
  rep_pk * s;
  if (!d) return 0;
  s = slot(r, r->n - d);
  FATAL_UNLESS(live(r, s) && s->len <= room, "corrupt packet repeat");
  load(r, s->at, pk, s->len);  *n = s->len;
  note(r, NULL, s->len, d, 0);
  return 1;
}

void rep_put(rep_ctx * r, const u8 * pk, sz n) { note(r, pk, n, 0, 0); }

static sz weight(const u8 * p, sz n) {
  sz w = 1, i;
  for (i = 1; i < n; i++) w += p[i] != p[i - 1];
  return w;
}

int rep_worth(blr_file * f, int nhdr, const u8 * skip) {
  rep_ctx * r = rep_new(NULL, NULL);
  u8 * page = xmalloc(OGG_MAXPAGE), * jb = xmalloc(REP_MAXL);
  sz at = 0, got, jn = 0, all = 0, hit = 0, w;
  int k = 0, j, open = 0, ln = -1;
  ogg_page p;
  while (at < f->len && (got = ogg_read(f, at, &p, page))) {
    const u8 * b = page + OGG_HDRMIN + p.nseg;
    if (p.type & 2) { k = open = 0;  ln++; }
    if (skip && ln >= 0 && skip[ln]) { at += got;  continue; }
    Fj(p.np,
      sz pl = p.plen[j];
      if (j || !(p.type & 1) || !open) jn = 0;
      open = j == p.np - 1 && p.tail;
      if (jn + pl <= REP_MAXL) memcpy(jb + jn, b, pl);
      jn += pl;  b += pl;
      if (open || !jn || k++ < nhdr) continue;
      if (jn > REP_MAXL) { all += jn;  note(r, NULL, jn, 0, 0);  continue; }
      w = weight(jb, jn);  all += w;
      if (rep_enc(r, jb, jn)) hit += w);
    at += got;
  }
  xfree(page);  xfree(jb);  rep_free(r);
  return hit >= REP_MINW && hit >= all / 100 * REP_PCT;
}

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

#include "theora/pic.h"

void tp_init(th_pic * t, const th_setup * s) {
  int i, k;
  sz at[4];
  at[0] = 0;
  Fk(3,
    t->st[k] = 8 * s->nh[k] + 2 * TP_PAD;
    at[k + 1] = at[k] + (sz) t->st[k] * (sz) (8 * s->nv[k] + 2 * TP_PAD));
  t->size = at[3];
  Fi(3,
    t->mem[i] = xmalloc(t->size);
    memset(t->mem[i], 128, t->size);
    Fk(3, t->p[i][k] = t->mem[i] + at[k] + TP_PAD * (sz) t->st[k] + TP_PAD));
  t->cur = 0;  t->prev = 1;  t->gold = 2;
}

void tp_free(th_pic * t) {
  int i;
  Fi(3, xfree(t->mem[i]);  t->mem[i] = NULL);
}

void tp_begin(th_pic * t) {
  int k = 0;
  while (k == t->prev || k == t->gold) k++;
  t->cur = k;
}

static int half(int v, int k) { return (v + (v < 0 ? -1 : 0) + (1 << (k - 1))) >> k; }

void tp_mv(const th_setup * s, const th_frame * f, int pl, int x, int y,
           int * mx, int * my) {
  int nh = s->nh[0], a, u, v;
  const i8 * m;
  if (!pl || s->pf == 3) {
    m = f->mv + 2 * (y * nh + x);
    *mx = m[0];  *my = m[1];
    return;
  }
  if (s->pf == 2) {
    m = f->mv + 2 * (y * nh + 2 * x);
    *mx = half(m[0] + m[2], 1);  *my = half(m[1] + m[3], 1);
    return;
  }
  a = 2 * (2 * y * nh + 2 * x);
  m = f->mv + a;
  u = m[0] + m[2];  v = m[1] + m[3];
  m += 2 * nh;
  u += m[0] + m[2];  v += m[1] + m[3];
  *mx = half(u, 2);  *my = half(v, 2);
}

void tp_pred(const th_pic * t, const th_setup * s, const th_frame * f, int pl,
             int x, int y, int mode, u8 * out) {
  int st = t->st[pl], dx = 0, dy = 0, i, j, qx, qy, o, o2;
  const u8 * r;
  if (mode == TM_INTRA) { memset(out, 128, TP_BLK);  return; }
  r = tp_at(t, mode == TM_GOLD || mode == TM_GOLDMV ? t->gold : t->prev, pl, x, y)
      - st - 1;
  if (mode != TM_NOMV && mode != TM_GOLD) tp_mv(s, f, pl, x, y, &dx, &dy);
  qx = pl && !(s->pf & 1) ? 4 : 2;  qy = pl && !(s->pf & 2) ? 4 : 2;
  o = dy / qy * st + dx / qx;
  o2 = o + (dx % qx ? dx < 0 ? -1 : 1 : 0) + (dy % qy ? dy < 0 ? -st : st : 0);
  if (o == o2) { Fi(9, memcpy(out + TP_ST * i, r + o + i * st, 9));  return; }
  Fi(9,
    const u8 * a = r + o + i * st;
    const u8 * b = r + o2 + i * st;
    Fj(9, out[TP_ST * i + j] = (u8) ((a[j] + b[j]) >> 1)));
}

void tp_copy(const th_pic * t, int pl, int x, int y) {
  const u8 * a = tp_at(t, t->prev, pl, x, y);
  u8 * b = tp_at(t, t->cur, pl, x, y);
  int i, st = t->st[pl];
  Fi(8, memcpy(b + i * st, a + i * st, 8));
}

#define MUL(c, v) ((i32) ((c) * (v)) >> 16)
#define W16(v) ((i32) (i16) (v))

static INLINE void inverse(i16 * o, const i16 * x) {
  i32 a = MUL(46341, W16(x[0] + x[4])), b = MUL(46341, W16(x[0] - x[4]));
  i32 c = MUL(25080, x[2]) - MUL(60547, x[6]);
  i32 d = MUL(60547, x[2]) + MUL(25080, x[6]);
  i32 e = MUL(12785, x[1]) - MUL(64277, x[7]);
  i32 f = MUL(64277, x[1]) + MUL(12785, x[7]);
  i32 g = MUL(54491, x[5]) - MUL(36410, x[3]);
  i32 h = MUL(36410, x[5]) + MUL(54491, x[3]);
  i32 p = e + g, q = MUL(46341, W16(e - g)), r = f + h, s = MUL(46341, W16(f - h));
  i32 t0 = a + d, t3 = a - d, t1 = b + c, t2 = b - c, t6 = s + q, t5 = s - q;
  o[0] = (i16) (t0 + r);  o[8] = (i16) (t1 + t6);
  o[16] = (i16) (t2 + t5);  o[24] = (i16) (t3 + p);
  o[32] = (i16) (t3 - p);  o[40] = (i16) (t2 - t5);
  o[48] = (i16) (t1 - t6);  o[56] = (i16) (t0 - r);
}

void tp_put(const th_pic * t, int pl, int x, int y, const u8 * pred, i16 * c,
            int last) {
  u8 * b = tp_at(t, t->cur, pl, x, y);
  int i, j, st = t->st[pl];
  pred += TP_ST + 1;
  if (last < 1) {
    int v = W16(c[0] + 15) >> 5;
    if (!v) { Fi(8, memcpy(b + i * st, pred + TP_ST * i, 8));  return; }
    Fi(8, Fj(8, int k = pred[TP_ST * i + j] + v;  b[i * st + j] = (u8) CLAMP(k, 0, 255)));
    return;
  }
  { i16 u[64], w[64];
    int rows = last < 3 ? 2 : last < 10 ? 4 : 8;
    memset(u, 0, sizeof u);
    Fi(rows, inverse(u + i, c + 8 * i));
    Fi(8, inverse(w + i, u + 8 * i));
    Fi(8, Fj(8,
      int k = pred[TP_ST * i + j] + ((w[8 * i + j] + 8) >> 4);
      b[i * st + j] = (u8) CLAMP(k, 0, 255))); }
}

static INLINE void edge(u8 * p, int across, int along, int lim) {
  int i;
  Fi(8,
    int a = p[-across], b = p[0];
    int r = (p[-2 * across] - p[across] + 3 * (b - a) + 4) >> 3, m = ABS(r);
    if (m < 2 * lim) {
      if (m > lim) r = r < 0 ? m - 2 * lim : 2 * lim - m;
      a += r;  b -= r;
      p[-across] = (u8) CLAMP(a, 0, 255);  p[0] = (u8) CLAMP(b, 0, 255);
    }
    p += along);
}

static void filter(const th_pic * t, const th_setup * s, const th_frame * f) {
  int pl, x, y, lim = s->lf[f->q[0]];
  if (!lim) return;
  for (pl = 0; pl < 3; pl++) {
    int nh = s->nh[pl], nv = s->nv[pl], st = t->st[pl];
    const u8 * c = f->cod + s->at0[pl];
    for (y = 0; y < nv; y++) {
      u8 * p = tp_at(t, t->cur, pl, 0, y);
      for (x = 0; x < nh; x++, c++, p += 8) {
        if (!*c) continue;
        if (x) edge(p, 1, st, lim);
        if (y) edge(p, st, 1, lim);
        if (x + 1 < nh && !c[1]) edge(p + 8, 1, st, lim);
        if (y + 1 < nv && !c[nh]) edge(p + 8 * st, st, 1, lim);
      }
    }
  }
}

static void borders(const th_pic * t, const th_setup * s) {
  int pl, i;
  for (pl = 0; pl < 3; pl++) {
    int st = t->st[pl], h = 8 * s->nv[pl], w = 8 * s->nh[pl];
    u8 * p = t->p[t->cur][pl];
    Fi(h,
      u8 * r = p + i * st;
      memset(r - TP_PAD, r[0], TP_PAD);  memset(r + w, r[w - 1], TP_PAD));
    Fi(TP_PAD,
      memcpy(p - TP_PAD - (i + 1) * st, p - TP_PAD, (sz) st);
      memcpy(p - TP_PAD + (h + i) * st, p - TP_PAD + (h - 1) * st, (sz) st));
  }
}

void tp_end(th_pic * t, const th_setup * s, const th_frame * f) {
  filter(t, s, f);
  borders(t, s);
  t->prev = t->cur;
  if (!f->inter) t->gold = t->cur;
}

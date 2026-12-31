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

#include "theora/mi.h"
#include "sys/cpu.h"

static const tm_ops * ops(void) {
#if defined(HAVE_AVX2)
  if (blr_cpu_avx2())
    return &tm_ops_avx2;
#endif
  return &tm_ops_c;
}

static const u8 LV[BLR_NLEV] = {
  L_FAST, L_FAST, L_LOW, L_LOW, L_MID0, L_MID0, L_MID, L_MID, L_MID, L_REC,
  L_REC, L_REC, L_REC, L_HIGH, L_HIGH, L_HIGH, L_TOP, L_TOP, L_TOP, L_TOP
};

int tm_level_cfg(int level) { return LV[CLAMP(level, 1, BLR_NLEV) - 1] + 1; }
int tm_cfg_ok(int cfg) { return cfg >= 1 && cfg <= L_TOP + 1; }

th_model * tm_new(int cfg, rc_enc * e, rc_dec * d) {
  static const i32 W0[TM_NF] = { 90, 25, 60, 10, 200, 0, 30, 0 };
  th_model * m = xcalloc(1, sizeof *m);
  sz i, j;
  int c, z;
  cm_prepare();
  m->cfg = cfg;  m->lv = cfg - 1;  m->e = e;  m->d = d;
  m->tab = xmalloc(TM_NTAB * sizeof *m->tab);
  Fi(TM_NTAB, m->tab[i] = 1u << 31);
  m->w = xmalloc((sz) TM_NSET * TM_NSEL * 2 * TM_NC * sizeof *m->w);
  Fi((sz) TM_NSET * TM_NSEL * 2 * TM_NC, m->w[i] = (i16) 2000);
  m->w2 = xmalloc((sz) K_N * 4 * sizeof *m->w2);
  Fi((sz) K_N * 4, m->w2[i] = 65536 / TM_NSET);
  m->apm = xmalloc((sz) 2 * 4096 * TM_NBIN * sizeof *m->apm);
  Fi((sz) 2 * 4096, Fj(TM_NBIN,
    m->apm[i * TM_NBIN + j] = cm_squash16[MIN(j * 128, 4095)]));
  Fi(256, m->qt[i] = (u8) (i < 5 ? i : i < 7 ? 5 : i < 9 ? 6 : i < 12 ? 7
                         : i < 16 ? 8 : i < 22 ? 9 : i < 30 ? 10 : i < 42 ? 11
                         : i < 60 ? 12 : i < 64 ? 13 : i < 128 ? 14 : 15));
  Fi(128, m->qt[256 + i] = (u8) (i < 4 ? i : i < 6 ? 4 : i < 9 ? 5 : i < 13 ? 6
                               : i < 19 ? 7 : i < 28 ? 8 : i < 42 ? 9
                               : i < 64 ? 10 : i < 100 ? 11 : 12));
  if (m->lv <= L_LOW) {
    m->cdf = xmalloc((sz) TM_NCDF * 16 * sizeof *m->cdf);
    Fi((sz) TM_NCDF * 16, m->cdf[i] = (u16) (i % 16 * 2048));
  }
  Fi(4096, m->str[i] = cm_str16[i * 16 + 8]);
  Fi(1024, m->rate[i] = (u32) (327680 / (10 * i + 16)) << 16 |
                        (u32) (256 * (100 * i + 35) / (100 * i + 140)));
  for (c = 0; c < 4; c++) for (z = 0; z < 64; z++)
    Fi(TM_NF, m->lw[c][z][i] = W0[i] * 256);
  Fi(256,
    uint64_t v = (uint64_t) (2 * i + 1) << 23;
    int k, r = 0;
    int n = 0;
    while (v < 1u << 31) v *= 2, n++;
    Fk(8, v = v * v >> 32;  r *= 2;  if (v < 1u << 31) r++, v *= 2);
    m->bits[i] = (u16) (n * 256 + r));
  return m;
}

void tm_free(th_model * m) {
  if (!m) return;
  xfree(m->cdf);  xfree(m->bcdf);  xfree(m->tab);
  xfree(m->w);  xfree(m->w2);  xfree(m->apm);
  xfree(m->btab);  xfree(m->hist);  xfree(m->hhead);
  xfree(m);
}

th_state * tm_state(const th_model * m, const th_setup * s) {
  th_state * t = xcalloc(1, sizeof *t);
  sz nf = (sz) s->nf, nm = (sz) s->nmb;
  t->co = xcalloc(nf, 64);  t->mask = xcalloc(nf, sizeof *t->mask);
  t->age = xcalloc(nf, 1);  t->nz = xcalloc(nf, 1);  t->pcod = xcalloc(nf, 1);
  t->pqi = xcalloc(nf, 1);  t->pmode = xcalloc(nm, 1);  t->pmv = xcalloc(nm, 2);
  t->dc = xcalloc(nf, sizeof *t->dc);  t->mvok = xcalloc(nm, 1);
  if (m->lv >= L_REC) tp_init(&t->pic, s);
  return t;
}

void tm_state_free(th_state * t) {
  int i;
  if (!t) return;
  xfree(t->co);  xfree(t->mask);  xfree(t->age);  xfree(t->nz);
  xfree(t->pcod);  xfree(t->pqi);
  xfree(t->pmode);  xfree(t->pmv);  xfree(t->dc);  xfree(t->mvok);
  tp_free(&t->pic);
  for (i = 0; i < 2 * 3 * 64; i++) xfree((&t->qt[0][0][0])[i]);
  xfree(t);
}

void tm_frame(th_model * m, th_state * t, const th_setup * s, th_frame * f) {
  ops()->frame(m, t, s, f);
}

int tm_sym(th_model * m, int id, int nb, u32 v, u32 ctx) {
  return ops()->sym(m, id, nb, v, ctx);
}

void tm_bytes(th_model * m, u8 * b, sz n) { ops()->bytes(m, b, n); }

uint64_t tm_raw(th_model * m, uint64_t v, int nb) {
  if (m->d) return rc_dec_bits(m->d, nb);
  rc_enc_bits(m->e, v, nb);
  return v;
}

uint64_t tm_num(th_model * m, int id, uint64_t v) {
  int k = 0, n = 0;
  uint64_t x = v + 1;
  if (!m->d) while (x >> n >> 1) n++;
  while (tm_sym(m, 50 + id, 1, k < n, (u32) k))
    FATAL_UNLESS(++k < 63, "corrupt Theora archive");
  if (m->d) return ((uint64_t) 1 << k | rc_dec_bits(m->d, k)) - 1;
  rc_enc_bits(m->e, x & (((uint64_t) 1 << k) - 1), k);
  return v;
}

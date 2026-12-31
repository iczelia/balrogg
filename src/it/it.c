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

#include "it/it.h"
#include "mod/mod.h"
#include "fmt/arc.h"
#include "sys/file.h"

int it_sniff(const char * path) {
  u8 b[IT_HDR];
  uint64_t size;
  int n = bf_peek(path, b, sizeof b, &size);
  if (n == IT_HDR && !memcmp(b, "IMPM", 4) && it_tab(b) <= size)
    return IT_FIT;
  if (n >= S3_HDR && !memcmp(b + 0x2C, "SCRM", 4) && it_tab3(b) <= size)
    return IT_FS3M;
  if (n >= XM_SIG && it_kind(b, (sz) n) == IT_FXM) return IT_FXM;
  return 0;
}

static const u8 LEVELS[BLR_NLEV][3] = {
  { 2, 1, 1 }, { 4, 1, 1 }, { 6, 1, 1 }, { 6, 2, 1 }, { 9, 2, 1 },
  { 9, 10, 1 }, { 42, 10, 4 }, { 33, 10, 4 }, { 33, 11, 4 }, { 36, 11, 4 },
  { 36, 12, 5 }, { 36, 15, 5 }, { 38, 15, 5 }, { 38, 16, 5 }, { 40, 16, 5 },
  { 40, 17, 2 }, { 41, 17, 2 }, { 41, 18, 2 }, { 41, 18, 2 }, { 41, 18, 2 }
};

static const u8 LEVELS3[BLR_NLEV][3] = {
  { 2, 1, 1 }, { 4, 1, 1 }, { 6, 1, 1 }, { 7, 2, 1 }, { 9, 2, 1 },
  { 10, 10, 1 }, { 11, 10, 4 }, { 12, 10, 4 }, { 42, 11, 4 }, { 31, 11, 4 },
  { 33, 12, 5 }, { 34, 15, 5 }, { 36, 15, 5 }, { 37, 16, 5 }, { 38, 16, 5 },
  { 40, 17, 2 }, { 41, 17, 2 }, { 41, 18, 2 }, { 41, 18, 2 }, { 41, 18, 2 }
};

static const u8 LEVELSX[BLR_NLEV][3] = {
  { 2, 1, 1 }, { 4, 1, 1 }, { 6, 1, 1 }, { 7, 2, 1 }, { 9, 2, 1 },
  { 9, 10, 1 }, { 12, 10, 4 }, { 42, 10, 4 }, { 42, 11, 4 }, { 31, 11, 4 },
  { 33, 12, 5 }, { 36, 11, 4 }, { 36, 12, 5 }, { 36, 15, 5 }, { 38, 15, 5 },
  { 38, 16, 5 }, { 40, 16, 5 }, { 40, 17, 2 }, { 41, 17, 2 }, { 41, 18, 2 }
};

void it_level(int level, int fmt, it_cfg * c) {
  const int k = CLAMP(level, 1, BLR_NLEV) - 1;
  const u8 * l = fmt == IT_FIT ? LEVELS[k] : fmt == IT_FS3M ? LEVELS3[k]
                                                           : LEVELSX[k];
  c->s8 = MOD_SCFG0 + l[0];
  c->s16 = IT_S16C0 + l[1];
  c->st = IT_STC0 + l[2];
}

static const u8 KINDS[] = { 0, ARC_KIT, ARC_KS3M, ARC_KXM };

int it_pack(const char * in, const char * out, const it_cfg * g, int f) {
  sz n, cl = 0, hn;
  u8 * b = slurp(in, &n), * c = NULL, h[ARC_HDRMAX];
  int ok = n <= IT_MAXN && it_kind(b, n) == f && it_cfg_ok(g);
  if (ok) {
    cl = it_code(b, n, g, &c);
    ok = cl < n;
  }
  xfree(b);
  if (!ok) { xfree(c);  return arc_store(in, out); }
  hn = arc_head_put(h, KINDS[f], g->s8 - MOD_SCFG0, 0, n, arc_sum_get());
  arc_put(out, h, hn, c, cl);
  xfree(c);
  return BLR_EXIT_OK;
}

int it_unpack(const char * in, const char * out) {
  sz al;
  u8 * a = slurp(in, &al), * o;
  arc_head h;
  int f = 0;
  if (!arc_head_get(a, al, &h))
    for (f = IT_FXM; f && KINDS[f] != h.kind; f--);
  if (!f || h.b || h.size > IT_MAXN) {
    xfree(a);  FATAL("%s: corrupt IT archive", in);
  }
  o = xcalloc((sz) h.size + 1, 1);
  if (it_decode(a + h.len, al - h.len, (sz) h.size, MOD_SCFG0 + h.a, f, o)) {
    xfree(o);  xfree(a);
    FATAL("%s: corrupt IT archive", in);
  }
  arc_put(out, NULL, 0, o, (sz) h.size);
  xfree(o);  xfree(a);
  return BLR_EXIT_OK;
}

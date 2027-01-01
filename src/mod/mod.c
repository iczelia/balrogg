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

#include "mod/mod.h"
#include "fmt/arc.h"
#include "sys/file.h"

int mod_sniff(const char * path) {
  u8 b[MOD_HDR31];
  uint64_t size;
  int n = bf_peek(path, b, sizeof b, &size);
  return n > 0 && mod_kind(b, (sz) n, size) != 0;
}

static const u8 LEVELS[BLR_NLEV] = {
  1, 1, 1, 1, 1, 25, 25, 25, 25, 25, 25, 25, 25, 23, 23, 23, 23, 23, 23, 23
}, SLEVELS[BLR_NLEV] = {
  2, 4, 6, 7, 9, 10, 11, 12, 31, 31, 33, 34, 34, 36, 37, 38, 40, 41, 41, 41
}, ALEVELS[BLR_NLEV] = {
  0, 0, 0, 0, 0, 0, 0, 0, 12, 12, 12, 12, 12, 0, 0, 0, 0, 0, 0, 0
};

int mod_level_scfg(int level) {
  return MOD_SCFG0 + SLEVELS[CLAMP(level, 1, BLR_NLEV) - 1];
}

int mod_level_alt(int level) {
  return MOD_SCFG0 + ALEVELS[CLAMP(level, 1, BLR_NLEV) - 1];
}

int mod_level_cfg(int level) {
  return MOD_CFG0 + LEVELS[CLAMP(level, 1, BLR_NLEV) - 1];
}

int mod_put(const char * in, const char * out, u8 * c, sz cl, sz n, int kind,
            int a) {
  u8 h[ARC_HDRMAX];
  if (!c || cl >= n) { xfree(c);  return arc_store(in, out); }
  arc_put(out, h, arc_head_put(h, kind, a, 0, n, arc_sum_get()), c, cl);
  xfree(c);
  return BLR_EXIT_OK;
}

int mod_pack(const char * in, const char * out, int cfg, int scfg, int alt) {
  sz n, cl = 0;
  u8 * b = slurp(in, &n), * c = NULL;
  if (n <= MOD_MAXN && mod_kind(b, n, n) && mod_config(cfg) &&
      mod_sconfig(scfg))
    cl = mod_code(b, n, cfg, scfg, alt, &c);
  xfree(b);
  return mod_put(in, out, c, cl, n, ARC_KMOD, cfg - MOD_CFG0);
}

int mod_unpack(const char * in, const char * out) {
  sz al;
  u8 * a = slurp(in, &al), * o;
  arc_head h;
  FATAL_UNLESS(!arc_head_get(a, al, &h) && h.kind == ARC_KMOD && !h.b &&
               mod_config(MOD_CFG0 + h.a) && h.size <= MOD_MAXN,
               "%s: corrupt MOD archive", in);
  o = xcalloc((sz) h.size + 1, 1);
  FATAL_UNLESS(!mod_decode(a + h.len, al - h.len, (sz) h.size,
                           MOD_CFG0 + h.a, o), "%s: corrupt MOD archive", in);
  arc_put(out, NULL, 0, o, (sz) h.size);
  xfree(o);  xfree(a);
  return BLR_EXIT_OK;
}

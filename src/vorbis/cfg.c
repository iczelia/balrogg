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

typedef struct {
  short id;  u8 vidx;  signed char pre;  u8 acm, rule;  u16 zc;
} vcfg;

#define VCFG_XC 0x8000

static const vcfg VCFGS[] = {
  { 109, 1, 1, 0, 0, 0 }, { 110, 1, 2, 0, 0, 0 }, { 111, 3, 2, 0, 0, 0 },
  { 112, 3, 3, 0, 0, 0 }, { 113, 3, 4, 0, 0, 0 }, { 126, 0, 10, 0, 0, 0 },
  { 130, 1, 12, 0, 0, 0 }, { 131, 1, 13, 0, 0, 0 }, { 132, 3, 13, 0, 0, 0 },
  { 133, 3, 14, 0, 0, 0 }, { 134, 3, 15, 0, 0, 0 }, { 139, 1, 18, 0, 0, 0 },
  { 141, 3, 19, 0, 0, 0 }, { 142, 3, 20, 0, 0, 0 }, { 154, 1, 21, 0, 0, 0 },
  { 171, 0, -1, 0, 0, 1 }, { 172, 0, -1, 0, 0, 2 }, { 173, 0, -1, 0, 0, 10 },
  { 174, 0, -1, 0, 0, 26 }, { 176, 0, -1, 0, 0, 103 },
  { 191, 1, 1, 0, 0, 4487 }, { 192, 1, 2, 0, 0, 4487 },
  { 193, 0, -1, 0, 0, VCFG_XC + 12 }, { 194, 0, -1, 0, 0, VCFG_XC + 4 },
  { 195, 0, -1, 0, 0, VCFG_XC + 2 }, { 196, 0, -1, 0, 0, VCFG_XC + 1 },
  { 197, 3, 2, 1, 1, 0 }
};
#define VB_NCFG ((int) ARRAY_LEN(VCFGS))

static const vcfg * cfg_find(int n) {
  int i;
  Fi(VB_NCFG, if (VCFGS[i].id == n) return VCFGS + i);
  return NULL;
}

int vb_nconfig(void) { return VB_NCFG; }

int vb_config(int i) { return i >= 0 && i < VB_NCFG ? VCFGS[i].id : 0; }

int vb_config_acm(int n) {
  const vcfg * c = cfg_find(n);
  return c && c->acm;
}

int vb_config_tune(int n, vb_tune * t) {
  const vcfg * c = cfg_find(n);
  FATAL_UNLESS(c != NULL, "vorbis: no configuration %d", n);
  if (c->pre >= 0) vb_tune_preset(t, c->pre);
  else vb_tune_default(t);
  if (c->acm) t->x |= VB_TX_ACM;
  if (c->zc & VCFG_XC) t->x4 = (u8) (VB_T4_XC | (c->zc & 0x7F) << 1);
  else if (c->zc) {
    t->x3 = (u8) (VB_T3_ZC | ((c->zc - 1) & 0x7F) << 1);
    t->x2 = (u8) (t->x2 | ((c->zc - 1) >> 6 & VB_T2_ZC) |
                  ((c->zc - 1) >> 5 & VB_T2_ZC2));
  }
  if (c->rule) t->x2 |= VB_T2_RULE;
  return c->vidx;
}

#define VB_SMALL 65536

static const short VLEV[2][BLR_NLEV][VC_N] = { {
  { 126, 126, 126, 176, 126, 176, 0, 0, 0 },
  { 154, 154, 154, 154, 154, 154, 0, 0, 0 },
  { 109, 191, 130, 154, 154, 154, 0, 0, 0 },
  { 109, 192, 131, 154, 154, 154, 0, 0, 0 },
  { 109, 192, 131, 130, 130, 131, 0, 0, 0 },
  { 110, 112, 131, 131, 130, 139, 0, 0, 0 },
  { 111, 112, 132, 131, 130, 139, 0, 0, 0 },
  { 112, 112, 132, 131, 131, 139, 0, 0, 0 },
  { 112, 112, 132, 131, 131, 132, 0, 0, 0 },
  { 112, 112, 133, 139, 139, 132, 0, 0, 0 },
  { 112, 141, 141, 139, 139, 132, 0, 0, 0 },
  { 112, 141, 141, 132, 132, 133, 0, 0, 0 },
  { 113, 134, 141, 133, 133, 133, 0, 0, 0 },
  { 171, 172, 134, 133, 133, 141, 0, 0, 0 },
  { 172, 173, 142, 141, 141, 142, 0, 0, 0 },
  { 174, 174, 174, 142, 174, 174, 0, 0, 0 },
  { 193, 193, 193, 193, 193, 193, 194, 197, 0 },
  { 194, 194, 194, 194, 194, 194, 195, 197, 0 },
  { 195, 195, 195, 195, 195, 195, 195, 197, 0 },
  { 196, 196, 196, 196, 196, 196, 196, 197, 197 }
}, {
  { 126, 126, 176, 176, 176, 176, 0, 0, 0 },
  { 154, 154, 154, 154, 154, 154, 0, 0, 0 },
  { 109, 191, 130, 154, 154, 154, 0, 0, 0 },
  { 109, 111, 130, 154, 154, 154, 0, 0, 0 },
  { 109, 111, 130, 130, 130, 131, 0, 0, 0 },
  { 111, 112, 130, 130, 130, 139, 0, 0, 0 },
  { 111, 112, 132, 130, 130, 139, 0, 0, 0 },
  { 112, 112, 132, 130, 191, 139, 0, 0, 0 },
  { 112, 112, 132, 130, 191, 132, 0, 0, 0 },
  { 112, 112, 133, 139, 191, 132, 0, 0, 0 },
  { 112, 141, 141, 139, 191, 132, 0, 0, 0 },
  { 112, 141, 141, 132, 112, 133, 0, 0, 0 },
  { 113, 134, 141, 133, 133, 133, 0, 0, 0 },
  { 193, 193, 142, 133, 133, 141, 0, 0, 0 },
  { 193, 193, 142, 141, 141, 142, 0, 0, 0 },
  { 193, 193, 193, 193, 193, 174, 0, 0, 0 },
  { 193, 193, 193, 193, 193, 193, 194, 197, 0 },
  { 194, 194, 194, 194, 194, 194, 195, 197, 0 },
  { 195, 195, 195, 195, 195, 195, 195, 197, 0 },
  { 196, 196, 196, 196, 196, 196, 196, 197, 197 }
} };

int vb_level_cfg(int level, int cls, sz len) {
  return VLEV[len < VB_SMALL][level - 1][cls];
}

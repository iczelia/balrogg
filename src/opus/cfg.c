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
  u32 feat;
  u8 lev, mix, blend, side;
  u8 smax, ext, lam;
  u8 hi, act;
  u8 acm;
  u8 nodyn;
  u8 oz;
  u8 silk;
} ocfg;

enum { RA_OWN, RA_RULE, RA_COST };
enum { OA_NONE, OA_ACM, OA_TOP };
#define RA(lo, mid, high) ((lo) | (mid) << 2 | (high) << 4)

#define F1 0
#define FA 0x03FE
#define FB (FA & ~OF_TH1)
#define FR (FB | OF_RATE | OF_LM0)
#define FS (FR | OF_SPRI)
#define FN (FS | OF_FTRANS)
#define FAS (FA | OF_RATE | OF_SPRI | OF_LM0)
#define FASM (FAS | OF_MIXR)
#define FASC (FASM | OF_SCOARSE)
#define FNC (FN | OF_TH1 | OF_MIXR | OF_SCOARSE)
#define FASL (FASC | OF_SLOGP)
#define FNL (FNC | OF_SLOGP)
#define FASK (FASL | OF_THKP1)
#define FNK (FNL | OF_THKP1)
#define R7 RA(RA_OWN, RA_RULE, RA_RULE)
#define R8 RA(RA_OWN, RA_COST, RA_RULE)
#define R9 RA(RA_COST, RA_COST, RA_RULE)

#define FLAT(f, d) { f, d, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }
#define FLATN(f, d) { f, d, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0 }
#define TREE(f, m, bl, sd) { f, 7, m, bl, sd, 0, 0, 0, 0, 0, 0, 0, 0, 0 }
#define TREES(f, m, bl, s) { f, 7, m, bl, 1, 0, 0, 0, 0, 0, 0, 0, 0, s }
#define SIDE(f, d) { f, d, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0 }
#define RULE(f, m, sd, smax, ext, lam, hi, act) \
  { f, 7, m, 1, sd, smax, ext, lam, hi, act, 0, 0, 0, 0 }
#define FZ(d) \
  { OF_HEAD | OF_COUNT | OF_TAGS, d, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0 }
#define FZT(f, m, bl) { f, 7, m, bl, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0 }
#define TREEZ(f, m, bl) { f, 7, m, bl, 1, 0, 0, 0, 0, 0, 0, 0, 2, 0 }
#define FZTL(f) { f, 7, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 0 }
#define ACM(f) { FA | (f), 6, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0 }
#define ACMT(f) { FA | OF_RATE | OF_SPRI | OF_MIXR | (f), \
                  7, 0, 1, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0 }
#define TOP(v) { FA, 6, 0, 0, 0, 0, 0, 0, 0, 0, OA_TOP + (v), 0, 0, 0 }
#define AP(n) ((u32) (n) * OF_ACMP1)

static const struct { short id;  ocfg c; } OCFGS[] = {
  { 200, FLAT(F1, 0) }, { 245, FLAT(FR, 0) }, { 248, FLAT(FR, 3) },
  { 255, FLAT(FS, 4) }, { 257, FLAT(FS, 6) }, { 258, FLAT(FN, 1) },
  { 260, FLAT(FN, 3) }, { 263, FLAT(FN, 6) },
  { 272, TREE(FS, 0, 0, 0) }, { 287, TREE(FAS, 0, 0, 1) },
  { 288, TREE(FAS, 0, 1, 1) }, { 295, TREE(FASM, 0, 0, 1) },
  { 296, TREE(FASM, 0, 1, 1) }, { 297, TREE(FASM, 1, 1, 1) },
  { 298, TREE(FASM, 2, 1, 1) }, { 299, TREE(FASM, 4, 1, 1) },
  { 301, RULE(FASM, 2, 1, 4, 0, 1, 4, R8) }, { 307, TREE(FASC, 4, 1, 1) },
  { 312, SIDE(FNC, 2) }, { 313, SIDE(FNC, 4) }, { 314, SIDE(FNC, 6) },
  { 315, TREE(FASL, 0, 0, 1) }, { 322, RULE(FASL, 4, 1, 4, 1, 0, 4, R9) },
  { 328, TREE(FASK, 0, 0, 1) }, { 330, TREE(FASK, 1, 1, 1) },
  { 332, TREE(FASK, 4, 1, 1) }, { 333, RULE(FASK, 1, 1, 0, 0, 0, 2, R7) },
  { 335, RULE(FASK, 4, 1, 4, 1, 0, 4, R9) },
  { 336, SIDE(FNK, 0) }, { 339, SIDE(FNK, 6) },
  { 342, ACM(OF_ACML | OF_ACMN) }, { 344, ACMT(OF_ACML | OF_ACMN | OF_ACMQ) },
  { 358, ACMT(OF_ACMX | OF_ACMF) }, { 362, ACMT(OF_ACMX | AP(4)) },
  { 365, FLATN(F1, 0) },
  { 372, FZ(0) }, { 373, FZ(1) }, { 374, FZ(2) }, { 375, FZ(3) },
  { 377, FZ(5) }, { 378, FZ(6) },
  { 380, FZT(FASM, 4, 1) }, { 381, TREEZ(FASM, 0, 0) },
  { 382, TREEZ(FAS, 0, 1) }, { 383, TREEZ(FASM, 1, 1) },
  { 384, TREEZ(FASM, 2, 1) }, { 385, TREEZ(FASM, 4, 1) }, { 386, FZTL(FS) },
  { 392, TREES(FASC, 4, 1, 2) }, { 393, TREES(FASL, 4, 1, 2) },
  { 394, TREES(FASL, 4, 1, 3) },
  { 401, TOP(0) }, { 402, TOP(1) }, { 403, TOP(2) }, { 404, TOP(3) }
};
#define OM_NCFG ((int) ARRAY_LEN(OCFGS))

int opus_nconfig(void) { return OM_NCFG; }

int opus_config_id(int i) { return OCFGS[i].id; }

static const ocfg * om_cfg(int n) {
  int i;
  Fi(OM_NCFG, if (OCFGS[i].id == n) return &OCFGS[i].c);
  return NULL;
}

int opus_config_acm(int n) { const ocfg * c = om_cfg(n);  return c && c->acm == OA_ACM; }

int opus_config_arcs(int n) {
  const ocfg * c = om_cfg(n);
  return c ? 1 + (c->oz != 0) : 0;
}

#define OM_SMALL 65536

static const short OLEV[2][BLR_NLEV][OC_N] = { {
  { 245, 372, 365, 372, 372, 372, 372 },
  { 245, 372, 200, 372, 372, 372, 372 },
  { 258, 372, 200, 373, 372, 372, 372 },
  { 248, 372, 200, 374, 372, 372, 372 },
  { 255, 372, 200, 263, 373, 373, 372 },
  { 257, 372, 258, 272, 374, 374, 295 },
  { 263, 372, 260, 312, 378, 375, 288 },
  { 287, 380, 263, 295, 377, 378, 380 },
  { 295, 380, 336, 315, 386, 378, 330 },
  { 296, 380, 312, 315, 381, 313, 330 },
  { 299, 380, 314, 315, 382, 295, 330 },
  { 307, 380, 339, 297, 383, 328, 330 },
  { 307, 380, 333, 301, 384, 296, 330 },
  { 392, 332, 332, 332, 385, 297, 330 },
  { 393, 332, 335, 332, 332, 298, 332 },
  { 394, 335, 335, 322, 335, 333, 335 },
  { 342, 401, 401, 401, 401, 401, 401 },
  { 344, 402, 402, 402, 402, 402, 402 },
  { 362, 403, 403, 403, 403, 403, 403 },
  { 358, 404, 404, 404, 404, 404, 404 }
}, {
  { 245, 372, 200, 372, 372, 372, 372 },
  { 245, 372, 200, 372, 372, 372, 372 },
  { 258, 372, 200, 373, 372, 372, 372 },
  { 248, 372, 200, 374, 372, 372, 372 },
  { 255, 372, 200, 378, 373, 373, 372 },
  { 257, 372, 258, 336, 374, 374, 295 },
  { 263, 372, 255, 312, 378, 375, 288 },
  { 339, 380, 263, 339, 377, 378, 380 },
  { 339, 380, 312, 339, 386, 378, 330 },
  { 328, 380, 312, 339, 381, 313, 330 },
  { 328, 380, 314, 339, 382, 295, 330 },
  { 330, 380, 339, 339, 383, 328, 330 },
  { 330, 380, 333, 330, 384, 296, 330 },
  { 392, 332, 332, 332, 330, 297, 330 },
  { 393, 332, 404, 332, 332, 298, 332 },
  { 393, 335, 404, 401, 402, 333, 335 },
  { 402, 401, 404, 401, 402, 401, 401 },
  { 402, 402, 404, 402, 402, 402, 402 },
  { 402, 403, 404, 402, 402, 403, 403 },
  { 402, 404, 404, 402, 402, 404, 404 }
} };

int opus_level_cfg(int level, int cls, sz len) {
  return OLEV[len < OM_SMALL][level - 1][cls];
}

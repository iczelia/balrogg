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

#include "t_harness.h"
#include "vorbis/vorbis.h"

#define VG_PKT    65536
#define VG_NPKT   16
#define VG_NLINK  2
#define VG_PAGE   8
#define VG_BS0    6
#define VG_BS1    8
#define VG_WIDTH  798
#define VG_NFLIP  24
#define VG_BIG    20000
#define VG_WRAPLOG 17
#define VG_WRAPSET 7

enum { VM_STEP, VM_TWICE, VM_WIDE, VM_RANDOM };
enum { VO_SUBMAP = 1, VO_TAIL = 2, VO_PAD = 4, VO_EMPTY = 8, VO_DIM0 = 16 };

typedef struct {
  const char * name;
  int ch, lsp, nfl;
  int order, abits, llook;
  int rtype, psz, ncl, nres;
  int look, dim, elog, vb, mult, sparse;
  int nmode, odd;
} vg_case;

static const vg_case CASES[] = {
  { "floor 0", 2, 1, 2, 10, 12, 1, 0, 16, 8, 2, 1, 2, 4, 2, VM_STEP, 0, 2, 0 },
  { "floor 0 with lookup 2", 2, 1, 2, 30, 10, 2, 1, 16, 8, 2,
    1, 2, 4, 2, VM_STEP, 0, 2, 0 },
  { "floor 0 of order 255 and 63 amplitude bits", 1, 1, 1, 255, 63, 0,
    2, 8, 4, 1, 1, 1, 3, 3, VM_STEP, 0, 1, 0 },
  { "floor 0 without amplitude bits", 2, 1, 2, 8, 0, 1, 1, 16, 8, 1,
    1, 2, 4, 2, VM_STEP, 0, 2, 0 },
  { "residue 0 of lookup 2", 2, 0, 2, 0, 0, 0, 0, 16, 8, 2,
    2, 4, 5, 6, VM_RANDOM, 0, 2, 0 },
  { "residue 1 of lookup 2", 3, 0, 2, 0, 0, 0, 1, 16, 8, 2,
    2, 3, 5, 12, VM_RANDOM, 0, 2, 0 },
  { "residue 2 of lookup 2", 2, 0, 2, 0, 0, 0, 2, 16, 8, 2,
    2, 2, 7, 4, VM_RANDOM, 1, 2, 0 },
  { "repeated multiplicands", 2, 0, 2, 0, 0, 0, 1, 16, 8, 2,
    1, 2, 6, 3, VM_TWICE, 0, 2, 0 },
  { "entries past the lookup grid", 2, 0, 2, 0, 0, 0, 1, 16, 8, 2,
    1, 3, 5, 2, VM_STEP, 1, 2, 0 },
  { "digits over 9 bits", 2, 0, 2, 0, 0, 0, 1, 16, 8, 2,
    1, 2, 8, 14, VM_WIDE, 0, 2, 0 },
  { "books of 2048 values", 2, 0, 2, 0, 0, 0, 1, 16, 8, 2,
    1, 1, 11, 11, VM_STEP, 0, 2, 0 },
  { "books of 512 values", 2, 1, 2, 12, 12, 1, 2, 16, 8, 2,
    1, 1, 9, 9, VM_STEP, 0, 2, 0 },
  { "residue books without a lookup", 1, 1, 2, 4, 33, 0, 1, 16, 2, 1,
    0, 1, 1, 0, VM_STEP, 0, 1, 0 },
  { "32 classes", 2, 1, 2, 30, 12, 2, 0, 16, 32, 2,
    1, 2, 4, 2, VM_STEP, 0, 2, 0 },
  { "class words past the classes", 1, 0, 2, 0, 0, 0, 1, 32, 6, 2,
    1, 2, 4, 2, VM_STEP, 0, 2, 0 },
  { "64 classes", 2, 0, 2, 0, 0, 0, 2, 4, 64, 2,
    1, 2, 4, 2, VM_STEP, 0, 2, 0 },
  { "9 floors, 6 residues and 11 modes", 9, 2, 9, 9, 12, 1, 1, 16, 8, 6,
    1, 2, 4, 2, VM_STEP, 0, 11, VO_SUBMAP },
  { "residue 0 vectors that do not fill a partition", 2, 0, 2, 0, 0, 0,
    0, 16, 8, 2, 1, 3, 6, 2, VM_STEP, 0, 2, 0 },
  { "residue 0 vectors longer than a partition", 2, 0, 2, 0, 0, 0,
    0, 4, 8, 2, 1, 6, 6, 1, VM_STEP, 0, 2, 0 },
  { "an empty book and a book of dimension 0", 2, 0, 2, 0, 0, 0,
    1, 16, 8, 2, 1, 2, 4, 2, VM_STEP, 0, 2, VO_EMPTY | VO_DIM0 },
  { "bytes after the setup", 2, 0, 2, 0, 0, 0, 1, 16, 8, 2,
    1, 2, 4, 2, VM_STEP, 0, 2, VO_TAIL | VO_SUBMAP },
  { "bits after the setup", 2, 1, 2, 6, 9, 2, 1, 16, 8, 2,
    1, 2, 4, 2, VM_STEP, 0, 2, VO_PAD }
};

enum {
  VB_NONE, VB_ORDER0, VB_FLOOR2, VB_LSPBOOK, VB_LSPDIM0, VB_CLASSDIM0,
  VB_RESDIM0, VB_LOOKUP3, VB_LOOKDIM0, VB_CUT, VB_HUGE, VB_CLASSBOOK,
  VB_WRAP0, VB_WRAPN, VB_WRAP1, VB_N
};

static const struct { u32 dim, look, nv; } WRAP[] = {
  { 32768, 2, 0 }, { 32769, 2, 131072 }, { 32768, 1, 1 }
};

typedef struct { u8 * b;  sz n; } vbits;

static void put(vbits * o, uint64_t v, int n) {
  for (; n > 0; n--, v >>= 1, o->n++)
    if (v & 1) o->b[o->n >> 3] |= (u8) (1 << (o->n & 7));
}

static void put_tag(vbits * o, int type) {
  static const char TAG[] = "vorbis";
  int i;
  put(o, (uint64_t) type, 8);
  Fi(6, put(o, (u8) TAG[i], 8));
}

static u32 grid_side(u32 ent, u32 dim) {
  u32 v = 0, p, i;
  for (;;) {
    p = 1;
    Fi(dim, p *= v + 1;  if (p > ent) break);
    if (p > ent) return v;
    v++;
  }
}

static void put_book(vbits * o, xt_rng * r, u32 dim, int elog, int sparse,
                     int look, int vb, int mult) {
  u32 ent = 1UL << elog, i, n = 0, first = 0;
  put(o, 0x564342, 24);  put(o, dim, 16);  put(o, ent, 24);
  if (look == 1) n = grid_side(ent, dim);
  if (look == 2) n = ent * dim;
  if (sparse) {
    first = ent / 2;
    put(o, 0, 1);  put(o, 1, 1);
    Fi(ent, put(o, i >= first, 1);
            if (i >= first) put(o, (uint64_t) elog - 2, 5));
  } else {
    put(o, 1, 1);  put(o, (uint64_t) elog - 1, 5);
    put(o, ent, (int) blr_ilog(ent));
  }
  put(o, (uint64_t) look, 4);
  if (!look) return;
  put(o, 0xE0D00000UL + (u32) look, 32);  put(o, 0x60D00000UL, 32);
  put(o, (uint64_t) vb - 1, 4);  put(o, mult == VM_RANDOM, 1);
  Fi(n, put(o, mult == VM_STEP ? i : mult == VM_TWICE ? i / 2
             : mult == VM_WIDE ? i * VG_WIDTH : xt_next(r, 1UL << vb), vb));
}

enum { BK_CLASS, BK_VAL0, BK_VAL1, BK_LSP, BK_SCALAR, BK_HOLE, BK_COUNT };

static void put_wrap(vbits * o, u32 dim, u32 look, u32 nv) {
  put(o, 0x564342, 24);  put(o, dim, 16);  put(o, 1UL << VG_WRAPLOG, 24);
  put(o, 1, 1);  put(o, VG_WRAPLOG - 1, 5);
  put(o, 1UL << VG_WRAPLOG, VG_WRAPLOG + 1);
  put(o, look, 4);  put(o, 0, 64);  put(o, 0, 4);  put(o, 0, 1);
  o->n += nv;
}

static void put_books(vbits * o, xt_rng * r, const vg_case * c, int bad) {
  int clog = (int) blr_ilog((u32) (c->ncl * c->ncl) - 1);
  put(o, BK_COUNT - 1 + (bad >= VB_WRAP0), 8);
  put_book(o, r, bad == VB_CLASSDIM0 ? 0 : 2, clog, 0, 0, 0, 0);
  put_book(o, r, bad == VB_RESDIM0 ? 0 : (u32) c->dim, c->elog, c->sparse,
           bad == VB_LOOKUP3 ? 3 : bad == VB_RESDIM0 ? 0 : c->look, c->vb,
           c->mult);
  put_book(o, r, bad == VB_LOOKDIM0 ? 0 : 2, 4, 0,
           bad == VB_LOOKDIM0 ? 2 : 1, 2, VM_STEP);
  put_book(o, r, bad == VB_LSPDIM0 ? 0 : c->llook ? 3 : 1, 5, 0,
           bad == VB_LSPDIM0 ? 0 : c->llook, 4, VM_STEP);
  put_book(o, r, c->odd & VO_DIM0 ? 0 : 1, 4, 0, 0, 0, 0);
  put(o, 0x564342, 24);  put(o, bad == VB_HUGE ? 15 : 1, 16);
  put(o, bad == VB_HUGE ? 65536 : c->odd & VO_EMPTY ? 0 : 1, 24);
  if (c->odd & VO_EMPTY) { put(o, 0, 1);  put(o, 1, 1);  put(o, 0, 4); }
  else if (bad == VB_HUGE) {
    put(o, 1, 1);  put(o, 15, 5);  put(o, 65536, 17);  put(o, 2, 4);
    put(o, 0, 64);  put(o, 15, 4);  put(o, 0, 1);
  } else { put(o, 0, 1);  put(o, 0, 1);  put(o, 0, 5);  put(o, 0, 4); }
  if (bad >= VB_WRAP0)
    put_wrap(o, WRAP[bad - VB_WRAP0].dim, WRAP[bad - VB_WRAP0].look,
             WRAP[bad - VB_WRAP0].nv);
}

static void put_floors(vbits * o, const vg_case * c, int bad) {
  int i, j;
  put(o, 0, 6);  put(o, 0, 16);  put(o, (uint64_t) c->nfl - 1, 6);
  Fi(c->nfl,
    int lsp = c->lsp == 1 || (c->lsp == 2 && i % 2);
    put(o, bad == VB_FLOOR2 ? 2 : !lsp, 16);
    if (lsp) {
      put(o, (uint64_t) (bad == VB_ORDER0 ? 0 : c->order), 8);
      put(o, 44100, 16);  put(o, 64, 16);
      put(o, (uint64_t) (c->lsp == 2 ? 63 - 7 * i : c->abits), 6);
      put(o, 140, 8);  put(o, 2, 4);
      put(o, bad == VB_LSPBOOK ? 77 : BK_LSP, 8);  put(o, BK_VAL1, 8);
      put(o, BK_LSP, 8);
      continue;
    }
    put(o, 2, 5);  put(o, 0, 4);  put(o, 1, 4);
    put(o, 1, 3);  put(o, 1, 2);  put(o, BK_SCALAR, 8);
    put(o, 0, 8);  put(o, BK_SCALAR + 1, 8);
    put(o, 2, 3);  put(o, 0, 2);
    put(o, (c->odd & VO_EMPTY && i ? BK_HOLE : BK_CLASS) + 1, 8);
    put(o, (uint64_t) i & 3, 2);  put(o, 5, 4);
    Fj(5, put(o, (uint64_t) (5 * j + 3), 5)));
}

static void put_residues(vbits * o, const vg_case * c, int bad) {
  int i, j, val = bad >= VB_WRAP0 ? BK_COUNT : BK_VAL0;
  put(o, (uint64_t) c->nres - 1, 6);
  Fi(c->nres,
    put(o, (uint64_t) c->rtype, 16);  put(o, 0, 24);  put(o, 100, 24);
    put(o, (uint64_t) c->psz - 1, 24);  put(o, (uint64_t) c->ncl - 1, 6);
    put(o, bad == VB_CLASSBOOK ? 99 : BK_CLASS, 8);
    Fj(c->ncl, put(o, (uint64_t) (j % 4), 3);  put(o, j % 5 == 4, 1);
               if (j % 5 == 4) put(o, 1, 5));
    Fj(c->ncl,
      if (j % 4 & 1) put(o, (uint64_t) val, 8);
      if (j % 4 & 2) put(o, BK_VAL1, 8);
      if (j % 5 == 4) put(o, BK_VAL0, 8)));
}

static void put_maps(vbits * o, const vg_case * c) {
  int i, k, nm = MAX(c->nfl, c->nres);
  put(o, (uint64_t) nm - 1, 6);
  Fi(nm,
    int split = c->ch > 1 && i % 2;
    put(o, 0, 16);
    put(o, split || c->odd & VO_SUBMAP, 1);
    if (split || c->odd & VO_SUBMAP) put(o, (uint64_t) split, 4);
    put(o, c->ch > 1, 1);
    if (c->ch > 1) {
      int w = (int) blr_ilog((u32) c->ch - 1);
      put(o, 0, 8);  put(o, 0, w);  put(o, 1, w);
    }
    put(o, 0, 2);
    if (split) Fk(c->ch, put(o, (uint64_t) k % 2, 4));
    Fk(split + 1,
      put(o, 0, 8);  put(o, (uint64_t) ((i + k) % c->nfl), 8);
      put(o, (uint64_t) ((i + k) % c->nres), 8)));
}

static sz put_setup(u8 * b, xt_rng * r, const vg_case * c, int bad) {
  vbits o;
  int i;
  memset(b, 0, VG_PKT);  o.b = b;  o.n = 0;
  put_tag(&o, 5);
  put_books(&o, r, c, bad);  put_floors(&o, c, bad);
  put_residues(&o, c, bad);  put_maps(&o, c);
  put(&o, (uint64_t) c->nmode - 1, 6);
  Fi(c->nmode,
    put(&o, (uint64_t) i & 1, 1);  put(&o, 0, 32);
    put(&o, (uint64_t) (i % MAX(c->nfl, c->nres)), 8));
  put(&o, 1, 1);
  if (c->odd & VO_TAIL) put(&o, 0x5A17C3, 24);
  if (c->odd & VO_PAD) { while ((o.n & 7) != 7) put(&o, 0, 1);  put(&o, 1, 1); }
  if (bad == VB_CUT) o.n -= 64;
  if (bad >= VB_WRAP0) o.n = VG_BIG * 8;
  return (o.n + 7) >> 3;
}

static void put_page(FILE * f, ogg_page * p, const u8 * body) {
  u8 * img = xmalloc(OGG_HDRMIN + OGG_MAXSEG + VG_PKT);
  ogg_pack(p);
  fwrite(img, 1, xt_ogg_emit(p, img, body), f);
  p->seq++;  p->type = 0;  p->np = 0;
  xfree(img);
}

static void put_link(FILE * f, xt_rng * r, const vg_case * c, int bad,
                     u32 serial) {
  u8 * b = xcalloc(VG_PKT, 1);
  vbits o;
  ogg_page p;
  int i, k, md = (int) blr_ilog((u32) c->nmode - 1);
  sz at = 0;
  memset(&p, 0, sizeof p);  p.serial = serial;  p.type = 2;
  o.b = b;  o.n = 0;
  put_tag(&o, 1);
  put(&o, 0, 32);  put(&o, (uint64_t) c->ch, 8);  put(&o, 44100, 32);
  put(&o, 0, 32);  put(&o, 128000, 32);  put(&o, 0, 32);
  put(&o, VG_BS0 | VG_BS1 << 4, 8);  put(&o, 1, 8);
  p.np = 1;  p.plen[0] = (u32) (o.n >> 3);
  put_page(f, &p, b);
  memset(b, 0, VG_PKT);  o.n = 0;
  put_tag(&o, 3);  put(&o, 0, 32);  put(&o, 0, 32);  put(&o, 1, 8);
  p.np = 1;  p.plen[0] = (u32) (o.n >> 3);
  put_page(f, &p, b);
  p.np = 1;  p.plen[0] = (u32) put_setup(b, r, c, bad);
  put_page(f, &p, b);
  Fi(VG_NPKT,
    u32 n = 1 + xt_next(r, i % 4 ? 600 : 40);
    Fk((int) n, b[at + (sz) k] = (u8) xt_next(r, 256));
    b[at] = (u8) (b[at] & 0xFE);
    if (i != VG_PAGE) {
      u32 m = xt_next(r, (u32) c->nmode);
      b[at] = (u8) ((b[at] & ~(((1 << md) - 1) << 1)) | m << 1);
    }
    p.plen[p.np++] = n;  at += n;
    if ((i + 1) % VG_PAGE && i + 1 < VG_NPKT) continue;
    p.glo = (u32) (i + 1) * 100;  p.type = i + 1 == VG_NPKT ? 4 : 0;
    put_page(f, &p, b);  at = 0);
  xfree(b);
}

static void make(const char * path, const vg_case * c, int bad) {
  FILE * f = fopen(path, "wb");
  xt_rng r;
  u32 i;
  if (!f) { CHECK(0, "cannot write %s", path);  return; }
  xt_seed(&r, 0x5E7);
  Fi(VG_NLINK, put_link(f, &r, c, bad, i + 7));
  fclose(f);
}

static void t_accepted(void) {
  static const int CFG[] = { 126, 176, 154, 192, 134, 142, 172, 174, 197,
                             193, 194, 195, 196 };
  const char * in = xt_tmp("set.ogg"), * arc = xt_tmp("set.blr");
  const char * out = xt_tmp("set.out");
  int i, j;
  xt_section_begin("vorbis setups");
  Fi((int) ARRAY_LEN(CASES),
    make(in, CASES + i, VB_NONE);
    Fj((int) ARRAY_LEN(CFG),
      vb_pack(in, arc, CFG[j]);  vb_unpack(arc, out);
      CHECK(xt_same_file(in, out), "%s: not lossless in configuration %d",
            CASES[i].name, CFG[j]));
    xt_trace("%-48s %6ld -> %6ld", CASES[i].name, xt_file_size(in),
             xt_file_size(arc)));
  xt_unlink(in);  xt_unlink(arc);  xt_unlink(out);
}

static void t_refused(void) {
  char args[8192];
  const char * in = xt_tmp("bad.ogg"), * arc = xt_tmp("bad.blr");
  const char * log = xt_tmp("bad.log");
  int i;
  xt_section_begin("invalid vorbis setups");
  if (!xt_binary) return;
  Fi(VB_N,
    int rc, want = i == VB_NONE ? BLR_EXIT_OK : BLR_EXIT_REFUSED;
    make(in, CASES + (i >= VB_WRAP0 ? VG_WRAPSET : 0), i);
    snprintf(args, sizeof args, "-8 e \"%s\" \"%s\"", in, arc);
    rc = xt_run(args, log);
    CHECK(rc == want, "invalid setup %d: exit %d, expected %d", i, rc, want));
  xt_unlink(in);  xt_unlink(arc);  xt_unlink(log);
}

static void t_flipped(void) {
  static const struct { int lev, set; } RUN[] = {
    { 1, 13 }, { 8, 13 }, { 17, 13 }, { 20, 19 }
  };
  char args[8192];
  const char * in = xt_tmp("flip.ogg"), * arc = xt_tmp("flip.blr");
  const char * bad = xt_tmp("flipbad.blr"), * out = xt_tmp("flip.out");
  const char * log = xt_tmp("flip.log");
  int i, j, ok;
  xt_section_begin("damaged archives of vorbis setups");
  if (!xt_binary) return;
  Fi((int) ARRAY_LEN(RUN),
    make(in, CASES + RUN[i].set, VB_NONE);
    snprintf(args, sizeof args, "-%d e \"%s\" \"%s\"", RUN[i].lev, in, arc);
    ok = xt_run(args, log) == BLR_EXIT_OK;
    CHECK(ok, "-%d encodes", RUN[i].lev);
    if (!ok) continue;
    Fj(VG_NFLIP,
      sz n = (sz) xt_file_size(arc), at = n / (VG_NFLIP + 2) * (sz) (j + 1);
      u8 * b = xmalloc(n);
      FILE * f = fopen(arc, "rb");
      int rc;
      CHECK(f && fread(b, 1, n, f) == n, "cannot read %s", arc);
      if (f) fclose(f);
      b[at] ^= 0x24;
      if ((f = fopen(bad, "wb")) != NULL) { fwrite(b, 1, n, f);  fclose(f); }
      snprintf(args, sizeof args, "d \"%s\" \"%s\"", bad, out);
      rc = xt_run(args, log);
      CHECK(rc == BLR_EXIT_REFUSED, "-%d with byte %lu damaged: exit %d",
            RUN[i].lev, (unsigned long) at, rc);
      xfree(b)));
  xt_unlink(in);  xt_unlink(arc);  xt_unlink(bad);  xt_unlink(out);
  xt_unlink(log);
}

void xt_run_setups(void) {
  t_accepted();
  t_refused();
  t_flipped();
}

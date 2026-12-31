/*  Copyright (C) 2026 Kamila Szewczyk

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
#include "fmt/arc.h"
#include "fmt/ogg.h"
#include "fmt/mkv.h"
#include "vorbis/vorbis.h"
#include "opus/opus.h"
#include "speex/speex.h"
#include "mp3/mp3.h"
#include "mp3/l12.h"
#include "flac/flac.h"
#include "mod/mod.h"
#include "it/it.h"

#if defined(HAVE_DIRENT_H) && !defined(BLR_DOS)
#include <dirent.h>
#define GOLD_SCAN 1
#endif

enum {
  GT_KIND, GT_VORBIS, GT_OPUS, GT_SPEEX, GT_MP3, GT_MP3E, GT_MP2, GT_FLAC,
  GT_FLACK, GT_MOD, GT_SMP, GT_S16, GT_ST, GT_THEORA, GT_MKV, GT_OGG,
  GT_SEC, GT_MP3Z, GT_OPT, GT_VBT, GT_N
};

static const char * const GT_NAME[GT_N] = {
  "kind", "vorbis", "opus", "speex", "mp3", "mp3-engine", "mp2", "flac",
  "flac-container", "mod", "sample", "sample16", "it-header", "theora",
  "matroska", "ogg", "ogg-section", "mp3-size", "opus-size", "vorbis-size"
};

enum { GM_Z = 3, GM_SYM = 5 };
enum { VF_CM, VF_ZC, VF_XC, VF_ACM };

#define GI_MAX    384
#define GP_EXT    17
#define GP_INNER  1
#define GZ_BIG    262144
#define GOLD_LIST "golden.lst"

typedef struct { int n, bad;  u32 v[GI_MAX]; } gids;

static void gid_add(gids * s, int t, int v) {
  u32 x = (u32) t << 16 | ((u32) v & 0xFFFFu);
  int i;
  Fi(s->n, if (s->v[i] == x) return);
  if (s->n < GI_MAX) s->v[s->n++] = x;
  else s->bad = 1;
}

static int tier4(uint64_t n) {
  return n < 16384 ? 0 : n < 65536 ? 1 : n < GZ_BIG ? 2 : 3;
}

static int vb_family(int id) {
  vb_tune t;
  memset(&t, 0, sizeof t);
  vb_config_tune(id, &t);
  return t.x & VB_TX_ACM ? VF_ACM : t.x4 & VB_T4_XC ? VF_XC
       : t.x3 & VB_T3_ZC ? VF_ZC : VF_CM;
}

static void ids_ogg(const u8 * b, sz n, const arc_head * h, gids * s) {
  int t = h->b & ARC_FSPEEX ? GT_SPEEX : h->b & ARC_FOPUS ? GT_OPUS : GT_VORBIS;
  int id = h->a + (t == GT_SPEEX ? SPX_CFG0 : t == GT_OPUS ? OM_CFG0 : VB_CFG0);
  blr_file * f;
  archive a;
  ogg_ext x;
  int i;
  gid_add(s, t, id);
  if (t == GT_OPUS) gid_add(s, GT_OPT, tier4(h->size));
  if (t == GT_VORBIS) gid_add(s, GT_VBT, vb_family(id) << 2 | tier4(h->size));
  if (h->b & ARC_FGAPS) gid_add(s, GT_OGG, 4);
  if (!(h->b & ARC_FEXT)) return;
  f = bf_memory(b, n);
  arc_read(&a, f);
  ogg_ext_load(&x, a.s[a.n - 1].file, a.s[a.n - 1].off, a.s[a.n - 1].len,
               (sz) a.size);
  Fi(2, if (x.flags >> i & 1) gid_add(s, GT_OGG, 1 << i));
  for (i = 1; i < x.nsec; i++) {
    int c = x.sec[i].codec;
    gid_add(s, GT_SEC, c);
    if (c == OGG_SPEEX) gid_add(s, GT_SPEEX, SPX_CFG0 + x.sec[i].cfg);
    else gid_add(s, GT_VORBIS, VB_CFG0 + x.sec[i].cfg);
  }
  ogg_ext_free(&x);  arc_free(&a);  bf_close(f);
}

static void ids_arc(const u8 * b, sz n, gids * s, int depth);

static void ids_piece(const u8 * b, sz n, gids * s, int depth) {
  arc_head h;
  uint64_t raw, rcn;
  sz ph;
  if (arc_head_get(b, n, &h) || h.kind != ARC_KMKVP || n - h.len < GP_EXT) {
    s->bad = 1;  return;
  }
  gid_add(s, GT_KIND, h.kind);  gid_add(s, GT_MKV, h.a);
  ph = h.len + GP_EXT;
  raw = rd64le(b + h.len + 1);  rcn = rd64le(b + h.len + 9);
  if (raw > n - ph || rcn > n - ph - raw) { s->bad = 1;  return; }
  if (b[h.len] & GP_INNER)
    ids_arc(b + ph + (sz) (raw + rcn), n - ph - (sz) (raw + rcn), s, depth + 1);
}

static sz ids_nested(const u8 * b, sz n, sz at, gids * s, int depth,
                     int piece) {
  uint64_t len;
  if (n - at < 8 || (len = rd64le(b + at)) > n - at - 8) {
    s->bad = 1;  return n;
  }
  if (piece) ids_piece(b + at + 8, (sz) len, s, depth + 1);
  else ids_arc(b + at + 8, (sz) len, s, depth + 1);
  return at + 8 + (sz) len;
}

static void ids_arc(const u8 * b, sz n, gids * s, int depth) {
  arc_head h;
  sz at;
  int i;
  if (depth > 4 || arc_head_get(b, n, &h)) { s->bad = 1;  return; }
  gid_add(s, GT_KIND, h.kind);
  at = h.len;
  switch (h.kind) {
  case ARC_KOGG: ids_ogg(b, n, &h, s);  break;
  case ARC_KMP3:
    if (h.a == L12_ENGINE) { gid_add(s, GT_MP2, h.b);  break; }
    gid_add(s, GT_MP3E, h.a);
    gid_add(s, GT_MP3, MP_CFG0 + h.b);
    if (h.a == GM_Z) gid_add(s, GT_MP3Z, h.size >= GZ_BIG);
    break;
  case ARC_KFLAC:
    gid_add(s, GT_FLAC, FLAC_CFG0 + h.a);  gid_add(s, GT_FLACK, h.b);
    break;
  case ARC_KMOD:
    gid_add(s, GT_MOD, MOD_CFG0 + h.a);
    if (n > at) gid_add(s, GT_SMP, MOD_SCFG0 + b[at]);
    break;
  case ARC_KIT: case ARC_KS3M: case ARC_KXM:
    gid_add(s, GT_SMP, MOD_SCFG0 + h.a);
    if (n - at >= 2) {
      gid_add(s, GT_S16, IT_S16C0 + b[at]);
      gid_add(s, GT_ST, IT_STC0 + b[at + 1]);
    }
    break;
  case ARC_KTHEO:
    gid_add(s, GT_THEORA, h.a);
    Fi(h.b, at = ids_nested(b, n, at, s, depth, 0));
    break;
  case ARC_KMKV:
    gid_add(s, GT_MKV, h.a);
    while (at < n) at = ids_nested(b, n, at, s, depth, 1);
    break;
  case ARC_KMKVP: ids_piece(b, n, s, depth);  break;
  }
}

typedef struct { const char * path;  gids * s; } gjob;

static void gquiet(void * ctx, const char * msg) { (void) ctx;  (void) msg; }

static int gop(int (* fn)(void *), void * arg) {
  blr_op o;
  int rc;
  blr_op_init(&o, 0);
  o.say = gquiet;
  rc = blr_op_run(&o, fn, arg);
  blr_op_free(&o);
  return rc;
}

static int ids_body(void * p) {
  gjob * j = p;
  sz n;
  u8 * b = slurp(j->path, &n);
  ids_arc(b, n, j->s, 0);
  xfree(b);
  return 0;
}

static int ids_of(const char * path, gids * s) {
  gjob j;
  memset(s, 0, sizeof *s);
  j.path = path;  j.s = s;
  return gop(ids_body, &j) || s->bad ? -1 : 0;
}

static int by_id(const void * a, const void * b) {
  u32 x = *(const u32 *) a, y = *(const u32 *) b;
  return x < y ? -1 : x > y;
}

static void ids_print(FILE * f, gids * s) {
  int i;
  qsort(s->v, (sz) s->n, sizeof *s->v, by_id);
  Fi(s->n, fprintf(f, "%s%s %u", i ? ", " : "", GT_NAME[s->v[i] >> 16],
                   (unsigned) (s->v[i] & 0xFFFFu)));
}

int xt_golden_ids(int argc, char ** argv) {
  int i, rc = 0;
  for (i = 0; i < argc; i++) {
    gids s;
    if (ids_of(argv[i], &s)) {
      printf("%s: unreadable\n", argv[i]);  rc = 1;  continue;
    }
    printf("%s: ", argv[i]);  ids_print(stdout, &s);  putchar('\n');
  }
  return rc;
}

typedef char gname[64];
typedef struct { gname name, src; } gent;

static gent * list_read(const char * path, int * n) {
  FILE * f = fopen(path, "r");
  char line[256];
  gent * e = NULL;
  sz cap = 0;
  *n = 0;
  if (!f) return NULL;
  while (fgets(line, sizeof line, f)) {
    e = xgrow(e, &cap, (sz) *n + 1, sizeof *e, 64);
    if (sscanf(line, "%63s %63s", e[*n].name, e[*n].src) == 2) ++*n;
  }
  fclose(f);
  return e;
}

static int same_name(const char * a, const char * b) {
  for (; *a && *b; a++, b++) {
    int x = *a >= 'a' && *a <= 'z' ? *a - 32 : *a;
    int y = *b >= 'a' && *b <= 'z' ? *b - 32 : *b;
    if (x != y) return 0;
  }
  return *a == *b;
}

static void dos_unique(const char * where, gname * name, int n) {
  char (* d)[16] = xmalloc((sz) (n ? n : 1) * sizeof *d);
  int i, j;
  Fi(n,
    xt_dos_name(name[i], d[i], sizeof d[i]);
    for (j = 0; j < i && !same_name(d[i], d[j]); j++);
    CHECK(j == i, "%s: %s and %s are both %s in 8.3 names", where, name[j],
          name[i], d[i]));
  xfree(d);
}

#ifdef GOLD_SCAN
static gname * dir_names(const char * dir, int * n) {
  DIR * d = opendir(dir);
  struct dirent * e;
  gname * v = NULL;
  sz cap = 0;
  *n = 0;
  if (!d) return NULL;
  while ((e = readdir(d)) != NULL) {
    if (e->d_name[0] == '.' || strlen(e->d_name) >= sizeof *v) continue;
    v = xgrow(v, &cap, (sz) *n + 1, sizeof *v, 64);
    strcpy(v[(*n)++], e->d_name);
  }
  closedir(d);
  return v;
}
#endif

static void dos_check(const char * dir, const gent * e, int n) {
  gname * v = xmalloc((sz) (n + 1) * sizeof *v);
  int i;
  Fi(n, strcpy(v[i], e[i].name));
  strcpy(v[n], GOLD_LIST);
  dos_unique("golden list", v, n + 1);
  xfree(v);
#ifdef GOLD_SCAN
  { static const char * const SUB[] = { "data", "regress", "golden" };
    const char * at[3];
    at[0] = xt_data;  at[1] = xt_regress;  at[2] = dir;
    Fi(3,
      int m, j;
      gname * w = dir_names(at[i], &m);
      dos_unique(SUB[i], w, m);
      if (i == 2)
        Fj(m,
          int k, hit = !strcmp(w[j], GOLD_LIST);
          Fk(n, hit |= !strcmp(w[j], e[k].name));
          CHECK(hit, "%s is in the golden directory but not in %s", w[j],
                GOLD_LIST));
      xfree(w)); }
#else
  (void) dir;
#endif
}

void xt_run_golden(void) {
  const char * out = xt_tmp("gold.out"), * log = xt_tmp("gold.log");
  char args[8192], arc[4096], dir[4096];
  gent * e;
  int i, n;
  xt_section_begin("golden archives");
  if (!xt_binary || !xt_data || !xt_regress) {
    CHECK(0, "BLR, BLR_TEST_DATA and BLR_TEST_REGRESS must be set");  return;
  }
  strcpy(dir, xt_fixture(xt_regress, "golden"));
  e = list_read(xt_fixture(dir, GOLD_LIST), &n);
  CHECK(n > 0, "%s lists no golden archives", GOLD_LIST);
  dos_check(dir, e, n);
  Fi(n,
    strcpy(arc, xt_fixture(dir, e[i].name));
    xt_unlink(out);
    sprintf(args, "d \"%s\" \"%s\"", arc, out);
    CHECK(xt_run(args, log) == 0 &&
          xt_same_file(xt_fixture(xt_data, e[i].src), out),
          "%s decodes to %s", e[i].name, e[i].src));
  xfree(e);
  xt_unlink(out);  xt_unlink(log);
}

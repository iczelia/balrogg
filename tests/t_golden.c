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

#if defined(HAVE_DIRENT_H) && !defined(BLR_DOS)
#include <dirent.h>
#define GOLD_SCAN 1
#endif

#define GOLD_LIST "golden.lst"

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

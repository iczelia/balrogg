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

#define FZ_TAG "wem"
#include "harness.h"

int blr_cli_main(int argc, char ** argv);

static char lev[8];
static const char * args[3];

static int cli(void) {
  char * v[6];
  int n = 0, i;
  v[n++] = (char *) "balrogg";  v[n++] = lev;
  Fi(3, v[n++] = (char *) args[i]);
  v[n] = NULL;
  return blr_cli_main(n, v);
}

static int run(const char * what, int must, const char * verb, const char * in,
               const char * out) {
  args[0] = verb;  args[1] = in;  args[2] = out;
  return fz_step(what, must, cli, out);
}

int LLVMFuzzerTestOneInput(const uint8_t * data, size_t size) {
  if (size < 2 || size > (1u << 20)) return 0;
  fz_paths();
  snprintf(lev, sizeof lev, "-%d", data[0] % 20 + 1);
  fz_put(FZ_IN, data + 1, size - 1);
  if (!run("encode", 0, "e", FZ_IN, FZ_OUT) &&
      !run("decode", 1, "d", FZ_OUT, FZ_OUT2))
    fz_same(FZ_IN, FZ_OUT2);
  remove(FZ_OUT);  remove(FZ_OUT2);
  return 0;
}

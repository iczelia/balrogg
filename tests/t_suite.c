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

int main(int argc, char ** argv) {
  int i;
  xt_init();
  if (argc > 1 && !strcmp(argv[1], "--golden-ids"))
    return xt_golden_ids(argc - 2, argv + 2);
  if (argc == 2 && !strcmp(argv[1], "--write-golden")) return xt_write_golden();
  if (argc > 1) {
    int picked = 0;
    for (i = 1; i < argc; i++) {
      if (!strncmp(argv[i], "--part=", 7)) {
        if (sscanf(argv[i] + 7, "%d/%d", &xt_part, &xt_parts) != 2 ||
            xt_parts < 1 || xt_parts > XT_MAXPARTS || xt_part < 0 ||
            xt_part >= xt_parts) {
          fprintf(stderr, "t_suite: invalid part '%s'\n", argv[i] + 7);
          return 2;
        }
        continue;
      }
      if (!strncmp(argv[i], "--report=", 9)) {
        if (!xt_open_report(argv[i] + 9)) {
          fprintf(stderr, "t_suite: cannot open report '%s'\n", argv[i] + 9);
          return 2;
        }
        continue;
      }
      picked = 1;
      if (!strcmp(argv[i], "comments")) xt_run_comments();
      else if (!strcmp(argv[i], "unit")) xt_run_unit();
      else if (!strcmp(argv[i], "layers")) xt_run_layers();
      else if (!strcmp(argv[i], "files")) xt_run_files();
      else if (!strcmp(argv[i], "setups")) xt_run_setups();
      else if (!strcmp(argv[i], "cli")) xt_run_cli();
      else if (!strcmp(argv[i], "regress")) xt_run_regress();
      else if (!strcmp(argv[i], "golden")) xt_run_golden();
      else {
        fprintf(stderr, "t_suite: unknown section %s\n", argv[i]);  return 2;
      }
    }
    if (picked) return xt_finish("t_suite");
  }
  if (xt_mine(2)) xt_run_comments();
  if (xt_mine(5)) xt_run_unit();
  if (xt_mine(36)) xt_run_layers();
  xt_run_files();
  if (xt_mine(22)) xt_run_setups();
  xt_run_cli();
  if (xt_mine(3)) xt_run_regress();
  if (xt_mine(14)) xt_run_golden();
  return xt_finish("t_suite");
}

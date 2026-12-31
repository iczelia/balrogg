#!/bin/sh
##  Copyright (C) 2026-2027 Kamila Szewczyk
##
##  This program is free software; you can redistribute it and/or modify
##  it under the terms of the GNU General Public License as published by
##  the Free Software Foundation, version 3.
##
##  This program is distributed in the hope that it will be useful,
##  but WITHOUT ANY WARRANTY; without even the implied warranty of
##  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
##  GNU General Public License for more details.
##
##  You should have received a copy of the GNU General Public License
##  along with this program. If not, see <http://www.gnu.org/licenses/>.

##  Write again every golden archive that make check decodes:
##
##    contrib/golden.sh [-f] path/to/build
##
##  The build needs balrogg and tests/t_suite (make test-programs).  t_suite
##  encodes its fixtures and generated inputs, keeps the archives that bring new
##  configuration ids plus a few chosen for decoder coverage, encodes the ids no
##  level reached directly, and fails if an id stays without an archive.  The
##  format is frozen: without -f nothing is written if an existing archive would
##  change or go away.

set -eu
force=
test "${1-}" = -f && { force=1; shift; }
test $# -eq 1 || { echo "usage: contrib/golden.sh [-f] BUILD-DIR" >&2; exit 2; }
src=$(cd "$(dirname "$0")/.." && pwd)
b=$(cd "$1" && pwd)
test -x "$b/balrogg" && test -x "$b/tests/t_suite" ||
  { echo "golden.sh: $b has no balrogg or tests/t_suite" >&2; exit 2; }
out=$src/tests/regress/golden
tmp=$(mktemp -d "${TMPDIR:-/tmp}/blrgold.XXXXXX")
trap 'rm -rf "$tmp"' EXIT INT TERM
mkdir -p "$tmp/regress/golden" "$tmp/run" "$out"
cd "$tmp/run"
BLR=$b/balrogg BLR_TEST_DATA=$src/tests/data BLR_TEST_REGRESS=$tmp/regress \
  "$b/tests/t_suite" --write-golden
if test -z "$force"; then
  for f in "$out"/*.blr; do
    test -f "$f" || continue
    cmp -s "$f" "$tmp/regress/golden/${f##*/}" ||
      { echo "golden.sh: ${f##*/} would change; use -f" >&2; exit 1; }
  done
fi
rm -f "$out"/*.blr "$out/golden.lst"
cp "$tmp"/regress/golden/* "$out/"
echo "$(grep -c . "$out/golden.lst") golden archives, $(cat "$out"/*.blr | wc -c) bytes"

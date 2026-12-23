#!/bin/bash
#  Copyright (C) 2026 Kamila Szewczyk
#
#  This program is free software; you can redistribute it and/or modify
#  it under the terms of the GNU General Public License as published by
#  the Free Software Foundation, version 3.
#
#  This program is distributed in the hope that it will be useful,
#  but WITHOUT ANY WARRANTY; without even the implied warranty of
#  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
#  GNU General Public License for more details.
#
#  You should have received a copy of the GNU General Public License
#  along with this program. If not, see <http://www.gnu.org/licenses/>.

#  Encode every file in the directories with a reference build and with a
#  new one, report the archives that differ in bytes or exit status, and
#  check that the new archives decode back to their inputs.
#
#    contrib/cmpref.sh <reference balrogg> <new balrogg> <dir>...
#
#  LEVELS (default "1 8 16") and JOBS (default: the processors) set the
#  levels tried and the encodes run at once.
set -eu
REF=${1:?usage: cmpref.sh <reference balrogg> <new balrogg> <dir>...}
NEW=${2:?usage: cmpref.sh <reference balrogg> <new balrogg> <dir>...}
shift 2
[ $# -gt 0 ] || { echo "usage: cmpref.sh <reference balrogg> <new balrogg> <dir>..." >&2; exit 2; }
LEVELS=${LEVELS:-1 8 16}
JOBS=${JOBS:-$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)}
T=$(mktemp -d /tmp/blrcmp.XXXXXX); trap 'rm -rf "$T"' EXIT

k=0
for d in "$@"; do
  for f in "$d"/*; do
    [ -f "$f" ] || continue
    for l in $LEVELS; do
      k=$((k + 1))
      printf '%s\t%s\t%s\n' "$l" "$f" "$T/$k"
    done
  done
done > "$T/list"

one() {
  l=$1 f=$2 o=$3
  "$REF" -f -"$l" e "$f" "$o.ref" > /dev/null 2>&1; r=$?
  "$NEW" -f -"$l" e "$f" "$o.new" > /dev/null 2>&1; n=$?
  d=0
  [ "$r" = "$n" ] || d=1
  if [ -e "$o.ref" ] || [ -e "$o.new" ]; then
    cmp -s "$o.ref" "$o.new" || d=1
  fi
  if [ "$d" = 1 ]; then echo "DIFF -$l $f"; else echo "SAME"; fi
  if [ "$n" = 0 ]; then
    "$NEW" -f d "$o.new" "$o.out" > /dev/null 2>&1 && cmp -s "$f" "$o.out" ||
      echo "RTFAIL -$l $f"
  fi
  rm -f "$o.ref" "$o.new" "$o.out"
}
export -f one
export REF NEW
tr '\t\n' '\0\0' < "$T/list" | xargs -0 -n3 -P"$JOBS" bash -c 'one "$@"' _ \
  > "$T/res"
grep -v '^SAME$' "$T/res" || true
same=$(grep -c '^SAME$' "$T/res" || true)
diff=$(grep -c '^DIFF' "$T/res" || true)
bad=$(grep -c '^RTFAIL' "$T/res" || true)
echo "identical $same, differ $diff, round-trip failures $bad"
[ "$diff" = 0 ] && [ "$bad" = 0 ]

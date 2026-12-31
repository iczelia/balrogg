#!/bin/sh
##  Copyright (C) 2026 Kamila Szewczyk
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

##  Write the golden archives that make check decodes:
##
##    contrib/golden.sh path/to/balrogg
##
##  Each fixture is encoded at every level. A level whose archive equals that
##  of a lower level is not kept. The kept archives are listed in golden.lst.
##  The archive format is frozen, so this runs only when a new fixture is
##  added; never rewrite existing archives.

set -eu
src=$(cd "$(dirname "$0")/.." && pwd)
blr=$1
out=$src/tests/regress/golden
fixtures="tiny.ogg gold_celt.opus silk_st_fec_40ms.opus sp_wb.spx m25_8k.mp3
gold.mp2 mono8_ff12.flac mono_ff.oga th_420.ogv av_ffv1.mkv gold.mod gold.it
gold.s3m gold.xm gold_cut.mp3"
mkdir -p "$out"
tmp=$(mktemp -d "${TMPDIR:-/tmp}/blrgold.XXXXXX")
trap 'rm -rf "$tmp"' EXIT INT TERM
for f in $fixtures; do
  kept=
  for l in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20; do
    a=$(printf '%s/%s.%02d.blr' "$out" "$f" "$l")
    "$blr" -n -f -"$l" e "$src/tests/data/$f" "$tmp/a.blr" > /dev/null
    "$blr" -f d "$tmp/a.blr" "$tmp/a.out" > /dev/null
    cmp -s "$src/tests/data/$f" "$tmp/a.out" || { echo "$f -$l: no round trip"; exit 1; }
    dup=0
    for k in $kept; do cmp -s "$tmp/a.blr" "$k" && dup=1; done
    [ $dup -eq 1 ] && continue
    [ -f "$a" ] && ! cmp -s "$tmp/a.blr" "$a" && { echo "$a changed"; exit 1; }
    cp "$tmp/a.blr" "$a"
    kept="$kept $a"
    echo "${a##*/} $f" >> "$tmp/lst"
  done
done
cp "$tmp/lst" "$out/golden.lst"
grep -c . "$out/golden.lst"

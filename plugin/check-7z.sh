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

##  The 7-Zip codec end to end: check-7z.sh BUILDDIR.  SEVENZIP names a
##  7z whose directory may hold a Codecs folder; without one the test is
##  skipped (exit 77).  It copies 7z and 7z.so next to a Codecs folder
##  with the codec in a scratch directory, packs the test files and some
##  other bytes with -m0=BLR -m1=LZMA2 on one and on eight threads, and
##  checks that the archives agree, test clean, and extract to the input.

set -u
build=${1:-.}
data=${BLR_TEST_DATA:-$build/tests/data}
sz=${SEVENZIP:-}
if [ -z "$sz" ]; then
  for c in 7zz 7z; do
    p=$(command -v "$c" 2>/dev/null) && { sz=$p; break; }
  done
fi
[ -n "$sz" ] && [ -x "$sz" ] || { echo "check-7z: no 7z; skipped"; exit 77; }
so=$build/balrogg.so
[ -f "$so" ] || so=$build/balrogg.dll
[ -f "$so" ] || { echo "check-7z: build the codec first (make plugin)"; exit 1; }

tmp=$(mktemp -d "${TMPDIR:-/tmp}/blr7z.XXXXXX") || exit 1
trap 'rm -rf "$tmp"' EXIT INT TERM
mkdir "$tmp/bin" "$tmp/bin/Codecs" "$tmp/in" "$tmp/in/sub" "$tmp/out"
cp "$sz" "$tmp/bin/7z"
szdir=$(dirname "$sz")
[ -f "$szdir/7z.so" ] && cp "$szdir/7z.so" "$tmp/bin/"
cp "$so" "$tmp/bin/Codecs/"
z=$tmp/bin/7z
"$z" i 2>/dev/null | grep -q ' BLR$' ||
  { echo "check-7z: 7z does not list the BLR codec"; exit 1; }

cp "$data"/*.ogg "$data"/*.opus "$data"/*.mp3 "$tmp/in/" 2>/dev/null
for f in "$data"/*.it "$data"/*.mod "$data"/*.s3m "$data"/*.xm; do
  [ -f "$f" ] && cp "$f" "$tmp/in/sub/"
done
# files inside another file, between other bytes
{ head -c 5000 /dev/urandom; cat "$data/sweep.ogg"; head -c 3000 /dev/urandom
  cat "$data/cbr128_tags.mp3"; head -c 777 /dev/urandom; } > "$tmp/in/sub/glued.bin"
cp "$build/src/main.c" "$tmp/in/sub/" 2>/dev/null ||
  cp "$data/../../src/main.c" "$tmp/in/sub/" 2>/dev/null || :

fail=0
( cd "$tmp" && "$z" a -bd -m0=BLR -m1=LZMA2 -mmt1 a1.7z in >/dev/null ) ||
  { echo "check-7z: packing on one thread failed"; fail=1; }
( cd "$tmp" && "$z" a -bd -m0=BLR:x=4 -m1=LZMA2 -mmt8 a8.7z in >/dev/null ) ||
  { echo "check-7z: packing on eight threads failed"; fail=1; }
( cd "$tmp" && "$z" a -bd -m0=BLR -m1=LZMA2 -mmt8 a8b.7z in >/dev/null ) ||
  { echo "check-7z: packing on eight threads failed"; fail=1; }
cmp -s "$tmp/a1.7z" "$tmp/a8b.7z" ||
  { echo "check-7z: one and eight threads give different archives"; fail=1; }
"$z" t "$tmp/a1.7z" >/dev/null 2>&1 ||
  { echo "check-7z: 7z t fails"; fail=1; }
( cd "$tmp/out" && "$z" x -bd ../a8.7z >/dev/null ) &&
  diff -r "$tmp/in" "$tmp/out/in" >/dev/null ||
  { echo "check-7z: 7z x does not give the input back"; fail=1; }
( cd "$tmp" && "$z" a -bd -mx=9 plain.7z in >/dev/null &&
  "$z" a -bd -m0=BLR -m1=LZMA2 -mx=9 blr9.7z in >/dev/null )
# a damaged archive must not extract silently
cp "$tmp/a1.7z" "$tmp/bad.7z"
printf 'Z' | dd of="$tmp/bad.7z" bs=1 seek=200 conv=notrunc 2>/dev/null
"$z" t "$tmp/bad.7z" >/dev/null 2>&1 &&
  { echo "check-7z: a damaged archive tests clean"; fail=1; }
if [ $fail = 0 ]; then
  echo "check-7z: ok; -mx=9 $(wc -c < "$tmp/plain.7z") bytes," \
       "with -m0=BLR -m1=LZMA2 -mx=9 $(wc -c < "$tmp/blr9.7z")"
fi
exit $fail

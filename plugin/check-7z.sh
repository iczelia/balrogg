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

##  Test the 7-Zip codec with a real 7z.
##
##    SEVENZIP=/path/to/7z plugin/check-7z.sh BUILDDIR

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
r=$(readlink -f "$sz" 2>/dev/null) && [ -n "$r" ] && sz=$r
if [ "$(head -c 2 "$sz")" = "#!" ]; then
  r=$(sed -n 's|^[[:space:]]*exec[[:space:]]*"\{0,1\}\(/[^" ]*\).*|\1|p' "$sz" |
      head -n 1)
  [ -n "$r" ] && [ -x "$r" ] && sz=$r
fi
so=$build/balrogg.so
[ -f "$so" ] || so=$build/balrogg.dll
[ -f "$so" ] || { echo "check-7z: build the codec first (make plugin)"; exit 1; }

tmp=$(mktemp -d "${TMPDIR:-/tmp}/blr7z.XXXXXX") || exit 1
trap 'rm -rf "$tmp"' EXIT INT TERM
mkdir "$tmp/bin" "$tmp/bin/Codecs" "$tmp/in" "$tmp/in/sub" "$tmp/out"
cp "$sz" "$tmp/bin/7z"
szdir=$(dirname "$sz")
for f in 7z.so 7z.dll; do
  [ -f "$szdir/$f" ] && cp "$szdir/$f" "$tmp/bin/"
done
cp "$so" "$tmp/bin/Codecs/"
z=$tmp/bin/7z
"$z" i 2>/dev/null | tr -d '\r' | grep -q ' BLR$' ||
  { echo "check-7z: 7z does not list the BLR codec"; exit 1; }

cp "$data"/*.ogg "$data"/*.opus "$data"/*.mp3 "$tmp/in/" 2>/dev/null
for f in "$data"/*.it "$data"/*.mod "$data"/*.s3m "$data"/*.xm; do
  [ -f "$f" ] && cp "$f" "$tmp/in/sub/"
done
{ head -c 5000 /dev/urandom; cat "$data/sweep.ogg"; head -c 3000 /dev/urandom
  cat "$data/cbr128_tags.mp3"; head -c 777 /dev/urandom; } > "$tmp/in/sub/glued.bin"
cp "$build/src/main.c" "$tmp/in/sub/" 2>/dev/null ||
  cp "$data/../../src/main.c" "$tmp/in/sub/" 2>/dev/null || :

fail=0
pack() {
  a=$1;  shift
  ( cd "$tmp" && "$z" a -bd -mtm=off "$@" "$a" in >/dev/null ) ||
    { echo "check-7z: packing $a with $* failed"; fail=1; }
}
list() {
  ( cd "$tmp" && "$z" l -slt "$1" 2>&1 ) | tr -d '\r' |
    sed -n '/^Listing archive:/,$p' | sed '1d' | grep -v "^Path = $1\$"
}
show() {
  [ -f "$tmp/$1" ] && [ -f "$tmp/$2" ] || return 0
  s1=$(($(wc -c < "$tmp/$1")));  s2=$(($(wc -c < "$tmp/$2")))
  set -- "$1" "$2" $(cmp -l "$tmp/$1" "$tmp/$2" 2>/dev/null |
                     awk '$1 > 32 { n++; if (!at) at = $1 }
                          END { print n + 0, at + 0 }')
  at=$4;  [ "$at" != 0 ] || at=$(( (s1 < s2 ? s1 : s2) + 1 ))
  echo "  $1 has $s1 bytes, $2 has $s2; after the start header $3 bytes" \
       "differ, the first at offset $((at - 1))"
  for f in "$1" "$2"; do
    list "$f" > "$tmp/$f.l"
    p=$(sed -n 's/^Physical Size = //p' "$tmp/$f.l" | head -n 1)
    h=$(sed -n 's/^Headers Size = //p' "$tmp/$f.l" | head -n 1)
    echo "  7z l -slt $f (packed streams from 32 to $((${p:-0} - ${h:-0}))):"
    sed -e '/^----------$/,$d' -e '/^-*$/d' -e 's/^/    /' "$tmp/$f.l"
  done
  echo "  listing lines that differ:"
  diff -u "$tmp/$1.l" "$tmp/$2.l" | head -n 40 | sed 's/^/    /'
}
pack a1.7z -m0=BLR -m1=LZMA2 -mmt1
pack a8.7z -m0=BLR:x=4 -m1=LZMA2 -mmt8
pack b1.7z -m0=BLR -mmt1
pack b8.7z -m0=BLR -mmt8
pack c8.7z -m0=BLR -m1=LZMA2:mt=1 -mmt8
pack a8b.7z -m0=BLR -m1=LZMA2 -mmt8
if ! cmp -s "$tmp/b1.7z" "$tmp/b8.7z"; then
  echo "check-7z: one and eight threads give different BLR streams"
  show b1.7z b8.7z;  fail=1
fi
if ! cmp -s "$tmp/a1.7z" "$tmp/c8.7z"; then
  echo "check-7z: one and eight codec threads give different archives"
  show a1.7z c8.7z;  fail=1
fi
if [ $fail = 0 ] && ! cmp -s "$tmp/a1.7z" "$tmp/a8b.7z"; then
  pack a8c.7z -m0=BLR -m1=LZMA2 -mmt8
  r=differ;  cmp -s "$tmp/a8b.7z" "$tmp/a8c.7z" && r=agree
  echo "check-7z: the BLR streams agree, but 7-Zip's LZMA2 on eight" \
       "threads changes the archive (two such runs $r)"
  show a1.7z a8b.7z
fi
"$z" t "$tmp/a1.7z" >/dev/null 2>&1 ||
  { echo "check-7z: 7z t failed"; fail=1; }
( cd "$tmp/out" && "$z" x -bd ../a8.7z >/dev/null ) &&
  diff -r "$tmp/in" "$tmp/out/in" >/dev/null ||
  { echo "check-7z: 7z x output differs from the input"; fail=1; }
( cd "$tmp" && "$z" a -bd -mx=9 plain.7z in >/dev/null &&
  "$z" a -bd -m0=BLR -m1=LZMA2 -mx=9 blr9.7z in >/dev/null )
cp "$tmp/a1.7z" "$tmp/bad.7z"
printf 'Z' | dd of="$tmp/bad.7z" bs=1 seek=200 conv=notrunc 2>/dev/null
"$z" t "$tmp/bad.7z" >/dev/null 2>&1 &&
  { echo "check-7z: 7z t accepts a damaged archive"; fail=1; }
if [ $fail = 0 ]; then
  echo "check-7z: ok; -mx=9 $(wc -c < "$tmp/plain.7z") bytes," \
       "with -m0=BLR -m1=LZMA2 -mx=9 $(wc -c < "$tmp/blr9.7z")"
fi
exit $fail

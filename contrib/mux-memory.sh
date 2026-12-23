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

#  The smallest BLR_MEMCAP, in MiB, under which a file encodes and its archive
#  decodes, with --no-mmap so that files are read through a window and not
#  mapped whole. Build a large interleaved input with contrib/interleave-ogg.py.
#
#    contrib/mux-memory.sh <file.ogg> [level] [balrogg]
set -eu
F=${1:?usage: mux-memory.sh <file.ogg> [level] [balrogg]}
L=${2:-1}
BIN=${3:-$(cd "$(dirname "$0")/.." && pwd)/balrogg}
T=$(mktemp -d /tmp/blrmem.XXXXXX); trap 'rm -rf "$T"' EXIT

least() {
  lo=8 hi=8192
  while [ $((hi - lo)) -gt 2 ]; do
    m=$(((lo + hi) / 2))
    if BLR_MEMCAP=$m "$@" > /dev/null 2>&1; then hi=$m; else lo=$m; fi
  done
  echo $hi
}

"$BIN" --no-mmap -f -"$L" e "$F" "$T/a.blr" > /dev/null
e=$(least "$BIN" --no-mmap -f -"$L" e "$F" "$T/b.blr")
d=$(least "$BIN" --no-mmap -f d "$T/a.blr" "$T/out")
"$BIN" --no-mmap -f d "$T/a.blr" "$T/out" > /dev/null
cmp -s "$F" "$T/out" || { echo "$F does not round-trip" >&2; exit 1; }
echo "$F at -$L: encode needs $e MiB, decode needs $d MiB"
[ "$d" -le "$e" ]

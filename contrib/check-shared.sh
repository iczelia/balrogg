#!/bin/sh
#  Copyright (C) 2026-2027 Kamila Szewczyk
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

#  Build tests/t_api.c against the shared library in DIR and run it.
#
#    CC=... BLR=/path/to/balrogg BLR_TEST_DATA=... contrib/check-shared.sh DIR

set -eu

dir=$(cd "${1:-.}" && pwd)
src=$(cd "$(dirname "$0")/.." && pwd)
tmp=$(mktemp -d "${TMPDIR:-/tmp}/blrlib.XXXXXX")
trap 'rm -rf "$tmp"' EXIT HUP INT TERM

if test -f "$dir/libbalrogg.dll"; then
  cp "$dir/libbalrogg.dll" "$tmp/"
  set -- "$dir/libbalrogg.dll.a"
else
  set -- -DBLR_THREADS -L"$dir" -lbalrogg -lpthread -Wl,-rpath,"$dir"
fi
${CC:-cc} -O1 -I"$src/src" -o "$tmp/t_api" "$src/tests/t_api.c" "$@"
cd "$tmp"
./t_api

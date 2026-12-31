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

#  Run a WASI module with wasmtime, or $WASMTIME, in the caller's environment.
#  The current directory and every directory under / keep their paths.
#
#    contrib/wasi-run.sh MODULE.wasm [ARGUMENT]...

set -eu
test $# -gt 0 || { echo "usage: wasi-run.sh MODULE.wasm [ARGUMENT]..." >&2;  exit 2; }
for d in /*; do
  if test -d "$d" && test -r "$d" && test -x "$d"; then set -- "--dir=$d::$d" "$@"; fi
done
exec "${WASMTIME:-wasmtime}" run -W exceptions=y -S inherit-env=y --dir=. "$@"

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

#  Run the C suite in FreeDOS guests under QEMU.  BLR_DOS_JOBS=N starts N
#  guests, each running one part of the suite.
#
#    contrib/dos/run-suite.sh DOS-BUILD FREEDOS-ROOT [WORKDIR]
set -e

prog=${0##*/}
fail() { echo "$prog: $*" >&2; exit 1; }

dos_build=${1:?usage: run-suite.sh DOS-BUILD FREEDOS-ROOT [WORKDIR]}
freedos_root=${2:?FreeDOS root required}
suite_root=${3:-./dos-suite}

script_dir=`cd "$(dirname "$0")" && pwd`
top_srcdir=`cd "$script_dir/../.." && pwd`
dos_build=`cd "$dos_build" && pwd`
freedos_root=`cd "$freedos_root" && pwd`
mkdir -p "$suite_root"
suite_root=`cd "$suite_root" && pwd`

for tool in mcopy mformat mmd mpartition qemu-system-i386 timeout truncate; do
  command -v "$tool" > /dev/null || fail "$tool is required"
done
for file in balrogg.exe tests/t_suite.exe; do
  test -f "$dos_build/$file" || fail "$dos_build/$file not found"
done
for file in freedos.img bin/CWSDPMI.EXE bin/SYNC.EXE; do
  test -f "$freedos_root/$file" || fail "$freedos_root/$file not found"
done

: "${CC_FOR_DOS:=i586-pc-msdosdjgpp-gcc}"
command -v "$CC_FOR_DOS" > /dev/null || fail "$CC_FOR_DOS is required"

case ${BLR_TEST_LEVEL:-quick} in
  quick|full|torture) test_level=${BLR_TEST_LEVEL:-quick} ;;
  *) fail "invalid BLR_TEST_LEVEL" ;;
esac
boot=$suite_root/boot.img
disk=$suite_root/tests.img
mtools=$suite_root/mtools.conf
rm -rf "$boot" "$disk" "$suite_root"/result*.log "$suite_root"/g[0-9]*
cp "$freedos_root/freedos.img" "$boot"
truncate -s 528482304 "$disk"

printf 'drive d: file="%s" partition=1\n' "$disk" > "$mtools"
MTOOLSRC=$mtools
MTOOLS_NO_VFAT=1
export MTOOLSRC MTOOLS_NO_VFAT
mpartition -I d:
mpartition -c -s 63 -h 16 -t 1023 d:
mformat -v BLRTEST d:
mmd d:/BIN d:/BLD d:/SRC d:/SRC/DATA d:/SRC/REGRESS d:/SRC/REGRESS/GOLDEN d:/TMP

mcopy "$freedos_root/bin/CWSDPMI.EXE" d:/BIN/CWSDPMI.EXE
mcopy "$freedos_root/bin/SYNC.EXE" d:/BIN/SYNC.EXE
"$CC_FOR_DOS" -Os -march=i386 -mtune=i386 \
  -o "$suite_root/EXIT.EXE" "$script_dir/qemu-exit.c"
mcopy "$suite_root/EXIT.EXE" d:/BIN/EXIT.EXE

mcopy "$dos_build/balrogg.exe" d:/BLD/BALROGG.EXE
mcopy "$dos_build/tests/t_suite.exe" d:/BLD/TSUITE.EXE

#  Match xt_dos_name's 8.3 conversion.
dos_name() {
  stem=`printf '%s' "${1%.*}" | tr -cd 'A-Za-z0-9'`
  ext=`printf '%s' "${1##*.}" | cut -c1-3`
  if test "${#stem}" -gt 8; then
    stem=`printf '%s' "$stem" | cut -c1-5``printf '%s' "$stem" | tail -c 3`
  fi
  printf '%s.%s' "$stem" "$ext" | tr 'a-z' 'A-Z'
}

for dir in data regress regress/golden; do
  up=`printf '%s' "$dir" | tr 'a-z' 'A-Z'`
  for f in "$top_srcdir"/tests/$dir/*; do
    test -f "$f" || continue
    mcopy "$f" "d:/SRC/$up/`dos_name "${f##*/}"`"
  done
done

if test -r /dev/kvm && test -w /dev/kvm; then
  accel=kvm
  cpu=host
else
  accel=tcg
  cpu=max
fi
timeout_seconds=${BLR_DOS_TIMEOUT_SECONDS:-10800}
case $timeout_seconds in ''|*[!0-9]*) fail "invalid DOS timeout" ;; esac
jobs=${BLR_DOS_JOBS:-1}
case $jobs in ''|*[!0-9]*|0) fail "invalid BLR_DOS_JOBS" ;; esac

#  Each guest gets its own copy of the boot floppy and the test disk, and runs
#  part K of N of the suite.  Its report goes to COM1 and into result-K.log.
guest() {
  k=$1
  g=$suite_root/g$k
  mkdir -p "$g"
  cp "$boot" "$g/boot.img"
  if test "$jobs" -eq 1; then part=; else part="--part=$k/$jobs"; fi
  sed -e "s/@LEVEL@/$test_level/g" -e "s|@ARGS@|$part|g" \
    "$script_dir/fdauto.bat" > "$g/FDAUTO.BAT"
  mcopy -o -i "$g/boot.img" "$g/FDAUTO.BAT" ::FDAUTO.BAT
  mcopy -o -i "$g/boot.img" "$script_dir/fdconfig.sys" ::FDCONFIG.SYS
  cp "$disk" "$g/tests.img"
  { timeout "$timeout_seconds" qemu-system-i386 \
    -machine pc,accel="$accel" -cpu "$cpu" -m 512 \
    -display none -monitor none -serial stdio -nic none -no-reboot \
    -device isa-debug-exit,iobase=0xf4,iosize=0x04 \
    -drive file="$g/boot.img",format=raw,if=floppy,readonly=on \
    -device ahci,id=ahci \
    -drive id=hd0,file="$g/tests.img",format=raw,if=none,cache=writeback \
    -device ide-hd,drive=hd0,bus=ahci.0 \
    -boot order=a,strict=on < /dev/null && s=0 || s=$?
    echo $s > "$g/qemu.status"; } |
    awk '{ sub(/\r$/, ""); print; fflush() }' |
    if test "$jobs" -eq 1; then tee "$suite_root/result-$k.log"
    else cat > "$suite_root/result-$k.log"; fi
}

echo "$prog: booting $jobs FreeDOS guests with $accel"
if test "$jobs" -eq 1; then
  guest 0
else
  k=0
  while test "$k" -lt "$jobs"; do guest "$k" & k=$((k + 1)); done
  wait
fi

bad=0
k=0
while test "$k" -lt "$jobs"; do
  g=$suite_root/g$k
  test "$jobs" -eq 1 || { echo "== guest $k of $jobs"; cat "$suite_root/result-$k.log"; }
  printf 'drive d: file="%s" partition=1\n' "$g/tests.img" > "$mtools"
  rm -f "$g/status.txt"
  mcopy d:/STATUS.TXT "$g/status.txt" 2> /dev/null || true
  s=`cat "$g/qemu.status" 2> /dev/null || echo none`
  if test "$s" != 1; then
    echo "$prog: guest $k: QEMU exited with status $s" >&2;  bad=1
  elif ! test -f "$g/status.txt"; then
    echo "$prog: guest $k: status missing" >&2;  bad=1
  else
    case `tr -d '\r\n' < "$g/status.txt"` in
      0) ;;
      1) echo "$prog: guest $k: the suite failed" >&2;  bad=1 ;;
      *) echo "$prog: guest $k: invalid status" >&2;  bad=1 ;;
    esac
  fi
  k=$((k + 1))
done
test "$bad" -eq 0 || fail "the FreeDOS suite failed"
echo "$prog: FreeDOS suite passed"

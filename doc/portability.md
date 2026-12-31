# Performance and portability

Each file uses one thread. Inputs and archives must be seekable files. Decoded
output can also go to a pipe or a device. Memory is capped at 2 GiB per file to
reject unreasonable inputs. Set `BLR_MEMCAP` to another size in MiB, or to `0`
to disable the cap.

Archives are portable across hosts. `contrib/cross.sh` builds cross targets,
runs their test suites under qemu or wine and compares their archives with the
native build's.

## Windows

Windows builds use MinGW as follows:

```sh
./configure --host=x86_64-w64-mingw32 CC=x86_64-w64-mingw32-gcc LDFLAGS=-static
make
```

The Windows 9x build targets an i486:

```sh
./configure --host=i686-w64-mingw32 --with-windows-target=win95 \
            CC=i686-w64-mingw32-gcc LDFLAGS=-static
make && make win95-check
```

`win95-check` verifies the loader baseline, PE flags, and KERNEL32 imports.

## MS-DOS

An MS-DOS build uses DJGPP and needs an i386 with a DPMI host such as CWSDPMI.

```sh
./configure --host=i586-pc-msdosdjgpp CC=i586-pc-msdosdjgpp-gcc
make
```

DOS batch mode replaces the extension and runs serially. `song.ogg` becomes
`song.blr`, then expands to `song.ogg`, `song.opu` for Opus, `song.spx` for
Speex, `song.mkv` for Matroska, `song.fla` for FLAC, `song.oga` for
Ogg FLAC, `song.ogv` for Theora, or `song.wem`, `song.bnk` or `song.pck` for
Wwise.

## WebAssembly

A WASI build uses [wasi-sdk](https://github.com/WebAssembly/wasi-sdk) and runs
under a runtime with WebAssembly exceptions, such as
[wasmtime](https://wasmtime.dev):

```sh
./configure --host=wasm32-wasip1 CC=$WASI_SDK/bin/clang \
            AR=$WASI_SDK/bin/llvm-ar RANLIB=$WASI_SDK/bin/llvm-ranlib
make
wasmtime run --dir=. balrogg.wasm e song.ogg song.blr
```

The module sees only the directories given with `--dir`, so paths must stay
inside them. It has one thread and catches no signals. Archives keep only the
modification time. Decoding ignores the mode and owner stored by other hosts.
`contrib/wasi-run.sh` runs a module with each directory under `/` at its own
path.

WASI cannot start programs, so
`make check LOG_COMPILER="sh $PWD/contrib/wasi-run.sh"` skips the command line
checks. A native build runs them against the module through a launcher, here
`wasi-balrogg`, that runs `contrib/wasi-run.sh` on `balrogg.wasm`:

```sh
make check BLR_TEST_BINARY=$PWD/wasi-balrogg BLR_TEST_WASI=1
```

`BLR_TEST_WASI` drops the checks of signals, `/dev/stdout`, file modes and
owners. With `--enable-shared-lib`, `make` also builds `libbalrogg.wasm`; see
[library.md](library.md).

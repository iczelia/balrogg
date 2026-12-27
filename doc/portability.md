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
Ogg FLAC or `song.ogv` for Theora.

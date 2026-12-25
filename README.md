# balrogg

balrogg losslessly recompresses Ogg Vorbis and Opus files, MP3 files, FLAC
files (native and Ogg FLAC), and MOD, IT, S3M and XM modules, and Vorbis and
Opus audio in Matroska and WebM files.

Archives are typically 10-25% smaller than `.ogg` files, 5-10% smaller than
`.opus` files, 15-24% smaller than `.mp3` files and 3-8% smaller than `.flac`
files.

Releases are not backwards or forwards compatible until v2.0 is reached.

balrogg is licensed under GNU GPL version 3. See [COPYING](COPYING). Report
issues to Kamila Szewczyk <k@iczelia.net>. The project is hosted at
<https://github.com/iczelia/balrogg>.

Discussion:
- [HN - Balrogg: Demonically compacting (up to 15%) lossless Vorbis/Opus recompressor](https://news.ycombinator.com/item?id=49549778)
- [FileForums - balrogg: lossless Vorbis/Opus recompressor](https://fileforums.com/showthread.php?p=510887)

## Quick start

```sh
balrogg e music.ogg music.blr
balrogg d music.blr music.ogg
balrogg -b e *.ogg *.opus
balrogg --progress -9 e music.ogg music.blr
```

`e` compresses and `d` expands. balrogg detects the codec. With `-b`, every
remaining path is processed using the available cores and memory. Encoding
appends `.blr`; decoding removes it. Larger inputs run first. Each archive
stores the length and CRC-32C of its original file, and decoding checks both.

`-p` or `--progress` displays a progress bar on stderr for encoding and
decoding. Use `--progress-lines` for logs. Batch progress uses separate lines labeled with
the input filename.

## Library

`make shared` builds the shared library `libbalrogg.so` (`libbalrogg.dll` on
Windows; `./configure --enable-shared-lib` makes `make` build it too). No
static library is built. Its API is in `src/balrogg.h`, which works on memory or
callbacks, is thread-safe with one handle for each thread, has a memory cap
for each call, and returns error codes instead of exiting:

```c
blr_options o;
blr * h;
void * arc;
size_t n;
blr_options_default(&o);  o.level = 8;
h = blr_new(&o);
if (blr_encode(h, data, len, &arc, &n) != BLR_OK)
  fprintf(stderr, "%s\n", blr_message(h));
blr_release(arc);  blr_free(h);
```

## 7-Zip codec

`make plugin` builds `balrogg.so` (`balrogg.dll` on Windows;
`./configure --enable-plugin` makes `make` build it too), a codec for
7-Zip 23 or later and 7-Zip-zstd. Put it in a `Codecs` folder next to 7-Zip
(`7z.so`/`7z.dll`), and put BLR first in the chain:

```sh
7z a -m0=BLR -m1=LZMA2 music.7z music/
7z a -m0=BLR:x=12 -m1=LZMA2 -mx=9 music.7z music/   # effort 12
7z x music.7z                                       # needs the codec too
```

BLR is a filter that finds the Ogg Vorbis, Ogg Opus, MP3, module, Matroska and
WebM files in the solid stream wherever they start, inside other files too,
and recompresses them. Its threads share one memory budget, by default 192 MiB
a thread within half the machine's memory; `-m0=BLR:mem=512m` can be used to
override this setting. The codec is under GPL version 3 like the rest of balrogg.
Its method ID is 0x037F62, in 7-Zip's range for experimental methods.

## Installation

Use your package manager or download a binary from GitHub Releases. To build a
release tarball, run

```sh
./configure
make
sudo make install
```

The project uses C99 and only the C standard library. The Opus parser in
`src/opus/parse` is derived from libopus.

| Configure option | Effect |
| --- | --- |
| `--enable-sanitizers` | Enable ASan and UBSan for tests |
| `--enable-region-check` | Check the allocator's blocks: canaries, filled and delayed free blocks, periodic walks |
| `--disable-simd` | Build the portable mixer and CRC-32C only |
| `--with-windows-target=win95` | Target Windows 95 on an i486 (MinGW, 32-bit) |

Run `./bootstrap` first when building from a Git checkout. It requires autoconf
and automake.

## Effort

The flags `-1` through `-20` select effort. The default effort level is `-8`.

## Exit status

| Code | Meaning |
| --- | --- |
| 0 | Success |
| 1 | Malformed, unsupported, or unrecognized input |
| 2 | Usage error |
| 3 | File access error |
| 4 | Internal error |

Batch mode returns the highest nonzero status reported by any file.

## Performance and portability

Each file uses one thread. Inputs, and the archives that encoding writes, must
be seekable files; decoding can also write to a pipe or a device.
The allocations of each file's encode or decode are capped at 2 GiB to reject
unreasonable inputs. Set `BLR_MEMCAP` to another size in MiB, or to `0` to
disable the cap.

Archives are portable across hosts. `contrib/cross.sh` builds cross targets,
runs their test suites under qemu or wine and compares their archives with the
native build's. Windows builds use MinGW as follows:

```sh
./configure --host=x86_64-w64-mingw32 CC=x86_64-w64-mingw32-gcc LDFLAGS=-static
make
```

A windows 9x build (as opposed to the Windows NT build) targets i486.

```sh
./configure --host=i686-w64-mingw32 --with-windows-target=win95 \
            CC=i686-w64-mingw32-gcc LDFLAGS=-static
make && make win95-check
```

`win95-check` verifies the loader baseline, PE flags, and KERNEL32 imports.
An MS-DOS build uses DJGPP and needs an i386 with a DPMI host such as CWSDPMI.

```sh
./configure --host=i586-pc-msdosdjgpp CC=i586-pc-msdosdjgpp-gcc
make
```

DOS batch mode replaces the extension and runs serially. `song.ogg` becomes
`song.blr`, then expands to `song.ogg`, `song.opu` for Opus, `song.mkv` for
Matroska, `song.fla` for FLAC or `song.oga` for Ogg FLAC.

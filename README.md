# balrogg

balrogg losslessly recompresses Ogg Vorbis, Ogg Opus, MP1, MP2, MP3 and FLAC
files, MOD, IT, S3M and XM modules, and Vorbis or Opus audio in Matroska and
WebM files.

Archives are typically 10-25% smaller than `.ogg` files, 9-15% smaller than
`.opus` files, 25-40% smaller than `.mp2` files, 17-29% smaller than `.mp3`
files and 8-15% smaller than `.flac` files.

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
decoding. Use `--progress-lines` for logs. Batch progress uses separate lines
labeled with the input filename.

## Library

`make shared` builds `libbalrogg.so` (`libbalrogg.dll` on Windows). Configure
with `--enable-shared-lib` to build it with `make`. The API is in
`src/balrogg.h`. Use a separate handle for each thread.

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

Vorbis or Opus packets without a container, such as the frames of a Matroska
track, go through `blr_encode_packets` and `blr_decode_packets`. Pass the
packets one after another with an array of their lengths, and the codec headers
in the same way: three packets for Vorbis, only `OpusHead` for Opus. The result
is a normal archive that `balrogg d` expands to an Ogg file.

```c
blr_encode_packets(h, BLR_KIND_OPUS, head, &head_len, 1,
                   packets, lens, count, &arc, &n);
blr_decode_packets(h, arc, n, &kind, &headers, &header_lens, &nheaders,
                   &out, &out_lens, &out_count);
```

## 7-Zip codec

`make plugin` builds `balrogg.so` (`balrogg.dll` on Windows), a codec for
7-Zip 23 or later and 7-Zip-zstd. Configure with `--enable-plugin` to build it
with `make`. Put it in a `Codecs` folder next to `7z.so` or `7z.dll`, and put
BLR first in the chain:

```sh
7z a -m0=BLR -m1=LZMA2 music.7z music/
7z a -m0=BLR:x=12 -m1=LZMA2 -mx=9 music.7z music/   # effort 12
7z x music.7z                                       # needs the codec too
```

BLR recompresses Ogg Vorbis, Ogg Opus, MP3, module, Matroska and WebM files,
including those embedded in other files. The default memory budget is 192 MiB
per thread, up to half of the machine's memory. `-m0=BLR:mem=512m` can be used
to override this setting. See [doc/plugin.md](doc/plugin.md).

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
| `--enable-region-check` | Enable memory checks in the region allocator |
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
| 3 | File access error, or the output exists |
| 4 | Internal error |

Batch mode returns the highest nonzero status reported by any file.

## Performance and portability

Each file uses one thread. Inputs and archives must be seekable files. Decoded
output can also go to a pipe or a device. Memory is capped at 2 GiB per file to
reject unreasonable inputs. Set `BLR_MEMCAP` to another size in MiB, or to `0`
to disable the cap.

Archives are portable across hosts. `contrib/cross.sh` builds cross targets,
runs their test suites under qemu or wine and compares their archives with the
native build's. Windows builds use MinGW as follows:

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
An MS-DOS build uses DJGPP and needs an i386 with a DPMI host such as CWSDPMI.

```sh
./configure --host=i586-pc-msdosdjgpp CC=i586-pc-msdosdjgpp-gcc
make
```

DOS batch mode replaces the extension and runs serially. `song.ogg` becomes
`song.blr`, then expands to `song.ogg`, `song.opu` for Opus, `song.mkv` for
Matroska, `song.fla` for FLAC or `song.oga` for Ogg FLAC.

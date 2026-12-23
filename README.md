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

`--verify` decodes each new archive in memory after writing it and checks the
result against the input's length and CRC-32C. If the check fails, balrogg
deletes the archive and exits with status 4. Verification is off by default
and costs about as much time as decoding, plus memory for the decoded file.

`-p` or `--progress` displays a progress bar on stderr for encoding and
decoding. Use `--progress-lines` for logs. Batch progress uses separate lines labeled with
the input filename.

## Matroska and WebM

balrogg also takes Matroska and WebM files (`.mka`, `.mkv`, `.webm`) with a
Vorbis or Opus track, so audio taken out of a video file need not be remuxed
into Ogg first:

```sh
ffmpeg -i film.mkv -map 0:a:0 -c copy track.mka     # no re-encoding
balrogg e track.mka track.blr
balrogg d track.blr track.mka                       # the same bytes
```

The first Vorbis or Opus track is recompressed and every other byte of the
file (headers, cues, tags, other tracks) is kept and coded on its own, so a
whole `.mkv` with video also works, though only its audio shrinks. Inside,
the track's packets go through the Ogg coders as an Ogg stream that is never
written out, and decoding puts them back where they were in the file.

The file is coded in pieces of 16 MiB, cut between packets as balrogg walks
the file's elements, so memory does not grow with the file: a 2.2 GB `.mkv`
of video and Vorbis encodes in 8 MB and decodes in 7 MB. Live recordings
whose segment has no length, files cut short and bytes after the last
element all work; the walk ends at the first bytes that are no Matroska
element and keeps the rest as it is.

Vorbis and Opus have no raw stream format of their own: their packets need
framing to be told apart, and Ogg and Matroska are where that framing lives.
That is why balrogg takes the Matroska file itself as the "raw" form. Tracks
with content encodings (header stripping, compression, encryption) are
refused, as is a file whose track is damaged.

## Library

`make` also builds `libbalrogg.a`, and `make shared` builds `libbalrogg.so`
(`libbalrogg.dll` on Windows; `./configure --enable-shared-lib` makes `make`
build it too). Both have the API in `src/balrogg.h`, which works on memory or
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

BLR is a filter: it finds the Ogg Vorbis, Ogg Opus, MP3, module, Matroska and
WebM files in the solid stream wherever they start, inside other files too,
recompresses them, and passes every other byte on. Its output depends only on
its input, not on the thread count or on how 7-Zip feeds it. Its threads share
one memory budget, by default 192 MiB a thread within half the machine's
memory; `-m0=BLR:mem=512m` sets it, and extracting never fails for lack of
it. On 87 files of music, modules and other data
(11.3 MB), `-m0=BLR -m1=LZMA2 -mx=9` gives 8.41 MB where `-mx=9` gives
9.42 MB. `make check-plugin` tests it against `SEVENZIP=/path/to/7z`. The
codec is under GPL version 3 like the rest of balrogg. Its method ID is
0x037F62, in 7-Zip's range for experimental methods. See
[doc/plugin.md](doc/plugin.md) for the format.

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

The flags `-1` through `-20` select effort.  The default effort level `-8`.

## Exit status

| Code | Meaning |
| --- | --- |
| 0 | Success |
| 1 | Malformed, unsupported, or unrecognized input |
| 2 | Usage error |
| 3 | File access error |
| 4 | Internal error, or an archive that fails `--verify` |

Batch mode returns the highest nonzero status reported by any file.

## Performance and portability

Each file uses one thread and requires seekable input and output files.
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

## FLAC

balrogg reads each FLAC frame to its subframes and partitions and writes it
back; a frame that gives the same bytes has its samples coded by an adaptive
predictor and context-mixed residual coder, with FLAC's own predictor as one of
its inputs, and the frame's FLAC parameters are coded after the samples against
what an encoder would have chosen. Anything else (frames that do not come back
the same, junk between or after frames, ID3v2 tags before `fLaC`) is kept as
bytes, so every file that starts like FLAC comes back exactly. Ogg FLAC files
of one logical stream are taken page by page; chained or multiplexed Ogg FLAC
keeps the rest of the file as bytes. Frames of more than 24 bits per sample
are kept as bytes.

Effort selects the predictor: about 1.8 MB/s at `-1` and 0.8 MB/s at `-8` on
one core, both ways, and much slower at the highest levels.

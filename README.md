# balrogg

balrogg losslessly recompresses Ogg Vorbis and Opus files, MP3 files, and MOD,
IT, S3M and XM modules, and Vorbis and Opus audio in Matroska and WebM files.
Archives are typically 10-25% smaller than `.ogg` files, 5-10% smaller than
`.opus` files and 15-24% smaller than `.mp3` files.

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

Vorbis and Opus have no raw stream format of their own: their packets need
framing to be told apart, and Ogg and Matroska are where that framing lives.
That is why balrogg takes the Matroska file itself as the "raw" form. Tracks
with content encodings (header stripping, compression, encryption) are
refused, as is a file whose track is damaged.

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
`song.blr`, then expands to `song.ogg`, `song.opu` for Opus or `song.mkv` for
Matroska.

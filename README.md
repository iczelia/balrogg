# balrogg

balrogg losslessly recompresses Ogg Vorbis, Ogg Opus, Ogg Speex, Ogg Theora,
MP1, MP2, MP3 and FLAC files, MOD, IT, S3M and XM modules, and Vorbis or Opus
audio in Matroska, WebM and Wwise files.

Archives are typically 10-25% smaller than `.ogg` files, 9-15% smaller than
`.opus` files, 25-40% smaller than `.mp2` files, 17-29% smaller than `.mp3`
files, 8-15% smaller than `.flac` files and 13-26% smaller than Theora files.

Releases are not backwards or forwards compatible until v2.0 is reached.

balrogg is licensed under GNU GPL version 3. See [COPYING](COPYING), and
[NOTICE](NOTICE) for work by others. Report issues to Kamila Szewczyk
<k@iczelia.net>. The project is hosted at <https://github.com/iczelia/balrogg>.

Discussion:
- [HN - Balrogg: Demonically compacting (up to 15%) lossless Vorbis/Opus recompressor](https://news.ycombinator.com/item?id=49549778)
- [FileForums - balrogg: lossless Vorbis/Opus recompressor](https://fileforums.com/showthread.php?p=510887)
- [Encode.su - balrogg - lossless Vorbis/Opus recompressor](https://encode.su/threads/4545-balrogg-Lossless-Vorbis-Opus-recompressor)

## Quick start

```sh
balrogg e music.ogg music.blr
balrogg d music.blr music.ogg
balrogg -b e *.ogg *.opus
balrogg --progress -9 e music.ogg music.blr
```

`e` compresses and `d` expands. balrogg detects the codec. With `-b`, every
remaining path is processed using the available cores and memory. Encoding
appends `.blr`; decoding removes it. `-o DIR` writes the outputs to DIR instead
of beside the inputs. Larger inputs run first. On Windows, balrogg expands `*`
and `?` in unquoted paths. Each archive stores the length and CRC-32C of its
original file, and decoding checks both. It also stores the modification time,
permissions and owner of the file, and decoding restores them; `-n` leaves them
out. `-` as the input reads stdin and as the output writes stdout. A pipe given
as the input is copied to a temporary file first.

`-p` or `--progress` displays a progress bar on stderr for encoding and
decoding. Use `--progress-lines` for logs. Batch progress uses separate lines
labeled with the input filename. `--verbose` also prints the format, the
estimated and the peak memory, the time, the speed, the ratio and the time
left.

## Installation

Use your package manager or download a binary from GitHub Releases. To build a
release tarball, run

```sh
./configure
make
sudo make install
```

The project uses C99 and only the C standard library. The Opus parser in
`src/opus/parse` is derived from libopus. The codebooks in `src/speex/tab.c`
are from libspeex.

| Configure option | Effect |
| --- | --- |
| `--enable-sanitizers` | Enable ASan and UBSan for tests |
| `--enable-region-check` | Enable memory checks in the region allocator |
| `--disable-simd` | Build the portable mixer and CRC-32C only |
| `--with-windows-target=win95` | Target Windows 95 on an i486 (MinGW, 32-bit) |

Run `./bootstrap` first when building from a Git checkout. It requires autoconf
and automake, and building the manual requires makeinfo from Texinfo.

## Effort

The flags `-1` through `-20`, or `--level=1` through `--level=20`, select effort.
The default effort level is `-8`.

## Exit status

| Code | Meaning |
| --- | --- |
| 0 | Success |
| 1 | Malformed, unsupported, or unrecognized input |
| 2 | Usage error |
| 3 | File access error, or the output exists |
| 4 | Internal error |

Batch mode returns the highest nonzero status reported by any file.

## Documentation

- `info balrogg`: the manual, from [doc/balrogg.texi](doc/balrogg.texi)
- [doc/library.md](doc/library.md): the shared library and its API
- [doc/plugin.md](doc/plugin.md): the codec for 7-Zip
- [doc/portability.md](doc/portability.md): memory use, cross builds, Windows,
  MS-DOS and WebAssembly

## Contributing

Contributions are accepted conditional on the terms outlined in
[CONTRIBUTING](CONTRIBUTING).

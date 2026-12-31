# The BLR 7-Zip codec

`balrogg.so` (`balrogg.dll` on Windows) adds the BLR method to 7-Zip. BLR finds
Ogg Vorbis, Ogg Opus, Ogg Speex, MP3, module, Matroska, WebM and Wwise files in
its input and recompresses them with balrogg. Other data passes through
unchanged, so BLR is normally followed by a general-purpose method such as
LZMA2.

```sh
7z a -m0=BLR -m1=LZMA2 out.7z files/
7z a -m0=BLR:x=12 -m1=LZMA2 -mx=9 -mmt8 out.7z files/
7z a -m0=BLR:mem=512m -m1=LZMA2 -mmt8 out.7z files/
7z x out.7z
```

GitHub Releases has the codec for GNU/Linux (`balrogg-7z-linux-*.so`, glibc 2.28 or
later) and Windows (`balrogg-7z-win-*.dll`). It works with 7-Zip 23 or later and
7-Zip-zstd. Put it in a `Codecs` folder next to `7z.so` or `7z.dll`; the standalone
`7zz` does not load codecs. Put BLR first in the chain. In the 7-Zip window, enter
`0=BLR 1=LZMA2` under Parameters. The codec is also needed to extract the archives.

| | |
| --- | --- |
| Method ID | `0x037F62`, in 7-Zip's range for experimental methods |
| Property | one byte, the frame format version (0) |
| `x=N` | effort, 1 to 20 (default 8) |
| `mem=SIZE` | memory budget, at least 16 MiB |
| `-mmtN` | number of threads |

## Building

`make plugin` builds the codec. Configure with `--enable-plugin` to build it with
`make`. On Windows, use [MinGW as for the program](portability.md#windows).

`make check-plugin SEVENZIP=/path/to/7z` tests it with a real 7-Zip. The test is
skipped if there is no 7z.

## Frame format

```
stream  = "BLRF" version records
version = 0
record  = 0x00 total:varint crc32c:u32le          end of the stream
        | 0x01 n:varint byte[n]                   raw data, n > 0
        | 0x02 n:varint m:varint k:varint archive[m]
                                                  balrogg archive
        | 0x80..0xFF n:varint byte[n]             ignored
```

`varint` is unsigned LEB128, at most 10 bytes. `total` and `crc32c` are the
length and CRC-32C of the decoded stream. `n` is the decoded length of a record,
and `k` is an estimate of the memory needed to decode it, in KiB. The decoder uses
it to schedule records. The encoder derives it from the format, the level, `n`
and `m`, so the same input gives the same stream on every system. Record types
0x03 to 0x7F are reserved, and the decoder refuses them.

Raw records hold at most 1 MiB. Coded records hold at most 256 MiB of input.

## Detection

| Format | Start of the file | End of the file |
| --- | --- | --- |
| Ogg | a valid first page of a Vorbis, Opus or Speex stream | the first page that is invalid or belongs to another file |
| MP3 | six matching frame headers, or three after an ID3v2 tag | the last matching frame, and its APE and ID3v1 tags |
| Modules | a valid header | computed from the header and tables |
| Matroska, WebM | an EBML header, with a Vorbis or Opus track in the first 32 MiB | the last valid element |
| Wwise | a RIFF or RIFX header and a Vorbis or Opus format chunk, also inside sound banks and packages | the length in the header |

Files from 512 bytes to 256 MiB are encoded. Matroska files can have any length.
They are split into pieces of about 16 MiB, each in its own record.

A file is kept raw if its archive is not smaller. For Ogg, MP3, Matroska and
Wwise, data that repeats within the file is not counted, because the next
method can compress it.

The output does not depend on the number of threads.

## Memory

The budget covers all threads. Fewer files are encoded at once when it is short.

* Without `mem=`, the budget is 192 MiB per thread, between 512 MiB and 8 GiB, but
  never more than half of the machine's memory. A file is kept raw if encoding it
  needs more than 1 GiB (768 MiB in 32-bit builds). The output does not depend on
  the budget.
* With `mem=`, a file is kept raw if it is longer than an eighth of the budget, or
  if encoding it needs more than three quarters of the budget. Matroska files are
  kept raw if the budget is below 256 MiB.

The decoder also runs fewer jobs when the budget is short. It never refuses a
record because of the budget.

Peak memory for one file of a few MB:

| Effort | Vorbis | Opus | MP3 | Modules |
| --- | --- | --- | --- | --- |
| 1 | 110 MB | 18 MB | 35 MB | under 100 MB |
| 8 (default) | 55 MB | 19 MB | 10 MB | under 100 MB |
| 12 | 57 MB | 61 MB | 10 MB | under 100 MB |
| 20 | 249 MB | 151 MB | 10 MB | under 160 MB |

A Matroska piece needs up to 32 MiB more than its codec.

Peak memory of the 7z process, with 7-Zip 26.06 on GNU/Linux and `-m1=Copy`:

| Input | Budget | `-mmt1` pack / test | `-mmt8` pack / test |
| --- | --- | --- | --- |
| 111 files, 181 MB | default | 206 / 162 MiB | 312 / 267 MiB |
| 111 files, 181 MB | `mem=256m` | 134 / 101 MiB | 175 / 217 MiB |
| 111 files, 181 MB | `mem=64m` | 34 / 23 MiB | 50 / 43 MiB |
| 2.2 GB `.mkv` with Vorbis | default | 76 / 74 MiB | 580 / 346 MiB |
| 2.2 GB `.mkv` with Vorbis | `mem=256m` | 75 / 74 MiB | 171 / 362 MiB |
| 2.2 GB `.mkv` with Vorbis | `mem=64m` (kept raw) | 12 / 9 MiB | 12 / 9 MiB |

`7z t` always uses the default budget.

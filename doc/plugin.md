# The BLR 7-Zip codec

`balrogg.so` (`balrogg.dll` on Windows) adds one method to 7-Zip:

| | |
| --- | --- |
| Name | `BLR` |
| Method ID | `0x037F62`, in 7-Zip's `03 7F` range for experimental methods, outside `0x037F00`-`0x037F5F` |
| Streams | one in, one out; a filter, placed first in the chain |
| Property | one byte, the frame format version (0) |
| Options | `x=N` effort 1 to 20 (default 8); `mem=SIZE` the memory budget; the thread count comes from `-mmt` |
| License | GNU GPL version 3 |

```sh
7z a -m0=BLR -m1=LZMA2 out.7z files/
7z a -m0=BLR:x=12 -m1=LZMA2 -mx=9 -mmt8 out.7z files/
7z a -m0=BLR:mem=512m -m1=LZMA2 -mmt8 out.7z files/
```

In 7-Zip's window, enter `0=BLR 1=LZMA2` under Parameters.  Archives made
with the codec need it to extract.  The codec never exits or aborts the
process: out of memory and damaged data come back to 7-Zip as errors
(`S_FALSE` for data errors, which 7-Zip reports as such).

## Building

`make plugin` compiles the library again as position-independent code with
the normal C runtime, plus `plugin/frame.c` and `plugin/7zip.c`, and links it
with `-shared`; `make shared` does the same for `libbalrogg.so`.  Configure
with `--enable-plugin` or `--enable-shared-lib` to have `make` build them.
The rules are automake's own (each shared object is linked as a program and
copied to its name), so any POSIX make will do; BSD make builds them as
GNU make does.
On Windows, configure with MinGW as for the program; the codec is built with
`-D_WIN32_WINNT=0x0600` and links `oleaut32` for `SysAllocStringByteLen`.
`make check-plugin SEVENZIP=/path/to/7z` copies 7-Zip and the codec into a
scratch directory and checks packing on one and eight threads (the archives
must be the same), `7z t`, `7z x` and a damaged archive.  It is skipped when
no 7z is found.

The COM objects are written in C: one `struct` holds a vtable pointer for
each interface (`ICompressCoder`, `ICompressSetCoderMt`,
`ICompressSetCoderProperties`, `ICompressWriteCoderProperties`,
`ICompressSetDecoderProperties2`) and a shared reference count.
`GetModuleProp` reports interface type 0, IUnknown without a virtual
destructor, which 7-Zip on Windows has always used and 7-Zip 23 and later on
Linux ask for.  On Linux a `BSTR` is 7-Zip's own: a 32-bit byte count before
the characters, allocated with `malloc`.

## The frame format

```
stream  = "BLRF" version records
version = 0
record  = 0x00 total:varint crc32c:u32le          end, last
        | 0x01 n:varint byte[n]                  raw bytes, n > 0
        | 0x02 n:varint m:varint k:varint archive[m]
                                                 n bytes coded by balrogg,
                                                 in k KiB of memory
        | 0x80..0xFF n:varint byte[n]            ignored by this version
0x03..0x7F are reserved: a decoder refuses them.
```

`varint` is unsigned LEB128, at most 10 bytes.  `total` and `crc32c` cover
the whole decoded stream, and every coded record also carries balrogg's own
length and CRC-32C of its bytes.  The decoder refuses truncation, bytes after
the end record, a coded record that does not decode to exactly `n` bytes,
and sizes larger than the encoder writes (256 MiB of input, its archive a
little more).

## How the encoder decides

The encoder looks at every byte that can start a file and walks the file's
own structure from there:

* Ogg: pages whose CRCs hold, from a first page that begins a Vorbis or Opus
  stream, through every page of the open streams and chained links of the
  same codec, up to a page that is damaged or belongs to nothing open.
* MP3: six frame headers that agree with each other (or three after an ID3v2
  tag), then frames with the same version, layer, rate and channel mode,
  across up to 1 KiB of junk if three frames follow it, and the APE and
  ID3v1 tags after them.  An ID3v2 tag ends the file.
* IT, S3M, XM and MOD: the module's header and tables, which give its end.
* Matroska and WebM: an EBML header of DocType `matroska` or `webm`, then the
  elements walked as they go by: the segment, its track list, which must
  hold a Vorbis or Opus track within 32 MiB of the start, and the clusters'
  blocks.  A segment of unknown size (a live recording) runs until an
  element that cannot be at its top level; a file cut short ends where its
  bytes do; bytes after the last element are scanned again as anything
  else.  The file is coded in pieces of about 16 MiB, cut between the
  track's packets, each a coded record of its own that balrogg decodes
  alone, so a file of any length takes no more memory than a piece.

A byte that cannot start any of these is skipped at once, so the scan costs
little on other data.  A walk that runs out of input waits for more and goes
on where it stopped; what is found depends only on the bytes, not on how
they arrive.  A file of 512 bytes to 256 MiB is coded, by a pool of threads
that each own a balrogg handle; records are written in input order, and the
encoder holds at most 512 MiB of records in flight.

A coded file is kept raw unless its archive is smaller.  For Ogg, MP3 and
Matroska pieces the archive must also be smaller than the bytes of the file that do not repeat
an earlier stretch of 32 bytes: a synthetic file of one frame repeated, as
test files often are, is better left to the dictionary coder after the
filter, and the archive would hide the repetition from it.  The same file
always codes to the same record, so copies of a file still match each other
after the filter.

Raw bytes go into records of at most 1 MiB, cut at fixed places.

## Memory

The coder has one budget, shared by its threads.  It holds the input window
from the oldest byte not yet in a record (a file being walked, up to the longest
file coded; a Matroska piece, up to 32 MiB), the records in flight (a
quarter of the budget, at most 512 MiB), and the jobs.  A job reserves what
a file of its kind was measured to take (the table below, rounded up) until
one has been coded, then a quarter more than the most one took, plus three
times its length, and waits until the budget has room.  A Matroska piece
reserves the same until a piece of its codec has been coded, then an eighth
more than its length and the most a piece took beyond its own: a piece takes
the model and buffers about as long as the piece, and the archive is copied
out of balrogg only after the model is freed.
balrogg's own peaks (model and buffers, files of a few MB):

| effort | Vorbis | Opus | MP3 | modules |
| --- | --- | --- | --- | --- |
| 1 | 110 MB | 18 MB | 7 MB | under 100 MB |
| 8 (default) | 55 MB | 19 MB | 16 MB | under 100 MB |
| 12 | 57 MB | 61 MB | 16 MB | under 100 MB |
| 20 | 249 MB | 151 MB | 16 MB | under 160 MB |

A Matroska piece takes what its track's codec does, plus one to two times
the piece: 66 MiB for a piece of 16 MiB that is mostly video at effort 8, 83
MiB for one that is all Vorbis.  Decoding takes less than encoding (47 MiB
for the first of those).

* Without `mem=`, the budget is 192 MiB per thread, at least 512 MiB and at
  most 8 GiB, and no more than half the machine's memory.  It then only
  spaces the jobs out: a file is coded when its coding fits in 1 GiB (768
  MiB for 32-bit builds) and is at most 256 MiB long, on any machine, so the
  archive does not depend on where it was made.
* With `mem=SIZE` (bytes, with `k`, `m` or `g`, or a power of two as
  7-Zip's `mem=24`; at least 16 MiB), the budget also decides what is
  coded: a file at most an eighth of the budget long, whose coding fits in
  three quarters of it, and Matroska only from 256 MiB on.  A file that
  does not fit is kept raw.  The archive
  is the same for any thread count with the same budget.

A job that takes more than it reserved runs again alone with the most a file
may take; one that still does not fit is kept raw.  What a job reserves
changes only when it runs, never its record: balrogg's output does not
depend on the room it is given, so a job that fits gives the record it
would give alone.  Every coded record says how much memory its coding took,
and the decoder reserves that, less the archive it already holds, running
fewer jobs at once when the budget is short and a record larger than the
whole budget alone.  So extracting never fails for memory on an archive
the encoder made, whatever the budget or the thread count; only the time
changes.

On glibc the codec fixes the process's mmap threshold at 1 MiB
(`mallopt(M_MMAP_THRESHOLD)`): glibc otherwise raises it to the largest
block freed, and the blocks of many MiB that the threads allocate and free
then stay in their arenas, which on eight threads took half again the
budget.

Measured with 7-Zip 26.06 on Linux, `-m1=Copy` so that only the codec
counts, peak RSS of the whole 7z process (`7z t` takes no `mem=` and tests
with the default budget):

| input | budget | `-mmt1` pack / test | `-mmt8` pack / test |
| --- | --- | --- | --- |
| 111 files, 181 MB, Matroska among them | default | 206 / 162 MiB | 312 / 267 MiB |
| the same | `mem=256m` | 134 / 101 MiB | 175 / 217 MiB |
| the same | `mem=64m` (Matroska and files over 8 MiB raw) | 34 / 23 MiB | 50 / 43 MiB |
| a 2.2 GB `.mkv`, mostly video, with Vorbis | default | 76 / 74 MiB | 580 / 346 MiB |
| the same | `mem=256m` | 75 / 74 MiB | 171 / 362 MiB |
| the same | `mem=64m` (stored) | 12 / 9 MiB | 12 / 9 MiB |

With `mem=256m` eight threads code two pieces of that file at once, most of
the time, and pack it about as fast as with the default budget.

## Compared with other designs

* No decoding before writing: the encoder does not decode its own records to
  check them.  Every record is checked when it is extracted, against its
  length and CRC-32C, and so is the whole stream.  (`balrogg --verify` does
  check after encoding, for the program; the codec does not.)
* Explicit framing instead of in-band markers: a raw byte can never be taken
  for a coded one, and nothing in the input has to be escaped.
* Determinism: the output is the same for any thread count and any feeding,
  which `make check-plugin` and `tests/t_frame` check.
* Room to grow: new record kinds can be ignorable (0x80 and up) or reserved
  so that an old decoder refuses them instead of producing wrong output.

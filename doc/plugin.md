# The BLR 7-Zip codec

`balrogg.so` (`balrogg.dll` on Windows) adds one method to 7-Zip:

| | |
| --- | --- |
| Name | `BLR` |
| Method ID | `0x037F62`, in 7-Zip's `03 7F` range for experimental methods, outside `0x037F00`-`0x037F5F` |
| Streams | one in, one out; a filter, placed first in the chain |
| Property | one byte, the frame format version (1) |
| Options | `x=N` effort 1 to 20 (default 8); the thread count comes from `-mmt` |
| License | GNU GPL version 3 |

```sh
7z a -m0=BLR -m1=LZMA2 out.7z files/
7z a -m0=BLR:x=12 -m1=LZMA2 -mx=9 -mmt8 out.7z files/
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
version = 1
record  = 0x00 total:varint crc32c:u32le          end, last
        | 0x01 n:varint byte[n]                  raw bytes, n > 0
        | 0x02 n:varint m:varint archive[m]      n bytes coded by balrogg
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

A byte that cannot start any of these is skipped at once, so the scan costs
little on other data.  A walk that runs out of input waits for more and goes
on where it stopped; what is found depends only on the bytes, not on how
they arrive.  A file of 512 bytes to 256 MiB is coded, by a pool of threads
that each own a balrogg handle; records are written in input order, and the
encoder holds at most 512 MiB of records in flight.

A coded file is kept raw unless its archive is smaller.  For Ogg and MP3 the
archive must also be smaller than the bytes of the file that do not repeat
an earlier stretch of 32 bytes: a synthetic file of one frame repeated, as
test files often are, is better left to the dictionary coder after the
filter, and the archive would hide the repetition from it.  The same file
always codes to the same record, so copies of a file still match each other
after the filter.

Raw bytes go into records of at most 1 MiB, cut at fixed places.  Memory is
the input from the oldest byte not yet in a record (up to 256 MiB while a
file is walked), the records in flight, and one balrogg call per thread.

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

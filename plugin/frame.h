/*  Copyright (C) 2026 Kamila Szewczyk

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, version 3.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <http://www.gnu.org/licenses/>.  */

/*  The BLR frame format: a byte stream in which the Ogg Vorbis, Ogg Opus,
    MP3 and module files found inside are recompressed with balrogg and
    everything else is kept as it is.  The 7-Zip codec is a thin layer
    over this.

      stream  = "BLRF" version records
      version = 0
      record  = 0x00 total:varint crc32c:u32le          end, last
              | 0x01 n:varint byte[n]                  raw bytes, n > 0
              | 0x02 n:varint m:varint k:varint archive[m]
                                                       n bytes coded
              | 0x80..0xFF n:varint byte[n]            ignored
      0x03..0x7F are reserved: a decoder refuses them.

    varint is LEB128, at most 10 bytes.  total and crc32c cover every
    byte of the decoded stream.  An archive is a balrogg archive whose
    own header records the length and CRC-32C of its n bytes; k is the
    memory in KiB its coding took, archive and bytes included, which the
    decoder budgets for.

    The encoder finds files by their structure: Ogg pages whose CRCs hold,
    from a first page that begins Vorbis or Opus, through chained links of
    the same codec; MP3 frames that agree with each other, with their ID3
    and APE tags; module headers whose tables give the module's extent;
    Matroska and WebM elements, walked as they go by, which the Vorbis or
    Opus track's headers must be found among within 32 MiB.  A file it
    finds (512 bytes to 256 MiB) is coded and kept raw unless the archive
    is smaller, and for Ogg, MP3 and Matroska also smaller than the bytes
    of the file that do not repeat earlier ones, which a dictionary coder
    behind the filter would otherwise take.  A Matroska file of any length
    is coded in pieces of about 16 MiB, each a record.  Raw runs are cut
    every MiB.  What is coded depends only on the bytes and the memory
    budget given, not on how the bytes are fed or on the thread count, so
    the stream is the same for any of them.

    Memory: one budget for the whole coder.  Without one given it is 192
    MiB a thread, at least 512 MiB and at most 8 GiB, but no more than
    half the machine's memory; it then only spaces the jobs out, and a
    file is coded when its coding fits in 1 GiB (768 MiB on 32-bit
    systems).  Given one, a file is coded when its coding fits in three
    quarters of it and is at most an eighth of it long, so Matroska needs
    256 MiB.  The input window counts against the budget; a quarter holds
    the records in flight (at most 512 MiB); jobs reserve what their kind
    of file was measured to take and wait for room, and one that takes
    more than it reserved runs again alone, which changes when it runs but
    never what it writes.  The decoder reserves what each record says its
    coding took, less the archive it holds, runs fewer jobs at once to
    fit, and runs one larger than the budget alone, so it never refuses a
    stream for memory.  */

#ifndef BLR_FRAME_H
#define BLR_FRAME_H

#include <stddef.h>
#include <stdint.h>

#define BLRF_VERSION 0

enum {
  BLRF_OK = 0,
  BLRF_EDATA = 1,     /* the decoder's input is damaged or not a frame */
  BLRF_EWRITE = 2,    /* the write callback failed */
  BLRF_EMEM = 3,      /* out of memory */
  BLRF_EUSAGE = 4
};

/*  Takes n bytes of output; returns 0, or nonzero to stop.  */
typedef int (* blrf_write_fn)(void * ctx, const void * p, size_t n);

typedef struct blrf blrf;

typedef struct {
  int level;          /* balrogg effort, 1 to 20 */
  int threads;        /* coding threads; 1 codes on the caller's thread */
  size_t memory_mib;  /* the coder's memory budget in MiB; 0 for the default */
  size_t reserve_kib; /* for tests: what every job reserves, in KiB; 0 for
                         the measured figure */
} blrf_options;

void blrf_options_default(blrf_options * o);

/*  enc: 1 to encode, 0 to decode.  NULL when out of memory.  */
blrf * blrf_new(int enc, const blrf_options * o, blrf_write_fn wr, void * ctx);
/*  Feed input; returns BLRF_OK or the first error, after which every call
    returns it again.  */
int blrf_put(blrf * f, const void * p, size_t n);
/*  The input is complete: code and write what is left.  */
int blrf_end(blrf * f);
const char * blrf_message(const blrf * f);
/*  The memory budget in bytes.  */
size_t blrf_budget(const blrf * f);
/*  Bytes in and out so far, and the files coded and kept raw.  */
void blrf_stats(const blrf * f, uint64_t * in, uint64_t * out,
              unsigned long * coded, unsigned long * raw);
/*  The jobs that took more than they reserved and ran again alone.  */
unsigned long blrf_again(const blrf * f);
void blrf_free(blrf * f);

#endif

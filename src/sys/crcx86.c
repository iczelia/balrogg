/*  Copyright (C) 2026-2027 Kamila Szewczyk

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, version 3.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <http://www.gnu.org/licenses/>.  */

#include "sys/crc.h"
#include <nmmintrin.h>

#if defined(__x86_64__)
typedef uint64_t crc_w;
#define CRC_W 8
static INLINE crc_w step(crc_w c, const u8 * p) {
  uint64_t w;  memcpy(&w, p, 8);  return _mm_crc32_u64(c, w);
}
#else
typedef u32 crc_w;
#define CRC_W 4
static INLINE crc_w step(crc_w c, const u8 * p) {
  u32 w;  memcpy(&w, p, 4);  return _mm_crc32_u32(c, w);
}
#endif

#define CRC_FN crc32c_sse42
#define CRC_BYTE _mm_crc32_u8
#include "sys/crchw.h"

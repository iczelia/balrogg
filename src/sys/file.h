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

#ifndef BLR_FILE_H
#define BLR_FILE_H
#include "sys/common.h"
#include "sys/map.h"

#define BLR_IO_CHUNK ((sz) 1 << 20)
typedef struct { sz off, len; } bf_extent;
typedef struct blr_file {
  void * handle;
  const u8 * memory;
  u8 * buf;
  sz len, at, used;
  int writable, dirty, live;
  blr_map map;
  sz disklen;
  int nomap, pipe;
  u8 * heap;  sz hcap;
  struct blr_file * parent;
  struct blr_vfile * vf;
  bf_extent * ext;
  sz next, cext;
  sz * xs;
  u32 stream;
  sz cap;
  struct blr_file * more;
  char * tmp;
  int seq;
} blr_file;

blr_file * bf_open(const char * path, int write);
blr_file * bf_stream(blr_file * parent, u32 id);
blr_file * bf_view(blr_file * parent);
blr_file * bf_splice(blr_file * parent);
void bf_splice_add(blr_file * f, sz off, sz len);
void bf_splice_more(blr_file * f, blr_file * more);
blr_file * bf_memory(const u8 * data, sz len);
void bf_sequential(blr_file * f);
blr_file * bf_heap(void);

void bf_extent_add(blr_file * f, sz off, sz len);
void bf_cap(blr_file * f, sz len);
void bf_resize(blr_file * f, sz len);
void bf_dropcache(blr_file * f);
void bf_move(blr_file * f, sz to, sz from, sz n);
void bf_close(blr_file * f);
/*  A file for an operation's own bytes: in memory when the output named is
    or none is named,
    else a new file beside that output, or in the temporary directory when the
    output is a pipe or a device. It is removed when it is closed, when the
    operation fails and on a signal.  */
blr_file * bf_scratch(const char * out);
/*  Whether an output takes its bytes only in order: a pipe or a device.  */
int bf_inorder(const blr_file * f);
/*  Create path if it does not exist: 1, 0 if it exists, -1 on an error.  */
int bf_create_new(const char * path);
void bf_flush(blr_file * f);
void bf_window(blr_file * f, sz at);
void bf_read(blr_file * f, sz at, void * out, sz n);
void bf_write(blr_file * f, sz at, const void * in, sz n);
void bf_copy(blr_file * to, blr_file * from, sz at, sz n);
void bf_readmeta(blr_file * f, sz at, void * out, sz n);
void bf_doom(const char * path);
void bf_doomed_remove(void);
#ifndef BLR_WIN32
void bf_doomed_unlink(void);
#endif
void bf_doom_made(void);
void bf_doom_sweep(void);
void bf_doom_temp(const char * path, int on);
FILE * bf_fopen(const char * path, const char * mode);
int bf_fclose(FILE * f);
sz bf_fwrite(const void * p, sz n, FILE * f);
int bf_special(const char * path);
int bf_virtual(const char * path);
int bf_peek(const char * path, u8 * b, sz max, uint64_t * size);
int bf_crc_path(const char * path, u32 * crc);
int bf_crc_output(u32 * crc);

static INLINE u8 bf_get(blr_file * f, sz at) {
  FATAL_IF_HOT(at >= f->len)("file read beyond end");
  if (f->memory) return f->memory[at];
  if (!f->live || at < f->at || at - f->at >= f->used) bf_window(f, at);
  return f->buf[at - f->at];
}
static INLINE void bf_put(blr_file * f, u8 b) {
  FATAL_IF_HOT(f->len == SIZE_MAX)("file is too large");
  if (!f->live || f->len - f->at >= BLR_IO_CHUNK) bf_window(f, f->len);
  f->buf[f->used++] = b;  f->len++;  f->dirty = 1;
}

#endif

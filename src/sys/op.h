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

/*  An operation: one encode or decode and everything it owns.  Each thread
    has a current operation; outside of one it is the process-wide default,
    whose errors print and exit as a command-line program's do.  Inside an
    operation run by blr_op_run, an error unwinds to the runner, and the
    operation's heap blocks, region, mappings and open files are released
    in one sweep, so no code path needs its own cleanup on failure.  */

#ifndef BLR_OP_H
#define BLR_OP_H
#include "sys/common.h"

#if defined(BLR_THREADS) && defined(__GNUC__)
#define BLR_TLS __thread
#elif defined(BLR_THREADS) && defined(_MSC_VER)
#define BLR_TLS __declspec(thread)
#else
#define BLR_TLS
#endif

/*  GCC's builtins need no C library, which the freestanding Windows runtime
    lacks; they must not be called from the function that set the buffer.  */
#if defined(_WIN32) && defined(__GNUC__)
typedef void * blr_jmp[5];
#define BLR_SETJMP(b) __builtin_setjmp(b)
#define BLR_LONGJMP(b) __builtin_longjmp(b, 1)
#else
#include <setjmp.h>
typedef jmp_buf blr_jmp;
#define BLR_SETJMP(b) setjmp(b)
#define BLR_LONGJMP(b) longjmp(b, 1)
#endif

/*  Per-operation state slots of the codecs, created on first use.  */
enum {
  BLR_ST_FILE, BLR_ST_OPUS, BLR_ST_OREC, BLR_ST_MP3, BLR_ST_VORBIS, BLR_ST_N
};

typedef struct blr_res { int kind;  void * p;  sz n; } blr_res;
enum { BR_MAP = 1, BR_AMAP, BR_FILE, BR_STDIO };

typedef struct blr_xh blr_xh;
typedef struct rg_st rg_st;
typedef void (* blr_say_fn)(void * ctx, const char * msg);

#define BLR_MSGLEN 4096

/*  A file that lives in memory for one operation: codecs open it by its
    name like any path.  An input holds its bytes; an output gets the bytes
    written to it each time it is closed.  */
typedef struct blr_vfile {
  const char * name;
  const u8 * data;  sz len;
  int out;
  u8 * buf;
} blr_vfile;

typedef struct blr_op {
  struct blr_op * up;
  blr_jmp * jb;
  int code;
  char msg[BLR_MSGLEN];
  blr_say_fn say;  void * sayc;
  sz cap, used, peak;
  blr_xh * heap;
  rg_st * rg;
  blr_res * res;  sz nres, cres;
  int no_mmap;
  void * st[BLR_ST_N];
  u32 sum;
  blr_vfile * vf;  int nvf;
  int oom;
} blr_op;

extern BLR_TLS blr_op * blr_cur_op;
extern blr_op blr_op0;

static INLINE blr_op * blr_op_cur(void) { return blr_cur_op; }

/*  Set up an operation with a memory cap in bytes (0: none), run fn(arg) in
    it, and release everything it holds.  Returns fn's value, or the code of
    the error that stopped it; the message stays in o->msg until the
    operation is freed.  */
void blr_op_init(blr_op * o, sz cap);
int blr_op_run(blr_op * o, int (* fn)(void *), void * arg);
void blr_op_free(blr_op * o);

/*  The operation's slot k, zeroed and set up by init on first use.  */
void * blr_st(int k, sz n, void (* init)(void *));

void blr_res_add(int kind, void * p, sz n);
int blr_res_del(int kind, void * p);
void blr_res_sweep(blr_op * o);

/*  Charge or refund n bytes against the operation's cap.  */
void blr_charge(sz n);
void blr_refund(sz n);
NORETURN void blr_oom(sz n);

/*  A message that does not stop the operation: printed by the default
    operation, passed to the runner's callback otherwise, and kept as the
    operation's message if it is the first.  */
void blr_say(const char * fmt, ...) BLR_PRINTF(1, 2);

/*  The operation's memory file of that name, or NULL.  */
blr_vfile * blr_vfind(const char * path);
/*  Keep a copy of n bytes as the contents of output v.  */
void blr_vset(blr_vfile * v, u8 * owned, sz n);

FILE * blr_fopen(const char * path, const char * mode);
int blr_fclose(FILE * f);

/*  One-time set up of every table the codecs share; safe from any thread.  */
void blr_init(void);
const char * blr_init_error(void);

#endif

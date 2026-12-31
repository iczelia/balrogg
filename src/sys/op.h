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

enum {
  BLR_ST_FILE, BLR_ST_OPUS, BLR_ST_OREC, BLR_ST_MP3, BLR_ST_VORBIS, BLR_ST_N
};

typedef struct blr_res { int kind;  void * p;  sz n; } blr_res;
enum { BR_MAP = 1, BR_AMAP, BR_FILE, BR_STDIO, BR_TEMP };

typedef struct blr_xh blr_xh;
typedef struct rg_st rg_st;
typedef void (* blr_say_fn)(void * ctx, const char * msg);

#define BLR_MSGLEN 4096

enum { FM_TIME = 1, FM_MODE = 2, FM_OWNER = 4, FM_ALL = 7 };
typedef struct { unsigned has;  int64_t sec;  u32 nsec, mode, uid, gid; } fmeta;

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
  int oom, nest;
  sz top;
  fmeta meta;
} blr_op;

extern BLR_TLS blr_op * blr_cur_op;
extern blr_op blr_op0;

static INLINE blr_op * blr_op_cur(void) { return blr_cur_op; }

void blr_op_init(blr_op * o, sz cap);
int blr_op_run(blr_op * o, int (* fn)(void *), void * arg);
void blr_op_free(blr_op * o);

void * blr_st(int k, sz n, void (* init)(void *));

void blr_res_add(int kind, void * p, sz n);
int blr_res_del(int kind, void * p);
void blr_res_sweep(blr_op * o);

void blr_charge(sz n);
void blr_refund(sz n);
NORETURN void blr_oom(sz n);

void blr_say(const char * fmt, ...) BLR_PRINTF(1, 2);

blr_vfile * blr_vfind(const char * path);
void blr_vset(blr_vfile * v, u8 * owned, sz n);

FILE * blr_fopen(const char * path, const char * mode);
int blr_fclose(FILE * f);

void blr_init(void);
const char * blr_init_error(void);

#endif

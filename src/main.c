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

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif
#include "sys/yarg.h"
#include "vorbis/vorbis.h"
#include "fmt/arc.h"
#include "fmt/ogg.h"
#include "opus/opus.h"
#include "mp3/mp3.h"
#include "mod/mod.h"
#include "it/it.h"
#include "sys/cpu.h"
#include "sys/crc.h"
#include "sys/prof.h"
#include "sys/op.h"

#include <errno.h>
#include <limits.h>
#include <signal.h>
#include <time.h>
#ifdef BLR_WIN32
#include "sys/win32.h"
#else
#include <fcntl.h>
#include <sys/stat.h>
#endif
#ifdef HAVE_UNISTD_H
#include <unistd.h>
#endif
#ifdef HAVE_SYS_WAIT_H
#include <sys/wait.h>
#endif
#ifdef HAVE_SCHED_GETAFFINITY
#include <sched.h>
#endif

#if defined(BLR_WIN_CRT)
int blr_main(int argc, char ** argv);
#define main blr_main
#endif

#define BLR_DEFLEV 8

static void banner(FILE * to) {
  fprintf(to,
    "balrogg " PACKAGE_VERSION " -- demonically compacting audio recompressor\n"
    "Written by Kamila Szewczyk <k@iczelia.net>.\n"
    "License GNU GPL version 3.\n");
}

static void usage(FILE * to) {
  banner(to);
  fprintf(to,
    "\n"
    "usage: balrogg [-1..-%d] e IN OUT      compress Ogg/MP3/MOD/IT/S3M/XM\n"
    "       balrogg d IN OUT                expand archive to OUT\n"
    "       balrogg [-1..-%d] -b e|d FILE... process files in parallel\n"
    "       balrogg -h | -v\n"
    "\n"
    "  -1 .. -%-6d effort: each level is slower and smaller than the one\n"
    "                below it; -%d is the default; decoding needs no level\n"
    "  -b, --batch   process every remaining path\n"
    "  -f, --force   replace outputs that exist\n"
    "  -j, --jobs=N  process N files at once\n"
    "  -p, --progress show tuning and codec progress on stderr\n"
    "  --progress-lines write progress as separate log lines\n"
    "  --no-mmap     use heap arenas and buffered file I/O\n"
    "  -h, --help    show help        -v, --version   show version\n"
    "\n"
    "Exit codes  0 success, 1 refused input, 2 usage, 3 I/O error,\n"
    "4 internal error.\n", BLR_NLEV, BLR_NLEV, BLR_NLEV, BLR_DEFLEV);
}

static void version(void) {
  banner(stdout);
  printf("Build host %s.\n", BLR_HOST_TRIPLE);
  printf("Copyright (C) 2022-2026 Kamila Szewczyk.\n"
         "This is free software: you are free to change and redistribute it.\n"
         "There is NO WARRANTY, to the extent permitted by law.\n");
  printf("Ogg Opus mode: %s\n", opus_mode_version());
  printf("SIMD: %s built, %s dispatched\n", blr_simd_built(),
         cm_dispatched());
  printf("CRC-32C: %s\n", crc32c_dispatched());
}

static void simd_check(void) {
  const char * e = blr_init_error();
  if (e) FATAL_CODE(BLR_EXIT_USAGE, "%s", e);
}

static int peek(const char * path, u8 * b, int max) {
  sz n;
  int bad;
  FILE * f = fopen(path, "rb");
  if (!f) return -1;
  n = fread(b, 1, (sz) max, f);
  bad = ferror(f);
  if (fclose(f)) bad = 1;
  if (bad) return -2;
  return (int) n;
}

enum {
  F_READ = -2, F_BAD = -1, F_UNKNOWN = 0, F_VORBIS = 1, F_OPUS = 2, F_MP3 = 3,
  F_MOD = 4, F_IT = 5, F_S3M = 6, F_XM = 7
};

#define BLR_MP3_PEEK (1 << 20)

static int sniff_mp3(const char * path) {
  u8 * b = xmalloc(BLR_MP3_PEEK);
  int n = peek(path, b, BLR_MP3_PEEK),
      r = n > 0 && mp3_sniff(b, (sz) n, n < BLR_MP3_PEEK);
  xfree(b);
  return r ? F_MP3 : F_UNKNOWN;
}

static int sniff_ogg(const char * path) {
  blr_file * f = bf_open(path, 0);
  sz head;
  int k = ogg_probe(f, &head);
  bf_close(f);
  return k == OGG_VORBIS ? F_VORBIS : k == OGG_OPUS ? F_OPUS : F_UNKNOWN;
}

static int sniff(const char * path) {
  u8 b[512];
  int n = peek(path, b, (int) sizeof b), k;
  if (n < 0) return n;
  if (n >= OGG_HDRMIN && !memcmp(b, "OggS", 4)) return sniff_ogg(path);
  k = it_sniff(path);
  if (k) return k == IT_FS3M ? F_S3M : k == IT_FXM ? F_XM : F_IT;
  if (mod_sniff(path)) return F_MOD;
  k = n >= OGG_HDRMIN ? sniff_ogg(path) : F_UNKNOWN;
  return k ? k : sniff_mp3(path);
}

static int arc_is_opus(const char * path) {
  u8 b[ARC_HDRLEN];
  int n = peek(path, b, (int) sizeof b);
  return n >= (int) ARC_HDRLEN && arc_is(b, (sz) n) &&
         b[ARC_MAGLEN + 1] & ARC_KOPUS;
}

typedef unsigned long long bytes_t;

#if defined(BLR_WIN32)

typedef struct { DWORD vol, hi, lo; } fid;

static int file_id(const char * path, fid * id) {
  BY_HANDLE_FILE_INFORMATION x;
  HANDLE h = blr_win_open(path, GENERIC_READ,
                          FILE_SHARE_READ | FILE_SHARE_WRITE, OPEN_EXISTING,
                          FILE_FLAG_BACKUP_SEMANTICS);
  int ok;
  if (h == INVALID_HANDLE_VALUE) return 0;
  ok = GetFileInformationByHandle(h, &x);
  CloseHandle(h);
  if (!ok) return 0;
  id->vol = x.dwVolumeSerialNumber;
  id->hi = x.nFileIndexHigh;  id->lo = x.nFileIndexLow;
  return 1;
}

static int fid_cmp(const fid * a, const fid * b) {
  if (a->vol != b->vol) return a->vol < b->vol ? -1 : 1;
  if (a->hi != b->hi) return a->hi < b->hi ? -1 : 1;
  return a->lo < b->lo ? -1 : a->lo > b->lo;
}

static bytes_t file_size(const char * path) {
  DWORD lo, hi = 0, error, attr = blr_win_attrs(path);
  HANDLE h;
  if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_DIRECTORY))
    return 0;
  h = blr_win_open(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                   OPEN_EXISTING, 0);
  if (h == INVALID_HANDLE_VALUE) return 0;
  SetLastError(NO_ERROR);
  lo = GetFileSize(h, &hi);
  error = GetLastError();
  CloseHandle(h);
  if (lo == INVALID_FILE_SIZE && error != NO_ERROR) return 0;
  return ((bytes_t) hi << 32) | lo;
}

#else

typedef struct { dev_t dev;  ino_t ino; } fid;

static int file_id(const char * path, fid * id) {
  struct stat st;
  if (stat(path, &st)) return 0;
  id->dev = st.st_dev;  id->ino = st.st_ino;
  return 1;
}

static int fid_cmp(const fid * a, const fid * b) {
  if (a->dev != b->dev) return a->dev < b->dev ? -1 : 1;
  return a->ino < b->ino ? -1 : a->ino > b->ino;
}

static bytes_t file_size(const char * path) {
  struct stat st;
  if (stat(path, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0) return 0;
  return (bytes_t) st.st_size;
}

#endif

static const char * base_of(const char * p) {
  const char * b = p;
  for (; *p; p++)
    if (*p == '/'
#if defined(BLR_WIN32) || defined(BLR_DOS)
        || *p == '\\' || *p == ':'
#endif
       ) b = p + 1;
  return b;
}

static int same_file(const char * a, const char * b) {
  fid x, y;
  if (!strcmp(a, b)) return 1;
  return file_id(a, &x) && file_id(b, &y) && !fid_cmp(&x, &y);
}

static int level_acm(int level) {
  int i, acm = 0;
  Fi(VC_N, acm |= vb_config_acm(vb_level_cfg(level, i)));
  Fi(OC_N, acm |= opus_config_acm(opus_level_cfg(level, i)));
  return acm;
}

static int code_one(int enc, const char * in, const char * out,
                    int level);

static int store_larger(const char * in, const char * out) {
  bytes_t n = file_size(in), m = file_size(out);
  if (!n || m <= n + ARC_OGGHDR || bf_special(out)) return BLR_EXIT_OK;
  return arc_store(in, out);
}

static int arc_stored(const char * path) {
  u8 b[ARC_HDRLEN];
  int n = peek(path, b, (int) sizeof b);
  return n >= (int) ARC_HDRLEN && arc_is_stored(b, (sz) n);
}

static int check_sum(const char * in, const char * out) {
  u8 h[MAX(ARC_OGGHDR, ARC_MP3HDR + ARC_SUMLEN)];
  u32 want, got;
  int n = peek(in, h, (int) sizeof h), streamed = 0;
  if (n < 0 || !arc_sum_peek(h, (sz) n, &want)) {
    fprintf(stderr, "balrogg: %s: the archive header is truncated\n", in);
    return BLR_EXIT_REFUSED;
  }
  if (!bf_crc_path(out, &got)) {
    if (!bf_crc_output(&got)) {
      fprintf(stderr,
              "balrogg: %s: the output cannot be read back to check it\n", out);
      return BLR_EXIT_IO;
    }
    streamed = 1;
  }
  if (got == want) return BLR_EXIT_OK;
  if (streamed)
    fprintf(stderr, "balrogg: %s: checksum mismatch: "
                    "the archive is damaged and %s is wrong\n", in, out);
  else
    fprintf(stderr, "balrogg: %s: checksum mismatch: the archive is damaged\n", in);
  return BLR_EXIT_REFUSED;
}

/*  Write regular outputs to an exclusive temporary, then rename after
    verification. Clean up on failure or signals. Write devices and pipes directly.  */
static int blr_force;
static char * volatile live_tmp;

static int exists(const char * path) {
#if defined(BLR_WIN32)
  return blr_win_attrs(path) != INVALID_FILE_ATTRIBUTES;
#elif defined(BLR_DOS)
  struct stat st;
  return !stat(path, &st);
#else
  struct stat st;
  return !lstat(path, &st);
#endif
}

static void tmp_drop(void) {
  char * t = live_tmp;
  live_tmp = NULL;
  if (t) { remove(t);  xfree(t); }
}

#if defined(BLR_WIN32)
static BOOL WINAPI on_ctrl(DWORD ev) {
  char * t = live_tmp;
  (void) ev;
  bf_doomed_remove();
  if (t) remove(t);
  ExitProcess(0xC000013AUL);
  return TRUE;
}
#else
static void on_signal(int sig) {
  char * t = live_tmp;
  if (t) unlink(t);
  bf_doomed_unlink();
  signal(sig, SIG_DFL);
  raise(sig);
}
#endif

static void tmp_hooks(void) {
#if defined(BLR_WIN32)
  SetConsoleCtrlHandler(on_ctrl, TRUE);
#else
  signal(SIGINT, on_signal);  signal(SIGTERM, on_signal);
#ifdef SIGHUP
  signal(SIGHUP, on_signal);
#endif
#endif
}

/*  Only a starting point: the temporary is created exclusively and the
    name retried, so no clock is needed (none is in the Windows runtime).  */
static unsigned long tmp_seed(const char * out) {
  unsigned long s = (unsigned long) (size_t) &out * 2654435761UL;
  while (*out) s = (s ^ (unsigned char) *out++) * 16777619UL;
#if defined(BLR_WIN32) && !defined(BLR_WIN_LEGACY)
  s ^= (unsigned long) GetCurrentProcessId();
#elif !defined(BLR_WIN32) && !defined(BLR_DOS)
  s ^= (unsigned long) getpid() << 8;
#endif
  return s;
}

static int tmp_make(const char * path) {
#if defined(BLR_WIN32)
  HANDLE h = blr_win_open(path, GENERIC_WRITE, 0, CREATE_NEW,
                          FILE_ATTRIBUTE_NORMAL);
  if (h == INVALID_HANDLE_VALUE)
    return GetLastError() == ERROR_FILE_EXISTS ? 0 : -1;
  CloseHandle(h);
  return 1;
#else
  int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0666);
  if (fd < 0) return errno == EEXIST ? 0 : -1;
  close(fd);
  return 1;
#endif
}

static char * tmp_open(const char * out) {
  static unsigned long k;
  const char * base = base_of(out);
  sz dn = (sz) (base - out);
  char * t = xmalloc(dn + strlen(base) + 24);
  int i, r;
  if (!k) k = tmp_seed(out);
  memcpy(t, out, dn);
  for (i = 0; i < 64; i++) {
    k = k * 1103515245UL + 12345;
#if defined(BLR_DOS)
    sprintf(t + dn, "blr%05lu.tmp", (k >> 8) % 100000);
#else
    sprintf(t + dn, ".%s.blr-tmp.%06lx", base, (k >> 8) & 0xFFFFFF);
#endif
    if ((r = tmp_make(t)) > 0) return t;
    if (r < 0) break;
  }
  xfree(t);
  return NULL;
}

static void sync_dir(const char * out) {
#if !defined(BLR_WIN32) && !defined(BLR_DOS) && defined(HAVE_FSYNC)
  const char * base = base_of(out);
  sz dn = (sz) (base - out);
  char * d = xmalloc(dn + 2);
  int fd;
  memcpy(d, out, dn);  strcpy(d + dn, ".");
  fd = open(d, O_RDONLY);
  xfree(d);
  if (fd < 0) return;
  while (fsync(fd) && errno == EINTR);
  close(fd);
#else
  (void) out;
#endif
}

/*  0 when the temporary now has the real name, 1 when an output
    appeared meanwhile and -f was not given, -1 on an error.  */
static int tmp_commit(const char * t, const char * out) {
#if defined(BLR_WIN32) && defined(BLR_WIN_LEGACY)
  if (MoveFileA(t, out)) return 0;
  if (GetFileAttributesA(out) == INVALID_FILE_ATTRIBUTES) return -1;
  if (!blr_force) return 1;
  return DeleteFileA(out) && MoveFileA(t, out) ? 0 : -1;
#elif defined(BLR_WIN32)
  wchar_t * a = blr_win_path(t), * b = blr_win_path(out);
  BOOL ok = a && b && MoveFileExW(a, b, MOVEFILE_WRITE_THROUGH |
                                  (blr_force ? MOVEFILE_REPLACE_EXISTING : 0));
  DWORD e = GetLastError();
  free(a);  free(b);
  if (ok) return 0;
  return e == ERROR_ALREADY_EXISTS || e == ERROR_FILE_EXISTS ? 1 : -1;
#elif defined(BLR_DOS)
  if (exists(out)) {
    if (!blr_force) return 1;
    if (remove(out)) return -1;
  }
  return rename(t, out) ? -1 : 0;
#else
  if (!blr_force) {
    if (!link(t, out)) { unlink(t);  sync_dir(out);  return 0; }
    if (errno == EEXIST) return 1;
    if (exists(out)) return 1;
  }
  if (rename(t, out)) return -1;
  sync_dir(out);
  return 0;
#endif
}

typedef struct { int enc, level, own;  const char * in, * out; } one_job;

static int one_body(void * p) {
  const one_job * j = p;
  int rc;
  bf_doom(j->out);
  if (j->own) bf_doom_made();
  arc_sum_set(0);
  rc = code_one(j->enc, j->in, j->out, j->level);
  if (!rc && j->enc) rc = store_larger(j->in, j->out);
  if (!rc && !j->enc) rc = check_sum(j->in, j->out);
  if (rc) bf_doomed_remove();
  bf_doom(NULL);
  return rc;
}

static void cli_say(void * ctx, const char * msg) {
  (void) ctx;
  blr_progress_cancel();
  fprintf(stderr, "balrogg: %s\n", msg);
}

/*  own: to is a temporary balrogg made, removed on any failure, also a
    fatal one before the codec opens it.  Each file is an operation of its
    own, so an error ends the file and not the process.  */
static int run_one(int enc, const char * in, const char * to,
                   int level, int own) {
  blr_op o;
  one_job j;
  int rc;
  j.enc = enc;  j.level = level;  j.own = own;  j.in = in;  j.out = to;
  blr_op_init(&o, blr_op0.cap);  o.say = cli_say;
  rc = blr_op_run(&o, one_body, &j);
  blr_op_free(&o);
  return rc;
}

static int do_one(int enc, const char * in, const char * out,
                  int level) {
  char * t;
  int rc;
  if (same_file(in, out)) {
    fprintf(stderr, "balrogg: %s is both input and output\n", in);
    return BLR_EXIT_IO;
  }
  if (bf_special(out)) return run_one(enc, in, out, level, 0);
  if (!blr_force && exists(out)) {
    fprintf(stderr, "balrogg: %s exists; use -f to replace it\n", out);
    return BLR_EXIT_IO;
  }
  if (!(t = tmp_open(out))) {
    fprintf(stderr, "balrogg: cannot create a temporary file beside %s\n",
            out);
    return BLR_EXIT_IO;
  }
  live_tmp = t;
  rc = run_one(enc, in, t, level, 1);
  if (!rc) {
    int c = tmp_commit(t, out);
    if (c > 0)
      fprintf(stderr, "balrogg: %s exists; use -f to replace it\n", out);
    else if (c < 0)
      fprintf(stderr, "balrogg: cannot rename the output to %s\n", out);
    if (c) rc = BLR_EXIT_IO;
  }
  tmp_drop();
  return rc;
}

static int code_one(int enc, const char * in, const char * out,
                    int level) {
  int kind;
  u32 crc;
  if (!enc) {
    if (arc_stored(in)) return arc_unstore(in, out);
    if (arc_is_opus(in)) return opus_unpack(in, out);
    if (mp3_is_archive(in)) return mp3_unpack(in, out);
    if (mod_is_archive(in)) return mod_unpack(in, out);
    if (it_is_archive(in)) return it_unpack(in, out);
    vb_unpack(in, out);  return BLR_EXIT_OK;
  }
  kind = sniff(in);
  if (kind > F_UNKNOWN) {
    if (!bf_crc_path(in, &crc)) {
      fprintf(stderr, "balrogg: %s is not a regular file\n", in);
      return BLR_EXIT_IO;
    }
    arc_sum_set(crc);
  }
  switch (kind) {
  case F_OPUS:
    { int cfg[OC_N], i;
      Fi(OC_N, cfg[i] = opus_level_cfg(level, i));
      return opus_pack_classed(in, out, cfg); }
  case F_MP3:
    return mp3_pack(in, out, mp3_level_cfg(level));
  case F_MOD:
    return mod_pack(in, out, mod_level_cfg(level), mod_level_scfg(level));
  case F_IT:
  case F_S3M:
  case F_XM:
    { it_cfg c;
      int f = kind == F_S3M ? IT_FS3M : kind == F_XM ? IT_FXM : IT_FIT;
      it_level(level, f, &c);
      return it_pack(in, out, &c, f); }
  case F_UNKNOWN:
    fprintf(stderr, "balrogg: %s is not Ogg Vorbis, Ogg Opus, MP3, MOD, IT, "
            "S3M or XM\n", in);
    return BLR_EXIT_REFUSED;
  case F_BAD:
    fprintf(stderr, "balrogg: cannot open %s\n", in);
    return BLR_EXIT_IO;
  case F_READ:
    fprintf(stderr, "balrogg: cannot read %s\n", in);
    return BLR_EXIT_IO;
  case F_VORBIS:
    vb_pack(in, out, vb_level_cfg(level, vb_classify(in)));
    return BLR_EXIT_OK;
  }
  return BLR_EXIT_INTERNAL;
}

#define BLR_JOB_FIXED (72UL << 20)
#define BLR_JOB_ACM   (512UL << 20)
static int blr_acm;

static long blr_cores(void) {
#if defined(BLR_WIN32)
  SYSTEM_INFO si;
  GetSystemInfo(&si);
  return si.dwNumberOfProcessors > 0 ? (long) si.dwNumberOfProcessors : 1;
#elif defined(BLR_DOS)
  return 1;
#elif defined(HAVE_SYSCONF) && defined(_SC_NPROCESSORS_ONLN)
  long n;
#if defined(HAVE_SCHED_GETAFFINITY) && defined(CPU_COUNT)
  cpu_set_t cs;
  if (!sched_getaffinity(0, sizeof cs, &cs) && CPU_COUNT(&cs) > 0)
    return (long) CPU_COUNT(&cs);
#endif
  n = sysconf(_SC_NPROCESSORS_ONLN);
  return n > 0 ? n : 1;
#else
  return 1;
#endif
}

static bytes_t blr_avail(void) {
#if defined(BLR_WIN_LEGACY)
  MEMORYSTATUS ms;
  ms.dwLength = sizeof ms;
  GlobalMemoryStatus(&ms);
  return (bytes_t) ms.dwAvailPhys;
#elif defined(BLR_WIN32)
  MEMORYSTATUSEX ms;
  ms.dwLength = sizeof ms;
  if (GlobalMemoryStatusEx(&ms)) return (bytes_t) ms.ullAvailPhys;
  return 0;
#elif defined(BLR_DOS)
  return 0;
#else
  FILE * f = fopen("/proc/meminfo", "r");
  char line[256];
  unsigned long kb = 0;
  if (f) {
    while (fgets(line, (int) sizeof line, f))
      if (!strncmp(line, "MemAvailable:", 13)) {
        kb = strtoul(line + 13, NULL, 10);  break;
      }
    fclose(f);
  }
  if (kb) return (bytes_t) kb * 1024;
#if defined(HAVE_SYSCONF) && defined(_SC_AVPHYS_PAGES) && defined(_SC_PAGESIZE)
  { long p = sysconf(_SC_AVPHYS_PAGES), z = sysconf(_SC_PAGESIZE);
    if (p > 0 && z > 0) return (bytes_t) p * (bytes_t) z; }
#endif
  return 0;
#endif
}

#if defined(BLR_DOS)
static char * out_name(int enc, const char * in) {
  sz n = strlen(in), stem;
  const char * dot = strrchr(in, '.'), * sep = strrchr(in, '/');
  const char * bsep = strrchr(in, '\\');
  char * s;
  FATAL_UNLESS(n <= SIZE_MAX - 5, "path is too long");
  if (bsep && (!sep || bsep > sep)) sep = bsep;
  stem = dot && (!sep || dot > sep) ? (sz) (dot - in) : n;
  s = xmalloc(stem + 5);
  memcpy(s, in, stem);
  strcpy(s + stem, enc ? ".blr" : arc_is_opus(in) ? ".opu"
                  : mp3_is_archive(in) ? ".mp3"
                  : mod_is_archive(in) ? ".mod"
                  : it_is_archive(in) == IT_FS3M ? ".s3m"
                  : it_is_archive(in) == IT_FXM ? ".xm"
                  : it_is_archive(in) ? ".it" : ".ogg");
  return s;
}
#else
static char * out_name(int enc, const char * in) {
  sz n = strlen(in);
  FATAL_UNLESS(n <= SIZE_MAX - 5, "path is too long");
  char * s = xmalloc(n + 5);
  if (enc) { sprintf(s, "%s.blr", in);  return s; }
  strcpy(s, in);
  if (n > 4 && !strcmp(s + n - 4, ".blr")) s[n - 4] = 0;
  else strcat(s, ".out");
  return s;
}
#endif

typedef struct { const char * name;  char * out;  bytes_t size;  int order; } job;

#if defined(BLR_WIN32) || defined(BLR_DOS) || defined(__APPLE__)
#define BLR_FOLDFS 1
#else
#define BLR_FOLDFS 0
#endif

static int fold(int c, int on) {
  return on && c >= 'A' && c <= 'Z' ? c | 0x20 : c;
}

static int name_cmp(const char * a, const char * b, int on) {
  for (; *a && fold((u8) *a, on) == fold((u8) *b, on); a++, b++);
  return fold((u8) *a, on) - fold((u8) *b, on);
}

/*  Match outputs by file identity, or directory identity and name if absent.
    Check case-folded names too (t == 3).  */
enum { K_IN, K_OUT, K_DUP };
typedef struct { int t, role, job;  fid a, b;  const char * s; } bkey;

static int by_key(const void * x, const void * y) {
  const bkey * a = x, * b = y;
  int c;
  if (a->t != b->t) return a->t < b->t ? -1 : 1;
  if (a->t != 2 && (c = fid_cmp(&a->a, &b->a))) return c;
  if (a->t == 3 && (c = fid_cmp(&a->b, &b->b))) return c;
  return a->s ? name_cmp(a->s, b->s, a->t == 3 || BLR_FOLDFS) : 0;
}

static bkey * key_add(bkey * k, int t, int role, int at) {
  memset(k, 0, sizeof *k);
  k->t = t;  k->role = role;  k->job = at;
  return k;
}

static int batch_clash(const job * q, int n) {
  bkey * k = xmalloc((sz) 3 * (sz) n * sizeof *k), * e;
  int * hit = xcalloc((sz) n, sizeof *hit), i, j, m = 0, bad = 0;
  Fi(n,
    const char * out = q[i].out, * base = base_of(out);
    sz dn = (sz) (base - out);
    char * d = xmalloc(dn + 2);
    fid in, oid, dir;
    int hin = file_id(q[i].name, &in), hdir;
    memcpy(d, out, dn);  strcpy(d + dn, ".");
    hdir = file_id(d, &dir);  xfree(d);
    if (hin) key_add(&k[m++], 0, K_IN, i)->a = in;
    if (file_id(out, &oid)) key_add(&k[m++], 0, K_OUT, i)->a = oid;
    else if (hdir) {
      e = key_add(&k[m++], 1, K_OUT, i);  e->a = dir;  e->s = base;
    } else key_add(&k[m++], 2, K_OUT, i)->s = out;
    if (hin && hdir) {
      e = key_add(&k[m++], 3, K_DUP, i);  e->a = in;  e->b = dir;
      e->s = base;
    });
  qsort(k, (sz) m, sizeof *k, by_key);
  for (i = 0; i < m; i = j) {
    int o = -1, x;
    for (j = i; j < m && !by_key(&k[i], &k[j]); j++)
      if (o < 0 && k[j].role != K_IN) o = j;
    if (o < 0) continue;
    for (x = i; x < j; x++) {
      const job * a = &q[k[o].job], * b = &q[k[x].job];
      if (x == o) continue;
      if (k[x].role == K_IN)
        fprintf(stderr, "balrogg: %s would write %s over the input %s\n",
                a->name, a->out, b->name);
      else if (k[o].role == K_DUP && hit[k[o].job] && hit[k[x].job])
        continue;
      else
        fprintf(stderr, "balrogg: %s and %s would both write %s\n",
                b->name, a->name, a->out);
      hit[k[o].job] = hit[k[x].job] = 1;  bad++;
    }
  }
  xfree(k);  xfree(hit);
  return bad;
}

static int by_size_desc(const void * a, const void * b) {
  const job * x = a, * y = b;
  if (x->size != y->size) return x->size < y->size ? 1 : -1;
  return x->order < y->order ? -1 : x->order > y->order;
}

typedef struct {
  const char * self;
  const char * lev;
  int enc, jobs, live, bad, status;
#if defined(BLR_WIN32)
  HANDLE h[MAXIMUM_WAIT_OBJECTS];
#endif
} pool;

static void pool_failed(pool * p, int status) {
  if (!status) return;
  p->bad++;
  if (status < BLR_EXIT_REFUSED || status > BLR_EXIT_INTERNAL)
    status = BLR_EXIT_INTERNAL;
  if (status > p->status) p->status = status;
}

#if defined(BLR_WIN32)

static void pool_reap(pool * p) {
  DWORD i, code;
  i = WaitForMultipleObjects((DWORD) p->live, p->h, FALSE, INFINITE);
  if (i >= (DWORD) p->live) FATAL_CODE(BLR_EXIT_IO, "batch: wait failed");
  if (!GetExitCodeProcess(p->h[i], &code)) pool_failed(p, BLR_EXIT_IO);
  else pool_failed(p, (int) code);
  CloseHandle(p->h[i]);
  p->h[i] = p->h[--p->live];
}

static char * winquote(const char * s) {
  sz n = strlen(s), i, k = 0, bs;
  FATAL_UNLESS(n <= (SIZE_MAX - 3) / 2, "path is too long");
  char * q = xmalloc(2 * n + 3);
  q[k++] = '"';
  Fi(n,
    for (bs = 0; i < n && s[i] == '\\'; i++) bs++;
    if (i == n) { while (bs--) { q[k++] = '\\';  q[k++] = '\\'; }  break; }
    if (s[i] == '"') {
      while (bs--) { q[k++] = '\\';  q[k++] = '\\'; }
      q[k++] = '\\';
    } else while (bs--) q[k++] = '\\';
    q[k++] = s[i]);
  q[k++] = '"';  q[k] = 0;
  return q;
}

static void pool_spawn(pool * p, const char * in, const char * out,
                       int level) {
  char * qin = winquote(in), * qout = winquote(out),
       * qself = winquote(p->self);
  char * cmd = xmalloc(strlen(qself) + strlen(qin) + strlen(qout) +
                       strlen(p->lev) + 80);
  PROCESS_INFORMATION pi;
  BOOL ok;
  if (p->jobs > MAXIMUM_WAIT_OBJECTS) p->jobs = MAXIMUM_WAIT_OBJECTS;
  while (p->live >= p->jobs) pool_reap(p);
  sprintf(cmd, "%s %s %s %s %s -- %s %s %s", qself, p->lev,
          blr_progress_enabled ? "--progress-lines" : "",
          blr_no_mmap ? "--no-mmap" : "", blr_force ? "-f" : "",
          p->enc ? "e" : "d", qin, qout);
  ok = blr_win_spawn(p->self, cmd, &pi);
  xfree(qin);  xfree(qout);  xfree(qself);  xfree(cmd);
  if (!ok) {
    pool_failed(p, do_one(p->enc, in, out, level));
    return;
  }
  CloseHandle(pi.hThread);
  p->h[p->live++] = pi.hProcess;
}

#elif defined(HAVE_FORK) && defined(HAVE_WAITPID) && !defined(BLR_DOS)

static void pool_reap(pool * p) {
  int st;
  pid_t child;
  do child = waitpid(-1, &st, 0);  while (child < 0 && errno == EINTR);
  if (child < 0) FATAL_CODE(BLR_EXIT_IO, "batch: wait failed");
  p->live--;
  pool_failed(p, WIFEXITED(st) ? WEXITSTATUS(st) : BLR_EXIT_INTERNAL);
}

static void pool_spawn(pool * p, const char * in, const char * out,
                       int level) {
  pid_t c;
  while (p->live >= p->jobs) pool_reap(p);
  c = fork();
  if (c < 0) {
    pool_failed(p, do_one(p->enc, in, out, level));
  } else if (!c) {
    int rc = do_one(p->enc, in, out, level);
    _exit(rc);
  } else p->live++;
}

#else

static void pool_reap(pool * p) { p->live = 0; }

static void pool_spawn(pool * p, const char * in, const char * out,
                       int level) {
  pool_failed(p, do_one(p->enc, in, out, level));
}

#endif

static long jobs_for(bytes_t big) {
  bytes_t fixed = BLR_JOB_FIXED + (blr_acm ? BLR_JOB_ACM : 0);
  bytes_t per = big > (ULLONG_MAX - fixed) / 3
                  ? ULLONG_MAX : fixed + 3 * big;
  long n = blr_cores();
  bytes_t avail = blr_avail();
  if (avail && avail / per < (bytes_t) n) n = (long) (avail / per);
  return n < 1 ? 1 : n;
}

static int do_batch(int enc, const char * self, const char * lev,
                    yarg_result * r, int level,
                    int jobs) {
  int n = r->pos_argc - 1, i;
  bytes_t big = 0;
  job * q = xmalloc((sz) (n > 0 ? n : 1) * sizeof *q);
  pool p;
  Fi(n,
    q[i].name = r->pos_args[i + 1];  q[i].out = out_name(enc, q[i].name);
    q[i].order = i;  q[i].size = file_size(q[i].name);
    if (q[i].size > big) big = q[i].size);
  if (batch_clash(q, n)) {
    fprintf(stderr, "balrogg: nothing was written\n");
    Fi(n, xfree(q[i].out));  xfree(q);
    return BLR_EXIT_USAGE;
  }
  qsort(q, (sz) n, sizeof *q, by_size_desc);
  if (!jobs) jobs = (int) jobs_for(big);
  if (jobs < 1) jobs = 1;
  if (jobs > n) jobs = n;
  fprintf(stderr, "balrogg: %d file%s, %d job%s\n",
          n, n == 1 ? "" : "s", jobs, jobs == 1 ? "" : "s");
  p.self = self;  p.lev = lev;  p.enc = enc;  p.jobs = jobs;
  p.live = 0;  p.bad = 0;  p.status = BLR_EXIT_OK;
  Fi(n,
    pool_spawn(&p, q[i].name, q[i].out, level);
    xfree(q[i].out));
  while (p.live > 0) pool_reap(&p);
  xfree(q);
  if (p.bad) fprintf(stderr, "balrogg: %d of %d failed\n", p.bad, n);
  return p.status;
}

static int parse_jobs(const char * s, int * jobs) {
  char * end;
  unsigned long n;
  if (!s || *s < '0' || *s > '9') return 0;
  errno = 0;
  n = strtoul(s, &end, 10);
  if (errno || *end || !n || n > INT_MAX) return 0;
  *jobs = (int) n;
  return 1;
}

int main(int argc, char ** argv) {
  const char * verb, * in = NULL, * out = NULL;
  yarg_options opt[] = {
    { 'h', no_argument, "help" },
    { 'v', no_argument, "version" },
    { 'b', no_argument, "batch" },
    { 'f', no_argument, "force" },
    { 'j', required_argument, "jobs" },
    { 'p', no_argument, "progress" },
    { 256, no_argument, "progress-lines" },
    { 257, no_argument, "no-mmap" },
    { '1', no_argument, NULL }, { '2', no_argument, NULL },
    { '3', no_argument, NULL }, { '4', no_argument, NULL },
    { '5', no_argument, NULL }, { '6', no_argument, NULL },
    { '7', no_argument, NULL }, { '8', no_argument, NULL },
    { '9', no_argument, NULL },
    { 0, no_argument, NULL }
  };
  yarg_settings set;
  yarg_result * r;
  char lev[8];
  int i, k, level = BLR_DEFLEV, np, batch = 0, jobs = 0, rc = 0;

  set.dash_dash = true;
  set.style = YARG_STYLE_UNIX;

  blr_memcap();
  tmp_hooks();
  blr_init();

#ifdef BLR_PROFILE
  { const char * pd = getenv("BLR_PROF_DIR");
    if (pd) { prof_open(pd);  rc_hook_set(prof_hook, NULL);
              atexit(prof_close); } }
#endif

  for (i = k = 1; i < argc; i++) {
    const char * a = argv[i];
    if (!strcmp(a, "--")) { while (i < argc) argv[k++] = argv[i++];  break; }
    if (a[0] == '-' && a[1] >= '0' && a[1] <= '9' &&
        strspn(a + 1, "0123456789") == strlen(a + 1)) {
      level = strlen(a + 1) <= 2 ? atoi(a + 1) : 0;
      if (level < 1 || level > BLR_NLEV) {
        fprintf(stderr, "balrogg: no level %s; levels are -1 to -%d\n", a,
                BLR_NLEV);
        return BLR_EXIT_USAGE;
      }
    } else argv[k++] = argv[i];
  }
  argc = k;

  r = yarg_parse(argc, argv, opt, set);
  if (!r || r->error) {
    if (r) { fprintf(stderr, "balrogg: %s\n", r->error);  yarg_destroy(r); }
    usage(stderr);
    return BLR_EXIT_USAGE;
  }
  Fi(r->argc,
    int c = r->args[i].opt;
    if (c == 'h') { yarg_destroy(r);  usage(stdout);  return BLR_EXIT_OK; }
    if (c == 'v') {
      yarg_destroy(r);  simd_check();  version();  return BLR_EXIT_OK;
    }
    if (c == 'b') batch = 1;
    if (c == 'f') blr_force = 1;
    if (c == 'p') blr_progress_enabled = 1;
    if (c == 256) blr_progress_enabled = 2;
    if (c == 257) blr_no_mmap = 1;
    if (c == 'j') {
      if (!parse_jobs(r->args[i].arg, &jobs)) {
        fprintf(stderr, "balrogg: --jobs requires a positive count\n");
        yarg_destroy(r);  return BLR_EXIT_USAGE;
      }
    }
    if (c >= '1' && c <= '9') level = c - '0');
  np = r->pos_argc;
  if (np < 1) { yarg_destroy(r);  usage(stderr);  return BLR_EXIT_USAGE; }
  verb = r->pos_args[0];
  if (np > 1) in = r->pos_args[1];
  if (np > 2) out = r->pos_args[2];
  np--;

  sprintf(lev, "-%d", level);
  simd_check();
  blr_acm = level_acm(level);

  if (batch) {
    if (blr_progress_enabled) blr_progress_enabled = 2;
    if (np < 1 || (strcmp(verb, "e") && strcmp(verb, "d")))
      { usage(stderr);  rc = BLR_EXIT_USAGE; }
    else {
      const char * self = argv[0];
#if defined(BLR_WIN32)
      char * image = blr_win_image();
      if (image) self = image;
#endif
      rc = do_batch(!strcmp(verb, "e"), self, lev, r, level, jobs);
#if defined(BLR_WIN32)
      xfree(image);
#endif
    }
  }
  else if (strcmp(verb, "e") && strcmp(verb, "d")) {
    fprintf(stderr, "balrogg: unknown command '%s'\n", verb);
    usage(stderr);  rc = BLR_EXIT_USAGE;
  } else if (np == 2) rc = do_one(!strcmp(verb, "e"), in, out, level);
  else {
    fprintf(stderr, "balrogg: '%s' takes an input and an output\n", verb);
    usage(stderr);  rc = BLR_EXIT_USAGE;
  }
  yarg_destroy(r);
  return rc;
}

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

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif
#include "sys/yarg.h"
#include "vorbis/vorbis.h"
#include "opus/opus.h"
#include "sys/cpu.h"
#include "sys/crc.h"
#include "sys/prof.h"
#include "sys/op.h"
#include "sys/file.h"
#include "dispatch.h"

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
#ifdef BLR_DOS
#include <io.h>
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
#if defined(HAVE_GETRUSAGE) && defined(HAVE_SYS_RESOURCE_H) && \
    !defined(BLR_WIN32)
#include <sys/resource.h>
#define BLR_RUSAGE 1
#endif

#if defined(BLR_WIN_CRT)
int blr_main(int argc, char ** argv);
#define main blr_main
#endif

#define BLR_DEFLEV 8

static void usage(FILE * to) {
  fprintf(to,
    "balrogg " PACKAGE_VERSION " -- demonically compacting audio recompressor\n"
    "\n"
    "Usage: balrogg [-1..-%d] e IN OUT      compress IN to OUT; - is stdin or stdout\n"
    "       balrogg d IN OUT                expand IN to OUT\n"
    "       balrogg [-1..-%d] -b e|d FILE... process files in parallel\n"
    "       balrogg -h | -v\n"
    "\n"
    "  -1 .. -%-6d effort: higher levels are slower and compress better;\n"
    "                the default is -%d\n"
    "  --level=N     effort level N, the same as -N\n"
    "  -b, --batch   process every remaining path\n"
    "  -f, --force   overwrite existing outputs\n"
    "  -j, --jobs=N  process N files at once\n"
    "  -n, --no-meta do not store or restore times, modes and owners\n"
    "  -o, --output-dir=DIR  write batch outputs to DIR\n"
    "  -p, --progress show progress on stderr\n"
    "  --progress-lines write progress as log lines\n"
    "  --no-mmap     do not use memory mappings\n"
    "  --verify      decode each new archive to check it\n"
    "  --verbose     print memory estimates, peak memory and times\n"
    "  -h, --help    show help        -v, --version   show version\n"
    "\n"
    "Exit codes  0 success, 1 refused input, 2 usage, 3 I/O error,\n"
    "4 internal error.\n"
    "\n"
    "Report bugs to: " PACKAGE_BUGREPORT "\n"
    "balrogg home page: <" PACKAGE_URL ">\n",
    BLR_NLEV, BLR_NLEV, BLR_NLEV, BLR_DEFLEV);
}

static void version(void) {
  printf("balrogg " PACKAGE_VERSION "\n"
         "Copyright (C) 2026-2027 Kamila Szewczyk.\n"
         "License GPLv3: GNU GPL version 3 <https://gnu.org/licenses/gpl.html>\n"
         "This is free software: you are free to change and redistribute it.\n"
         "There is NO WARRANTY, to the extent permitted by law.\n"
         "\n"
         "Written by Kamila Szewczyk.\n"
         "\n");
  printf("Build host %s.\n", BLR_HOST_TRIPLE);
  printf("Ogg Opus mode: %s\n", opus_mode_version());
  printf("SIMD: %s built, %s dispatched\n", blr_simd_built(),
         cm_dispatched());
  printf("CRC-32C: %s\n", crc32c_dispatched());
}

static void simd_check(void) {
  const char * e = blr_init_error();
  if (e) FATAL_CODE(BLR_EXIT_USAGE, "%s", e);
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

static int is_dir(const char * path) {
#if defined(BLR_WIN32)
  DWORD a = blr_win_attrs(path);
  return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
#else
  struct stat st;
  return !stat(path, &st) && S_ISDIR(st.st_mode);
#endif
}

static char * in_dir(const char * dir, char * name) {
  sz n = strlen(dir), m;
  const char * b = base_of(name);
  int ends = base_of(dir) == dir + n;
  char * s;
  m = strlen(b);
  FATAL_UNLESS(n <= SIZE_MAX - m - 2, "path is too long");
  s = xmalloc(n + m + 2);
  memcpy(s, dir, n);
  if (!ends) s[n++] = '/';
  strcpy(s + n, b);
  xfree(name);
  return s;
}

static int same_file(const char * a, const char * b) {
  fid x, y;
  if (!strcmp(a, b)) return 1;
  return file_id(a, &x) && file_id(b, &y) && !fid_cmp(&x, &y);
}

static int blr_force;
static char * volatile live_tmp, * volatile live_spool;
static volatile sig_atomic_t tmp_busy;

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
  if (t) { remove(t);  live_tmp = NULL;  xfree(t); }
}

#if defined(BLR_WIN32)
static BOOL WINAPI on_ctrl(DWORD ev) {
  char * t;
  (void) ev;
  while (tmp_busy) Sleep(1);
  t = live_tmp;
  bf_doomed_remove();
  if (t) remove(t);
  if ((t = live_spool)) remove(t);
  ExitProcess(0xC000013AUL);
  return TRUE;
}
#else
static volatile sig_atomic_t tmp_sig;

static void on_signal(int sig) {
  char * t = live_tmp;
  if (tmp_busy) { tmp_sig = sig;  signal(sig, on_signal);  return; }
  if (t) unlink(t);
  if ((t = live_spool)) unlink(t);
  bf_doomed_unlink();
  signal(sig, SIG_DFL);
  raise(sig);
}
#endif

#if !defined(BLR_WIN32)
static void hook(int sig) {
  if (signal(sig, SIG_IGN) != SIG_IGN) signal(sig, on_signal);
}
#endif

static void tmp_hooks(void) {
#if defined(BLR_WIN32)
  SetConsoleCtrlHandler(on_ctrl, TRUE);
#else
  hook(SIGINT);  hook(SIGTERM);
#ifdef SIGHUP
  hook(SIGHUP);
#endif
#ifdef SIGPIPE
  hook(SIGPIPE);
#endif
#ifdef SIGXCPU
  hook(SIGXCPU);
#endif
#ifdef SIGXFSZ
  hook(SIGXFSZ);
#endif
#endif
}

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

static char * tmp_open(const char * out, int priv) {
  static unsigned long k;
  const char * base = base_of(out);
  sz dn = (sz) (base - out), bn = strlen(base);
  char * t = xmalloc(dn + bn + 24);
  int i, r;
  if (bn > 200) {
    bn = 200;
    while (bn && ((unsigned char) base[bn] & 0xC0) == 0x80) bn--;
  }
  if (!k) k = tmp_seed(out);
  memcpy(t, out, dn);
  for (i = 0; i < 64; i++) {
    k = k * 1103515245UL + 12345;
#if defined(BLR_DOS)
    snprintf(t + dn, bn + 24, "blr%05lu.tmp", (k >> 8) % 100000);
#else
    snprintf(t + dn, bn + 24, ".%.*s.blr-tmp.%06lx", (int) bn, base,
             (k >> 8) & 0xFFFFFF);
#endif
    if ((r = bf_create_new(t, priv)) > 0) return t;
    if (r < 0) break;
  }
  xfree(t);
  return NULL;
}

#if !defined(BLR_WIN32) && !defined(BLR_DOS)
static void sync_dir(const char * out) {
#if defined(HAVE_FSYNC)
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
#endif

static int tmp_commit(const char * t, const char * out) {
#if defined(BLR_WIN32) && defined(BLR_WIN_LEGACY)
  if (MoveFileA(t, out)) return 0;
  if (GetFileAttributesA(out) == INVALID_FILE_ATTRIBUTES) return -1;
  if (!blr_force) return 1;
  if (!DeleteFileA(out)) return -1;
  return MoveFileA(t, out) ? 0 : -2;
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
    return rename(t, out) ? -2 : 0;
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

typedef struct {
  int enc, level, own;
  const char * in, * out;
  fmeta m;
  blr_plan pre, post;
} one_job;

static unsigned blr_flags;
static int blr_nometa, blr_verbose;
static const char * blr_shown;

static char * mib(char * b, uint64_t n) {
  if (n < 10240)
    snprintf(b, 24, "%u B", (unsigned) n);
  else if (n < (uint64_t) 10 << 20)
    snprintf(b, 24, "%u KiB", (unsigned) ((n + 512) >> 10));
  else
    snprintf(b, 24, "%llu.%u MiB", (unsigned long long) (n >> 20),
             (unsigned) ((n & 0xFFFFF) * 10 >> 20));
  return b;
}

static char * mib_up(char * b, uint64_t n) {
  snprintf(b, 24, "%llu MiB", (unsigned long long) ((n + 0xFFFFF) >> 20));
  return b;
}

static void say_pre(one_job * j) {
  blr_plan * p = &j->pre;
  char a[24], b[24], c[24];
  if (j->enc) {
    blr_plan_enc(j->in, j->level, blr_flags, p);
    if (p->fmt <= 0) return;
    fprintf(stderr, "balrogg: %s: %s, %s, level %d\n"
            "balrogg: %s: estimated memory %s to encode, %s to decode\n",
            blr_shown, blr_fmt_name(p->fmt), mib(a, p->in), j->level,
            blr_shown, mib_up(b, p->enc), mib_up(c, p->dec));
    return;
  }
  if (!blr_plan_arc(j->in, NULL, p)) return;
  if (p->stored)
    fprintf(stderr, "balrogg: %s: stored archive, %s\n", blr_shown,
            mib(a, p->out));
  else
    fprintf(stderr, "balrogg: %s: %s archive, configuration %d, %s to %s\n"
            "balrogg: %s: estimated memory %s to decode\n", blr_shown,
            blr_fmt_name(p->fmt), p->cfg, mib(a, p->in), mib(b, p->out),
            blr_shown, mib_up(c, p->dec));
}

static void say_post(one_job * j) {
  blr_plan * q = &j->post;
  char a[24], b[24];
  uint64_t n = j->pre.in, m;
  if (!j->enc || !blr_plan_arc(j->out, &j->pre, q)) return;
  m = q->in;
  fprintf(stderr, "balrogg: %s: archive %s, %u.%02u%% of the input\n",
          blr_shown, mib(a, m),
          n ? (unsigned) (m * 100 / n) : 0,
          n ? (unsigned) (m * 10000 / n % 100) : 0);
  if (q->stored)
    fprintf(stderr, "balrogg: %s: kept raw in a stored archive\n",
            blr_shown);
  else
    fprintf(stderr, "balrogg: %s: %s configuration %d, estimated memory "
            "%s to decode\n", blr_shown, blr_fmt_name(q->fmt), q->cfg,
            mib_up(b, q->dec));
}

static uint64_t resident(void) {
#if defined(BLR_RUSAGE)
  struct rusage u;
  if (getrusage(RUSAGE_SELF, &u)) return 0;
#if defined(__APPLE__)
  return (uint64_t) u.ru_maxrss;
#else
  return (uint64_t) u.ru_maxrss << 10;
#endif
#else
  return 0;
#endif
}

static void say_done(const one_job * j, sz peak, u32 ms) {
  char a[24], b[24], c[24];
  uint64_t n = j->enc ? j->pre.in : j->pre.out, r = resident(),
           t = ms ? n * 100000 / ms >> 20 : 0;
  if (r)
    fprintf(stderr, "balrogg: %s: peak memory %s counted, %s resident\n",
            blr_shown, mib(a, peak), mib(b, r));
  else
    fprintf(stderr, "balrogg: %s: peak memory %s counted\n", blr_shown,
            mib(a, peak));
  fprintf(stderr, "balrogg: %s: %s, %llu.%02u MiB/s\n", blr_shown,
          blr_hms(c, sizeof c, ms), (unsigned long long) (t / 100),
          (unsigned) (t % 100));
}

static int one_body(void * p) {
  one_job * j = p;
  int rc;
  if (j->enc) blr_cur_op->meta = j->m;
  if (blr_verbose) say_pre(j);
  rc = blr_code(j->enc, j->in, j->out, j->level,
                blr_flags | (j->own ? BLR_OWNOUT : 0));
  if (!rc && !j->enc && blr_cur_op->meta.has) j->m = blr_cur_op->meta;
  if (!rc && blr_verbose) say_post(j);
  return rc;
}

static void cli_say(void * ctx, const char * msg) {
  (void) ctx;
  blr_progress_cancel();
  fprintf(stderr, "balrogg: %s\n", msg);
}

static int run_one(int enc, const char * in, const char * to,
                   int level, int own, fmeta * m) {
  blr_op o;
  one_job j;
  int rc;
  u32 t0 = blr_msec();
  memset(&j, 0, sizeof j);
  j.enc = enc;  j.level = level;  j.own = own;  j.in = in;  j.out = to;
  j.m = *m;
  blr_op_init(&o, blr_op0.cap);  o.say = cli_say;
  rc = blr_op_run(&o, one_body, &j);
  if (!rc && blr_verbose) say_done(&j, o.peak, (u32) (blr_msec() - t0));
  blr_op_free(&o);
  *m = blr_nometa ? *m : j.m;
  return rc;
}

static int spool_copy(const char * in, const char * t) {
  FILE * a = strcmp(in, "-") ? blr_fopen(in, "rb") : stdin, * b;
  u8 * buf;
  sz n;
  int bad = 0;
  if (!a) return 0;
  if (!(b = blr_fopen(t, "wb"))) { if (a != stdin) blr_fclose(a);  return 0; }
#if defined(BLR_DOS)
  if (a == stdin) setmode(fileno(stdin), O_BINARY);
#endif
  buf = xmalloc(BLR_IO_CHUNK);
  while ((n = fread(buf, 1, BLR_IO_CHUNK, a)) > 0)
    if (fwrite(buf, 1, n, b) != n) { bad = 1;  break; }
  if (ferror(a)) bad = 1;
  xfree(buf);
  if (a != stdin) blr_fclose(a);
  return blr_fclose(b) || bad ? 0 : 1;
}

static char * spool(const char * in) {
  sz n;
  const char * d = bf_tmpdir(&n);
  char * p = xmalloc(n + 8), * t;
  memcpy(p, d, n);  strcpy(p + n, "/stdin");
  tmp_busy = 1;
  live_spool = t = tmp_open(p, 1);
  tmp_busy = 0;
  xfree(p);
  if (!t) {
    fprintf(stderr, "balrogg: cannot create a temporary file for %s\n", in);
    return NULL;
  }
  if (!spool_copy(in, t)) {
    fprintf(stderr, "balrogg: cannot read %s\n", in);
    tmp_busy = 1;  live_spool = NULL;  tmp_busy = 0;
    remove(t);  xfree(t);
    return NULL;
  }
  return t;
}

static void spool_drop(void) {
  char * t = live_spool;
  tmp_busy = 1;  live_spool = NULL;  tmp_busy = 0;
  if (t) { remove(t);  xfree(t); }
}

static int do_out(int enc, const char * in, const char * out, int level,
                  fmeta * m);

static int do_one(int enc, const char * in, const char * out,
                  int level) {
  fmeta m;
  int rc;
  memset(&m, 0, sizeof m);
  blr_shown = in;
  if (strcmp(in, "-") && !bf_special(in)) {
    if (strcmp(out, "-") && same_file(in, out)) {
      fprintf(stderr, "balrogg: %s is both input and output\n", in);
      return BLR_EXIT_IO;
    }
    if (!blr_nometa) bf_meta_get(in, &m);
    return do_out(enc, in, out, level, &m);
  }
  if (!spool(in)) return BLR_EXIT_IO;
  rc = do_out(enc, live_spool, out, level, &m);
  spool_drop();
  return rc;
}

static void plain_mode(fmeta * m) {
#if defined(HAVE_UMASK) && !defined(BLR_WIN32) && !defined(BLR_DOS)
  mode_t u = umask(0);
  umask(u);
  m->mode = (u32) (0666 & ~u);  m->has |= FM_MODE;
#else
  (void) m;
#endif
}

static int do_out(int enc, const char * in, const char * out, int level,
                  fmeta * m) {
  char * t;
  int rc, priv = (m->has & FM_MODE) != 0;
  if (bf_special(out)) return run_one(enc, in, out, level, 0, m);
  if (!blr_force && exists(out)) {
    fprintf(stderr, "balrogg: %s exists; use -f to replace it\n", out);
    return BLR_EXIT_IO;
  }
  tmp_busy = 1;
  live_tmp = t = tmp_open(out, priv);
  tmp_busy = 0;
#if !defined(BLR_WIN32)
  if (tmp_sig) raise(tmp_sig);
#endif
  if (!t) {
    fprintf(stderr, "balrogg: cannot create a temporary file for %s\n",
            out);
    return BLR_EXIT_IO;
  }
  rc = run_one(enc, in, t, level, 1, m);
  if (!rc && priv && !(m->has & FM_MODE)) plain_mode(m);
  if (!rc && m->has && bf_meta_set(t, m))
    fprintf(stderr, "balrogg: cannot set the time or mode of %s\n", out);
  if (!rc) {
    int c = tmp_commit(t, out);
    if (c > 0)
      fprintf(stderr, "balrogg: %s exists; use -f to replace it\n", out);
    else if (c == -2) {
      fprintf(stderr, "balrogg: cannot rename the output to %s; "
              "it is kept as %s\n", out, t);
      tmp_busy = 1;  live_tmp = NULL;  tmp_busy = 0;  xfree(t);
    } else if (c < 0)
      fprintf(stderr, "balrogg: cannot rename the output to %s\n", out);
    if (c) rc = BLR_EXIT_IO;
  }
  tmp_drop();
  return rc;
}

#define BLR_JOB_BASE (16UL << 20)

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
  strcpy(s + stem, enc ? ".blr" : blr_archive_ext(in));
  return s;
}
#else
static char * out_name(int enc, const char * in) {
  sz n = strlen(in);
  char * s;
  FATAL_UNLESS(n <= SIZE_MAX - 5, "path is too long");
  s = xmalloc(n + 5);
  if (enc) { snprintf(s, n + 5, "%s.blr", in);  return s; }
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
        fprintf(stderr, "balrogg: %s: output %s would overwrite input %s\n",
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
  char * q;
  FATAL_UNLESS(n <= (SIZE_MAX - 3) / 2, "path is too long");
  q = xmalloc(2 * n + 3);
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
  sz cn = strlen(qself) + strlen(qin) + strlen(qout) + strlen(p->lev) + 96;
  char * cmd = xmalloc(cn);
  PROCESS_INFORMATION pi;
  BOOL ok;
  if (p->jobs > MAXIMUM_WAIT_OBJECTS) p->jobs = MAXIMUM_WAIT_OBJECTS;
  while (p->live >= p->jobs) pool_reap(p);
  snprintf(cmd, cn, "%s %s %s %s %s %s %s %s -- %s %s %s", qself, p->lev,
           blr_progress_enabled ? "--progress-lines" : "",
           blr_verbose ? "--verbose" : "",
           blr_no_mmap ? "--no-mmap" : "", blr_force ? "-f" : "",
           blr_flags & BLR_VERIFY ? "--verify" : "", blr_nometa ? "-n" : "",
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

static bytes_t job_need(int enc, const char * in, int level) {
  blr_plan p;
  bytes_t c;
  if (enc) blr_plan_enc(in, level, blr_flags, &p);
  else if (!blr_plan_arc(in, NULL, &p)) return 0;
  c = enc ? p.enc : p.dec;
  return blr_op0.cap && c > blr_op0.cap ? blr_op0.cap : c;
}

static long jobs_for(bytes_t need) {
  bytes_t per = BLR_JOB_BASE + need;
  long n = blr_cores();
  bytes_t avail = blr_avail();
  if (avail && avail / per < (bytes_t) n) n = (long) (avail / per);
  return n < 1 ? 1 : n;
}

static int do_batch(int enc, const char * self, const char * lev,
                    yarg_result * r, int level,
                    int jobs, const char * dir) {
  int n = r->pos_argc - 1, i;
  bytes_t need = 0;
  job * q;
  pool p;
  Fi(n, if (!strcmp(r->pos_args[i + 1], "-")) {
    fprintf(stderr, "balrogg: - cannot be used with -b\n");
    return BLR_EXIT_USAGE;
  });
  q = xmalloc((sz) (n > 0 ? n : 1) * sizeof *q);
  Fi(n,
    q[i].name = r->pos_args[i + 1];  q[i].out = out_name(enc, q[i].name);
    if (dir) q[i].out = in_dir(dir, q[i].out);
    q[i].order = i;  q[i].size = file_size(q[i].name));
  if (batch_clash(q, n)) {
    fprintf(stderr, "balrogg: nothing was written\n");
    Fi(n, xfree(q[i].out));  xfree(q);
    return BLR_EXIT_USAGE;
  }
  qsort(q, (sz) n, sizeof *q, by_size_desc);
  if (!jobs) {
    Fi(n, need = MAX(need, job_need(enc, q[i].name, level)));
    jobs = (int) jobs_for(need);
  }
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

static int parse_level(const char * s) {
  sz n = strlen(s);
  int l = n && n <= 2 && strspn(s, "0123456789") == n ? atoi(s) : 0;
  return l <= BLR_NLEV ? l : 0;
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
  const char * verb, * in = NULL, * out = NULL, * dir = NULL;
  yarg_options opt[] = {
    { 'h', no_argument, "help" },
    { 'v', no_argument, "version" },
    { 'b', no_argument, "batch" },
    { 'f', no_argument, "force" },
    { 'j', required_argument, "jobs" },
    { 'n', no_argument, "no-meta" },
    { 'o', required_argument, "output-dir" },
    { 'p', no_argument, "progress" },
    { 256, no_argument, "progress-lines" },
    { 257, no_argument, "no-mmap" },
    { 258, no_argument, "verify" },
    { 259, no_argument, "verbose" },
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
    const char * a = argv[i], * l = NULL;
    if (!strcmp(a, "--")) { while (i < argc) argv[k++] = argv[i++];  break; }
    if (a[0] == '-' && a[1] >= '0' && a[1] <= '9' &&
        strspn(a + 1, "0123456789") == strlen(a + 1)) l = a + 1;
    else if (!strncmp(a, "--level=", 8)) l = a + 8;
    else if (!strcmp(a, "--level")) l = i + 1 < argc ? argv[++i] : "";
    if (!l) { argv[k++] = argv[i];  continue; }
    if (!(level = parse_level(l))) {
      fprintf(stderr, "balrogg: invalid level '%s'; use -1 to -%d\n", l,
              BLR_NLEV);
      return BLR_EXIT_USAGE;
    }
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
    if (c == 'n') blr_nometa = 1;
    if (c == 'p') blr_progress_enabled = 1;
    if (c == 256) blr_progress_enabled = 2;
    if (c == 257) blr_no_mmap = 1;
    if (c == 258) blr_flags |= BLR_VERIFY;
    if (c == 259) blr_verbose = 1;
    if (c == 'j') {
      if (!parse_jobs(r->args[i].arg, &jobs)) {
        fprintf(stderr, "balrogg: --jobs requires a positive count\n");
        yarg_destroy(r);  return BLR_EXIT_USAGE;
      }
    }
    if (c == 'o') dir = r->args[i].arg;
    if (c >= '1' && c <= '9') level = c - '0');
  np = r->pos_argc;
  if (np < 1) { yarg_destroy(r);  usage(stderr);  return BLR_EXIT_USAGE; }
  verb = r->pos_args[0];
  if (np > 1) in = r->pos_args[1];
  if (np > 2) out = r->pos_args[2];
  np--;

  if (dir && (!batch || !*dir)) {
    fprintf(stderr, "balrogg: --output-dir needs -b and a directory\n");
    yarg_destroy(r);  return BLR_EXIT_USAGE;
  }
  if (dir && !is_dir(dir)) {
    fprintf(stderr, "balrogg: %s is not a directory\n", dir);
    yarg_destroy(r);  return BLR_EXIT_IO;
  }
  snprintf(lev, sizeof lev, "-%d", level);
  if (blr_verbose) {
    blr_progress_eta = 1;
    if (!blr_progress_enabled) blr_progress_enabled = 2;
  }
  simd_check();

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
      rc = do_batch(!strcmp(verb, "e"), self, lev, r, level, jobs, dir);
#if defined(BLR_WIN32)
      free(image);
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

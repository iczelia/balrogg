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

#include "t_harness.h"
#include "fmt/ogg.h"
#include "fmt/arc.h"
#include "fmt/mkv.h"
#include "sys/crc.h"
#include "vorbis/vb.h"
#include "mp3/mp3.h"
#ifdef BLR_WIN32
#include <direct.h>
#define xt_mkdir(p) _mkdir(p)
#define xt_rmdir(p) _rmdir(p)
#elif !defined(BLR_DOS)
#include <sys/stat.h>
#include <unistd.h>
#include <utime.h>
#include <dirent.h>
#include <fcntl.h>
#include <signal.h>
#include <time.h>
#ifdef HAVE_SYS_RESOURCE_H
#include <sys/resource.h>
#endif
#define xt_mkdir(p) mkdir(p, 0700)
#define xt_rmdir(p) rmdir(p)
#if defined(HAVE_FORK) && defined(HAVE_WAITPID) && defined(HAVE_SYS_WAIT_H)
#include <sys/wait.h>
#define XT_POSIX 1
#endif
#endif

static const struct regression {
  const char * name, * opts;
  int status;
  const char * msg;
} REGRESS[] = {
  { "e01-sparse-empty-book-sigfpe.ogg", "", BLR_EXIT_REFUSED, NULL },
  { "e02-audio-tail-padding.ogg", "", BLR_EXIT_OK, NULL },
  { "e03-bad-page-crc.ogg", "", BLR_EXIT_REFUSED, NULL },
  { "e04-page-after-eos.ogg", "", BLR_EXIT_REFUSED, NULL },
  { "e05-link-of-two-serials.ogg", "", BLR_EXIT_OK, NULL },
  { "e06-codebooks-of-2g.ogg", "", BLR_EXIT_REFUSED,
    "codebooks of a 3039-byte setup" },
  { "e07-cascade-bitflag.ogg", "", BLR_EXIT_REFUSED, "invalid cascade flag" },
  { "e08-cascade-bitflags.ogg", "", BLR_EXIT_REFUSED, "invalid cascade flag" },
  { "e09-cascade-bitflag-crc.ogg", "", BLR_EXIT_REFUSED,
    "invalid cascade flag" },
  { "e10-residue-2-of-9-channels.ogg", "-17", BLR_EXIT_OK, NULL },
  { "vorbis-zero-packets.ogg", "", BLR_EXIT_OK, NULL },
  { "vorbis-zero-packets.ogg", "-17", BLR_EXIT_OK, NULL },
  { "opus-frame-slack-2.opus", "", BLR_EXIT_OK, NULL },
  { "opus-frame-slack.opus", "", BLR_EXIT_OK, NULL },
  { "o05-one-stream-three-channels.opus", "-1", BLR_EXIT_OK, NULL },
  { "o05-one-stream-three-channels.opus", "-17", BLR_EXIT_OK, NULL },
  { "o06-ambisonics-family-3.opus", "-8", BLR_EXIT_OK, NULL },
  { "o07-chain-of-66-links.opus", "-1", BLR_EXIT_OK, NULL },
  { "o07-chain-of-66-links.opus", "-17", BLR_EXIT_OK, NULL },
  { "o08-mixed-chain.ogg", "-1", BLR_EXIT_OK, NULL },
  { "o08-mixed-chain.ogg", "-17", BLR_EXIT_OK, NULL },
  { "m01-raw-lsf-preflag.mp3", "-4", BLR_EXIT_OK, NULL },
  { "m01-raw-lsf-preflag.mp3", "-10", BLR_EXIT_OK, NULL },
  { "m01-raw-lsf-preflag.mp3", "-3", BLR_EXIT_OK, NULL },
  { "m02-scfsi-after-short.mp3", "-18", BLR_EXIT_OK, NULL },
  { "m02-scfsi-after-short.mp3", "-3", BLR_EXIT_OK, NULL },
  { "m03-lookahead-raw-lsf.mp3", "-8", BLR_EXIT_OK, NULL },
  { "m03-lookahead-raw-lsf.mp3", "-3", BLR_EXIT_OK, NULL },
  { "m04-lookahead-raw.mp3", "-8", BLR_EXIT_OK, NULL },
  { "m05-free-format-short-length.mp3", "-8", BLR_EXIT_OK, NULL },
  { "m06-free-format-reservoir.mp3", "-8", BLR_EXIT_OK, NULL },
  { "p01-same-channels.mp2", "-18", BLR_EXIT_OK, NULL },
  { "f01-spliced-streams.flac", "-3", BLR_EXIT_OK, NULL },
  { "f02-spliced-streams.flac", "-3", BLR_EXIT_OK, NULL },
  { "f03-spliced-streams.flac", "-1", BLR_EXIT_OK, NULL },
  { "f06-streaminfo-of-1-bit.flac", "-3", BLR_EXIT_OK, NULL },
  { "t01-packet-not-canonical.ogv", "-1", BLR_EXIT_OK, NULL },
  { "t01-packet-not-canonical.ogv", "-8", BLR_EXIT_OK, NULL },
  { "t03-three-chained-videos.ogv", "-1", BLR_EXIT_OK, NULL },
  { "s01-extra-header-in-first-page.spx", "-1", BLR_EXIT_OK, NULL },
  { "s01-extra-header-in-first-page.spx", "-8", BLR_EXIT_OK, NULL },
  { NULL, NULL, 0, NULL }
};

static const struct { const char * name, * msg, * msg32; } ARCREG[] = {
  { "o04-claims-16m-pages.blr", "truncated Opus archive", NULL },
  { "v02-gaps-claim-2-40.blr", "Ogg gap", NULL },
  { "f04-claims-4g-of-padding.blr", "corrupt FLAC archive",
    "too large for this build" },
  { "f05-order-past-block.blr", "corrupt FLAC fixed order", NULL },
  { "f07-coef-overflow.blr", "corrupt FLAC coefficient", NULL },
  { "f08-trailing-bytes.blr", "invalid FLAC archive length", NULL },
  { "m07-free-bytes-overflow.blr", "invalid segment table", NULL },
  { "m08-trailing-bytes.blr", "invalid MPEG audio archive length", NULL },
  { "k01-mod-claims-64m.blr", "corrupt MOD archive", NULL },
  { "k02-xm-claims-64m.blr", "corrupt IT archive", NULL },
  { "k03-s3m-clip-of-empty-sample.blr", "corrupt IT archive", NULL },
  { "k04-mod-stored-cfg.blr", "corrupt archive header", NULL },
  { "k05-xm-stored-cfg.blr", "corrupt archive header", NULL },
  { "k06-xm-trailing-bytes.blr", "corrupt IT archive", NULL },
  { "k07-it-opaque-past-end.blr", "corrupt IT archive", NULL },
  { "k08-xm-pattern-past-end.blr", "corrupt IT archive", NULL },
  { "k09-it-structs-past-end.blr", "corrupt IT archive", NULL },
  { "t02-theora-trailing-bytes.blr", "corrupt Theora archive", NULL },
  { NULL, NULL, NULL }
};

static void t_options(void) {
  const char * log = xt_tmp("cli.log");
  xt_section_begin("cli options");
  CHECK(xt_run("", log) == BLR_EXIT_USAGE, "no arguments is a usage error");
  CHECK(xt_run("frob a b", log) == BLR_EXIT_USAGE,
        "an unknown verb is a usage error");
  CHECK(xt_run("e onlyone", log) == BLR_EXIT_USAGE,
        "e with one file is a usage error");
  CHECK(xt_run("--jobs=0 -b e x", log) == BLR_EXIT_USAGE,
        "--jobs=0 is a usage error");
  CHECK(xt_run("--jobs=2x -b e x", log) == BLR_EXIT_USAGE,
        "--jobs rejects trailing text");
  CHECK(xt_run("--jobs=+2 -b e x", log) == BLR_EXIT_USAGE,
        "--jobs rejects a leading sign");
  CHECK(xt_run("--bogus", log) == BLR_EXIT_USAGE,
        "an unknown option is a usage error");
  CHECK(xt_run("--level=21 e x y", log) == BLR_EXIT_USAGE,
        "--level=21 is a usage error");
  CHECK(xt_run("--level=1x e x y", log) == BLR_EXIT_USAGE,
        "--level rejects trailing text");
  CHECK(xt_run("e t_suite-no-such-file.ogg t_suite-out.tmp", log) ==
        BLR_EXIT_IO && xt_file_contains(log, "cannot open"),
        "a missing input exits %d", BLR_EXIT_IO);
  CHECK(xt_run("-b e", log) == BLR_EXIT_USAGE,
        "-b with no files is a usage error");
  xt_unlink(log);
}

static void t_verbs(void) {
  char args[8192];
  const char * fx = xt_fixture(xt_data, "tiny.ogg");
  const char * log = xt_tmp("cli.log"), * arc = xt_tmp("cli.blr");
  const char * arc2 = xt_tmp("cli2.blr"), * bad = xt_tmp("bad.opus");
  const char * out = xt_tmp("cli.out");
  xt_section_begin("cli verbs");
  { sz n;
    u8 * original = slurp(fx, &n);
    xt_spew(out, original, n);
    snprintf(args, sizeof args, "e \"%s\" \"%s\"", out, out);
    CHECK(xt_run(args, log) == BLR_EXIT_IO && xt_same_file(fx, out),
          "input cannot be overwritten through the output path");
    snprintf(args, sizeof args, "e \"%s\" \"./%s\"", out, out);
    CHECK(xt_run(args, log) == BLR_EXIT_IO && xt_same_file(fx, out) &&
          xt_file_contains(log, "both input and output"),
          "input cannot be overwritten through a ./ spelling");
    snprintf(args, sizeof args, "--no-mmap d \"./%s\" \"%s\"", out, out);
    CHECK(xt_run(args, log) == BLR_EXIT_IO && xt_same_file(fx, out),
          "d cannot overwrite its input either");
#if !defined(BLR_WIN32) && !defined(BLR_DOS)
    { const char * ln = xt_tmp("same.lnk");
      xt_unlink(ln);
      CHECK(!symlink(out, ln), "a symbolic link can be made");
      snprintf(args, sizeof args, "e \"%s\" \"%s\"", out, ln);
      CHECK(xt_run(args, log) == BLR_EXIT_IO && xt_same_file(fx, out),
            "input cannot be overwritten through a symbolic link");
      snprintf(args, sizeof args, "e \"%s\" \"%s\"", ln, out);
      CHECK(xt_run(args, log) == BLR_EXIT_IO && xt_same_file(fx, out),
            "a symbolic link input cannot overwrite its target");
      xt_unlink(ln);
      CHECK(!link(out, ln), "a hard link can be made");
      snprintf(args, sizeof args, "e \"%s\" \"%s\"", out, ln);
      CHECK(xt_run(args, log) == BLR_EXIT_IO && xt_same_file(fx, out),
            "input cannot be overwritten through a hard link");
      xt_unlink(ln); }
#endif
    xfree(original); }
  snprintf(args, sizeof args, "-3 e \"%s\" \"%s\"", fx, arc);
  CHECK(xt_run(args, log) == 0, "e on a Vorbis file");
  snprintf(args, sizeof args, "d \"%s\" \"%s\"", arc, out);
  CHECK(xt_run(args, log) == 0 && xt_same_file(fx, out),
        "d restores the file");
  snprintf(args, sizeof args, "--no-mmap -3 e \"%s\" \"%s\"", fx, arc2);
  CHECK(xt_run(args, log) == 0 && xt_same_file(arc, arc2),
        "--no-mmap preserves archive bytes");
  snprintf(args, sizeof args, "-f --level=3 e \"%s\" \"%s\"", fx, arc2);
  CHECK(xt_run(args, log) == 0 && xt_same_file(arc, arc2),
        "--level=3 gives the archive of -3");
  snprintf(args, sizeof args, "-f -9 --level 3 e \"%s\" \"%s\"", fx, arc2);
  CHECK(xt_run(args, log) == 0 && xt_same_file(arc, arc2),
        "the last of -9 and --level 3 sets the level");
  snprintf(args, sizeof args, "--no-mmap d \"%s\" \"%s\"", arc, out);
  CHECK(xt_run(args, log) == 0 && xt_same_file(fx, out),
        "--no-mmap decodes mapped output");
  snprintf(args, sizeof args, "d \"%s\" \"%s\"", fx, out);
  CHECK(xt_run(args, log) == BLR_EXIT_REFUSED &&
        xt_file_contains(log, "not a balrogg"), "d on an .ogg is refused");
  snprintf(args, sizeof args, "e \"%s\" \"%s\"", arc, out);
  CHECK(xt_run(args, log) == BLR_EXIT_REFUSED &&
        xt_file_contains(log, "not Ogg"), "e on an archive is refused");
  snprintf(args, sizeof args, "d \"%s\" t_suite-no-such-dir/x", arc);
  CHECK(xt_run(args, log) == BLR_EXIT_IO &&
        xt_file_contains(log, "cannot create"),
        "an unwritable output exits %d", BLR_EXIT_IO);
  fx = xt_fixture(xt_data, "silk_speech_12k.opus");
  snprintf(args, sizeof args, "e \"%s\" \"%s\"", fx, arc);
  CHECK(xt_run(args, log) == 0, "e on an Opus file");
  snprintf(args, sizeof args, "e \"%s\" \"%s\"", fx, arc2);
  CHECK(xt_run(args, log) == 0 && xt_same_file(arc, arc2),
        "Opus archives are reproducible across processes");
  snprintf(args, sizeof args, "d \"%s\" \"%s\"", arc, out);
  CHECK(xt_run(args, log) == 0 && xt_same_file(fx, out),
        "d restores the Opus file");
  { ogg_page p;
    sz n, pg;
    u8 * b = slurp(fx, &n);
    pg = ogg_parse(&p, b, n);
    if (pg) {
      b[4] = 1;
      ogg_crc_set(b, pg);
      xt_spew(bad, b, n);
      snprintf(args, sizeof args, "e \"%s\" \"%s\"", bad, arc);
      xt_unlink(arc);
      CHECK(xt_run(args, log) == BLR_EXIT_REFUSED && xt_file_size(arc) < 0,
            "Opus input with a nonzero Ogg version is refused");
    } else CHECK(0, "cannot parse the Opus fixture");
    xfree(b); }
  xt_unlink(log);  xt_unlink(arc);  xt_unlink(arc2);  xt_unlink(bad);
  xt_unlink(out);
}

static void t_batch(void) {
  static const char * const NAMES[] = {
    "short.ogg", "chain3.ogg", "silence.ogg"
  };
  char args[8192], copy[3][64], blr[3][64];
  const char * src, * small = xt_tmp("small.inv");
  const char * large = xt_tmp("large.inv");
  const char * log = xt_tmp("cli.log"), * notogg = xt_tmp("notogg.ogg");
  int i, ok = 1;
  xt_section_begin("cli batch");
  Fi(3,
    sz n;
    u8 * b;
    char tag[32];
    snprintf(tag, sizeof tag, "batch%d.ogg", i);
    src = xt_fixture(xt_data, NAMES[i]);
    strcpy(copy[i], xt_tmp(tag));
    strcpy(blr[i], xt_batch_name(1, copy[i]));
    CHECK(!strcmp(xt_batch_name(0, blr[i]), copy[i]),
          "batch names round-trip: %s", copy[i]);
    b = slurp(src, &n);  xt_spew(copy[i], b, n);  xfree(b));
  snprintf(args, sizeof args, "--no-mmap --progress -b -2 --jobs=2 e %s %s %s",
           copy[0],
           copy[1], copy[2]);
  CHECK(xt_run(args, log) == 0 && xt_file_contains(log, "100%"),
        "batch encode propagates progress to workers");
  Fi(3, if (xt_file_size(blr[i]) <= 0) ok = 0);
  CHECK(ok, "batch encode wrote every .blr");
  Fi(3, xt_unlink(copy[i]));
  snprintf(args, sizeof args, "-b d %s %s %s", blr[0], blr[1], blr[2]);
  CHECK(xt_run(args, log) == 0, "batch decode");
  Fi(3,
    src = xt_fixture(xt_data, NAMES[i]);
    CHECK(xt_same_file(src, copy[i]), "batch decode of %s", NAMES[i]);
    xt_unlink(copy[i]);  xt_unlink(blr[i]));
  xt_spew(notogg, (const u8 *) "not an ogg file at all", 22);
  src = xt_fixture(xt_data, NAMES[0]);
  { sz n;  u8 * b = slurp(src, &n);  xt_spew(copy[0], b, n);  xfree(b); }
  snprintf(args, sizeof args, "-b e %s %s", notogg, copy[0]);
  CHECK(xt_run(args, log) == BLR_EXIT_REFUSED &&
        xt_file_contains(log, "1 of 2 failed") && xt_file_size(blr[0]) > 0,
        "batch reports the refused file and encodes the rest");
  xt_unlink(notogg);  xt_unlink(copy[0]);  xt_unlink(blr[0]);

  { sz n;  u8 * b = slurp(src, &n);  xt_spew(copy[0], b, n);  xfree(b); }
  snprintf(args, sizeof args, "-b e t_suite-no-such-file.ogg %s", copy[0]);
  CHECK(xt_run(args, log) == BLR_EXIT_IO && xt_file_size(blr[0]) > 0,
        "batch preserves file access errors and continues");
  xt_unlink(copy[0]);  xt_unlink(blr[0]);

  { sz n;  u8 * b = slurp(src, &n);  xt_spew(copy[0], b, n);  xfree(b); }
  xt_spew(blr[0], (const u8 *) "keep me", 7);
  snprintf(args, sizeof args, "-b e %s %s", copy[0], blr[0]);
  { const char * b2 = xt_batch_name(1, blr[0]);
    CHECK(xt_run(args, log) == BLR_EXIT_USAGE &&
          xt_file_contains(log, "would overwrite input") &&
          xt_file_size(blr[0]) == 7 && xt_file_contains(blr[0], "keep me") &&
          (!strcmp(b2, blr[0]) || xt_file_size(b2) < 0),
          "batch e refuses to write over another job's input"); }
  snprintf(args, sizeof args, "-3 e %s %s", copy[0], blr[0]);
  CHECK(xt_run(args, log) == 0, "e makes an archive for the next check");
  xt_spew(copy[0], (const u8 *) "keep me", 7);
  snprintf(args, sizeof args, "-b d %s %s", blr[0], copy[0]);
  CHECK(xt_run(args, log) == BLR_EXIT_USAGE &&
        xt_file_contains(log, "would overwrite input") &&
        xt_file_size(copy[0]) == 7 && xt_file_contains(copy[0], "keep me"),
        "batch d refuses to write over another job's input");
  xt_unlink(blr[0]);
  { sz n;  u8 * b = slurp(src, &n);  xt_spew(copy[0], b, n);  xfree(b); }
  snprintf(args, sizeof args, "-b e %s ./%s", copy[0], copy[0]);
  CHECK(xt_run(args, log) == BLR_EXIT_USAGE &&
        xt_file_contains(log, "would both write") &&
        xt_file_size(blr[0]) < 0 && xt_same_file(src, copy[0]),
        "batch refuses two jobs that write one output");
  snprintf(args, sizeof args, "-b e %s %s", copy[0], copy[0]);
  CHECK(xt_run(args, log) == BLR_EXIT_USAGE && xt_file_size(blr[0]) < 0,
        "batch refuses a file named twice");
  xt_unlink(copy[0]);  xt_unlink(blr[0]);

#ifndef BLR_DOS
  { const char * od = xt_tmp("out.dir");
    char put[4096], back[4096];
    sz n;
    u8 * b = slurp(src, &n);
    xt_spew(copy[0], b, n);  xfree(b);
    xt_mkdir(od);
    snprintf(put, sizeof put, "%s/%s", od, xt_batch_name(1, copy[0]));
    snprintf(back, sizeof back, "%s/%s", od, copy[0]);
    snprintf(args, sizeof args, "-b -o %s e %s", od, copy[0]);
    CHECK(xt_run(args, log) == 0 && xt_file_size(put) > 0 &&
          xt_file_size(blr[0]) < 0,
          "batch -o writes archives to the directory");
    snprintf(args, sizeof args, "-b --output-dir=%s/ d %s", od, put);
    CHECK(xt_run(args, log) == 0 && xt_same_file(src, back),
          "batch --output-dir decodes into the directory");
    snprintf(args, sizeof args, "-b -o %s e %s", od, copy[0]);
    CHECK(xt_run_safe(args, log) == BLR_EXIT_IO && xt_file_size(put) > 0,
          "batch -o keeps an existing output");
    snprintf(args, sizeof args, "-o %s e %s %s", od, copy[0], blr[0]);
    CHECK(xt_run(args, log) == BLR_EXIT_USAGE && xt_file_size(blr[0]) < 0,
          "-o without -b is a usage error");
    snprintf(args, sizeof args, "-b -o %s e %s", copy[0], copy[0]);
    CHECK(xt_run(args, log) == BLR_EXIT_IO && xt_file_size(blr[0]) < 0,
          "-o refuses a path that is not a directory");
    xt_unlink(put);  xt_unlink(back);  xt_unlink(copy[0]);  xt_rmdir(od); }
#endif

  xt_spew(small, (const u8 *) "x", 1);
  { u8 b[64];  memset(b, 'x', sizeof b);  xt_spew(large, b, sizeof b); }
  snprintf(args, sizeof args, "--jobs=1 -b e %s %s", small, large);
  CHECK(xt_run(args, log) == BLR_EXIT_REFUSED &&
        xt_file_before(log, large, small), "batch starts larger files first");
  xt_unlink(small);  xt_unlink(large);  xt_unlink(log);
}

#ifdef XT_POSIX
static int plain_mode(void) {
  mode_t u = umask(0);
  umask(u);
  return (int) (0666 & ~u);
}

static int file_mode(const char * path) {
  struct stat st;
  return stat(path, &st) ? -1 : (int) (st.st_mode & 07777);
}

static int temporaries(void) {
  DIR * d = opendir(".");
  struct dirent * e;
  int n = 0;
  if (!d) return -1;
  while ((e = readdir(d))) if (strstr(e->d_name, ".blr-tmp.")) n++;
  closedir(d);
  return n;
}

static int temp_mode(void) {
  DIR * d = opendir(".");
  struct dirent * e;
  struct stat st;
  int m = -1;
  if (!d) return -1;
  while ((e = readdir(d)))
    if (strstr(e->d_name, ".blr-tmp.") && !stat(e->d_name, &st))
      m = (int) (st.st_mode & 07777);
  closedir(d);
  return m;
}

static pid_t encode_bg(const char * fx, const char * arc, int ignore) {
  pid_t c;
  fflush(stdout);  fflush(stderr);
  if ((c = fork())) return c;
  signal(SIGINT, SIG_DFL);  signal(SIGHUP, SIG_DFL);
  if (ignore) signal(ignore, SIG_IGN);
  execl(xt_binary, xt_binary, "-20", "e", fx, arc, (char *) NULL);
  _exit(127);
}

static int temp_seen(pid_t c, int * st) {
  struct timespec ms = { 0, 1000000L };
  int i;
  for (i = 0; i < 20000; i++) {
    if (waitpid(c, st, WNOHANG) == c) return -1;
    if (temporaries() > 0) return 1;
    nanosleep(&ms, NULL);
  }
  return 0;
}

static void t_interrupt(const char * fx, const char * arc) {
  int st, seen, md = -1;
  pid_t c;
  xt_unlink(arc);
  if ((c = encode_bg(fx, arc, 0)) < 0) {
    CHECK(0, "fork for the interrupt check");  return;
  }
  if ((seen = temp_seen(c, &st)) > 0) {
    kill(c, SIGSTOP);
    md = temp_mode();
    kill(c, SIGINT);  kill(c, SIGCONT);
    while (waitpid(c, &st, 0) < 0) {}
    CHECK(md < 0 || !(md & 077),
          "the temporary output is private until its mode is set");
    CHECK(WIFSIGNALED(st) && WTERMSIG(st) == SIGINT,
          "SIGINT still ends an encode");
    CHECK(temporaries() == 0 && xt_file_size(arc) < 0,
          "SIGINT leaves no temporary and no output");
  } else {
    if (!seen) while (waitpid(c, &st, 0) < 0) {}
    CHECK(temporaries() == 0 && xt_file_size(arc) > 0,
          "an encode that ends before SIGINT leaves no temporary");
  }
  xt_unlink(arc);
  if ((c = encode_bg(fx, arc, SIGHUP)) < 0) {
    CHECK(0, "fork for the ignored signal check");  return;
  }
  if ((seen = temp_seen(c, &st)) >= 0) {
    if (seen) kill(c, SIGHUP);
    while (waitpid(c, &st, 0) < 0) {}
  }
  CHECK(WIFEXITED(st) && !WEXITSTATUS(st) && temporaries() == 0 &&
        xt_file_size(arc) > 0, "an ignored SIGHUP does not end an encode");
  xt_unlink(arc);
}

#ifdef HAVE_SYS_RESOURCE_H
static void t_size_limit(const char * fx, const char * arc) {
  struct rlimit r;
  int st = 0;
  pid_t c;
  xt_unlink(arc);
  fflush(stdout);  fflush(stderr);
  if (!(c = fork())) {
    int nul = open("/dev/null", O_WRONLY);
    r.rlim_cur = r.rlim_max = 4096;
    signal(SIGXFSZ, SIG_DFL);
    if (nul >= 0) { dup2(nul, 1);  dup2(nul, 2); }
    if (!setrlimit(RLIMIT_FSIZE, &r))
      execl(xt_binary, xt_binary, "-2", "e", fx, arc, (char *) NULL);
    _exit(127);
  }
  if (c > 0) while (waitpid(c, &st, 0) < 0) {}
  CHECK(c > 0 && WIFSIGNALED(st) && WTERMSIG(st) == SIGXFSZ &&
        temporaries() == 0 && xt_file_size(arc) < 0,
        "a file size limit leaves no temporary and no output");
  xt_unlink(arc);
}
#endif
#endif

static void t_safe_output(void) {
  char args[8192];
  const char * fx = xt_fixture(xt_data, "tiny.ogg");
  const char * log = xt_tmp("cli.log"), * arc = xt_tmp("cli.blr");
  const char * arc2 = xt_tmp("cli2.blr"), * out = xt_tmp("cli.out");
  xt_section_begin("cli safe output");
  xt_unlink(arc);  xt_unlink(arc2);  xt_unlink(out);
  snprintf(args, sizeof args, "-3 e \"%s\" \"%s\"", fx, arc);
  CHECK(xt_run_safe(args, log) == 0 && xt_file_size(arc) > 0,
        "a new output needs no -f");
  xt_spew(arc2, (const u8 *) "keep me", 7);
  snprintf(args, sizeof args, "-3 e \"%s\" \"%s\"", fx, arc2);
  CHECK(xt_run_safe(args, log) == BLR_EXIT_IO &&
        xt_file_contains(log, "use -f") && xt_file_size(arc2) == 7 &&
        xt_file_contains(arc2, "keep me"),
        "an existing output is kept without -f");
  snprintf(args, sizeof args, "-f -3 e \"%s\" \"%s\"", fx, arc2);
  CHECK(xt_run_safe(args, log) == 0 && xt_same_file(arc, arc2),
        "-f replaces an existing output");
  snprintf(args, sizeof args, "--no-mmap -f -3 e \"%s\" \"%s\"", fx, arc2);
  CHECK(xt_run_safe(args, log) == 0 && xt_same_file(arc, arc2),
        "--no-mmap -f replaces an existing output");
  xt_spew(out, (const u8 *) "keep me", 7);
  snprintf(args, sizeof args, "-f e \"%s\" \"%s\"", out, out);
  CHECK(xt_run_safe(args, log) == BLR_EXIT_IO && xt_file_size(out) == 7,
        "-f never writes over the input");
  snprintf(args, sizeof args, "-f d \"%s\" \"%s\"", arc, out);
  CHECK(xt_run_safe(args, log) == 0 && xt_same_file(fx, out),
        "-f d replaces an existing output");
  { sz n;
    u8 * b = slurp(arc, &n);
    xt_spew(arc2, b, n / 2);  xfree(b); }
  xt_spew(out, (const u8 *) "keep me", 7);
  snprintf(args, sizeof args, "-f d \"%s\" \"%s\"", arc2, out);
  CHECK(xt_run_safe(args, log) != 0 && xt_file_size(out) == 7 &&
        xt_file_contains(out, "keep me"),
        "a failed decode keeps the old output");
  { const char * a = xt_tmp("safe1.ogg"), * b = xt_tmp("safe2.ogg");
    char ab[4096], bb[4096];
    sz n;
    u8 * d = slurp(fx, &n);
    xt_spew(a, d, n);  xt_spew(b, d, n);  xfree(d);
    strcpy(ab, xt_batch_name(1, a));  strcpy(bb, xt_batch_name(1, b));
    xt_unlink(bb);
    xt_spew(ab, (const u8 *) "keep me", 7);
    snprintf(args, sizeof args, "-3 -b e %s %s", a, b);
    CHECK(xt_run_safe(args, log) == BLR_EXIT_IO && xt_file_size(ab) == 7 &&
          xt_file_size(bb) > 0, "batch keeps an existing output");
    snprintf(args, sizeof args, "-n -f -3 -b e %s %s", a, b);
    CHECK(xt_run_safe(args, log) == 0 && xt_same_file(ab, bb),
          "batch -f replaces it");
    xt_unlink(a);  xt_unlink(b);  xt_unlink(ab);  xt_unlink(bb); }
#ifdef XT_POSIX
  CHECK(temporaries() == 0, "no temporary is left after success or failure");
  { char ln[256], la[256];
    sz n;
    u8 * d = slurp(fx, &n);
    memset(ln, 'L', 244);  strcpy(ln + 244, ".ogg");
    snprintf(la, sizeof la, "%s.blr", ln);
    xt_spew(ln, d, n);  xfree(d);  xt_unlink(la);
    snprintf(args, sizeof args, "-3 e %s %s", ln, la);
    CHECK(xt_run_safe(args, log) == 0 && xt_file_size(la) > 0,
          "encode a file with a name of 252 bytes");
    xt_unlink(ln);  xt_unlink(la); }
  snprintf(args, sizeof args, "d \"%s\" /dev/null", arc);
  CHECK(xt_run_safe(args, log) == 0, "/dev/null needs no -f");
  if (!xt_wasi) {
    t_interrupt(xt_fixture(xt_data, "celt_st_128k.opus"), arc2);
#ifdef HAVE_SYS_RESOURCE_H
    t_size_limit(xt_fixture(xt_data, "celt_st_128k.opus"), arc2);
#endif
  }
#endif
  xt_unlink(arc);  xt_unlink(arc2);  xt_unlink(out);  xt_unlink(log);
}

static void t_packet_edges(void) {
  const char * input = xt_tmp("edges.ogg"), * arc = xt_tmp("edges.blr");
  const char * out = xt_tmp("edges.out"), * log = xt_tmp("edges.log");
  char args[8192];
  int i, lev;
  xt_section_begin("Vorbis packet boundaries");
  Fi(7,
    sz len, at = 0, got = 0, off = 0, oldlen = 0, newlen, bodylen, pglen;
    u8 * b = slurp(xt_fixture(xt_data, i == 6 ? "silence.ogg"
                                                   : "noise_pink.ogg"), &len);
    u8 * body, * image;
    const u8 * src;
    ogg_page p;
    int j = 0, found = 0;
    while (at < len && !found) {
      got = ogg_parse(&p, b + at, len - at);
      if (!got) break;
      src = b + at + OGG_HDRMIN + p.nseg;
      off = 0;
      Fj(p.np,
        if (!p.tail && !(p.type & 1) && j > 0 && j + 1 < p.np &&
            p.plen[j] >= (i == 6 ? 1U : 16U) && !(src[off] & 1)) {
          oldlen = p.plen[j];  found = 1;  break;
        }
        off += p.plen[j]);
      if (!found) at += got;
    }
    CHECK(found, "packet boundary fixture %d has a suitable packet", i);
    if (!found) { xfree(b);  continue; }
    newlen = i == 0 ? 1 : i == 1 ? 2 : i == 2 ? oldlen / 2
               : i == 3 ? oldlen - 1 : i == 6 ? oldlen : oldlen + 3;
    src = b + at + OGG_HDRMIN + p.nseg;
    bodylen = p.blen - oldlen + newlen;
    body = xcalloc(bodylen, 1);
    memcpy(body, src, off);
    memcpy(body + off, src + off, MIN(oldlen, newlen));
    if (i == 5) memset(body + off + oldlen, 0xA5, 3);
    if (i == 6) body[off + newlen - 1] |= 0x80;
    memcpy(body + off + newlen, src + off + oldlen, p.blen - off - oldlen);
    p.plen[j] = (u32) newlen;
    ogg_pack(&p);
    image = xmalloc(len + OGG_HDRMIN + OGG_MAXSEG + bodylen);
    memcpy(image, b, at);
    pglen = xt_ogg_emit(&p, image + at, body);
    memcpy(image + at + pglen, b + at + got, len - at - got);
    xt_spew(input, image, len - got + pglen);
    xfree(image);  xfree(body);  xfree(b);
    for (lev = 1; lev <= 9; lev += 4) {
      int ok;
      snprintf(args, sizeof args, "-%d e \"%s\" \"%s\"", lev, input, arc);
      ok = xt_run(args, log) == 0;
      CHECK(ok, "packet variant %d encodes at -%d", i, lev);
      if (!ok) continue;
      snprintf(args, sizeof args, "d \"%s\" \"%s\"", arc, out);
      CHECK(xt_run(args, log) == 0 && xt_same_file(input, out),
            "packet variant %d is lossless at -%d", i, lev);

    });
  xt_unlink(input);  xt_unlink(arc);  xt_unlink(out);  xt_unlink(log);
}

static void t_progress(void) {
  const char * arc = xt_tmp("sample.blr");
  const char * arc2 = xt_tmp("sample2.blr"), * out = xt_tmp("sample.out");
  const char * log = xt_tmp("progress.log");
  const char * fx = xt_fixture(xt_data, "noise_pink.ogg");
  char args[8192];
  xt_section_begin("progress");
  snprintf(args, sizeof args, "-1 e \"%s\" \"%s\"", fx, arc);
  CHECK(xt_run(args, log) == 0, "encoding without progress");
  snprintf(args, sizeof args, "-p -1 e \"%s\" \"%s\"", fx, arc2);
  CHECK(xt_run(args, log) == 0 && xt_same_file(arc, arc2),
        "progress does not change archive bytes");
  fx = xt_fixture(xt_data, "silk_speech_12k.opus");
  snprintf(args, sizeof args, "--progress -1 e \"%s\" \"%s\"", fx, arc);
  CHECK(xt_run(args, log) == 0, "Opus encoding with progress");
  snprintf(args, sizeof args, "--progress d \"%s\" \"%s\"", arc, out);
  CHECK(xt_run(args, log) == 0 && xt_same_file(fx, out),
        "Opus decoding with progress");
  xt_unlink(arc);  xt_unlink(arc2);  xt_unlink(out);  xt_unlink(log);
}

static void t_archive_version(void) {
  const char * arc = xt_tmp("cli.blr"), * bad = xt_tmp("cli2.blr");
  const char * out = xt_tmp("cli.out"), * log = xt_tmp("cli.log");
  char args[8192];
  static const int versions[] = { 1, 2, 7, 0x80, 0x87, 255 };
  int i, v, j, cur;
  xt_section_begin("archive version gate");
  Fi(2,
    const char * input = xt_fixture(xt_data, i ? "silk_speech_12k.opus"
                                               : "tiny.ogg");
    sz n;  u8 * data;
    snprintf(args, sizeof args, "-1 e \"%s\" \"%s\"", input, arc);
    CHECK(xt_run(args, log) == 0, "codec %d writes current format", i);
    data = slurp(arc, &n);
    cur = ARC_VERSION;
    CHECK(n >= ARC_HDRMIN && data[ARC_MAGLEN] == cur &&
          data[ARC_AT_KIND] == ARC_KOGG &&
          (data[ARC_AT_B] & ARC_FOPUS) == (i ? ARC_FOPUS : 0),
          "codec %d writes version %d", i, ARC_VERSION);
    Fj((int) ARRAY_LEN(versions),
      v = versions[j];
      data[ARC_MAGLEN] = (u8) v;  xt_spew(bad, data, n);
      snprintf(args, sizeof args, "d \"%s\" \"%s\"", bad, out);
      CHECK(xt_run(args, log) == BLR_EXIT_REFUSED &&
            xt_file_contains(log, "unsupported archive version"),
            "codec %d rejects version %d", i, v));
    data[ARC_MAGLEN] = (u8) cur;
    { static const int kinds[] = { 0, ARC_KN, 0x80, 0xFF };
      Fj((int) ARRAY_LEN(kinds),
        data[ARC_AT_KIND] = (u8) kinds[j];  xt_spew(bad, data, n);
        snprintf(args, sizeof args, "d \"%s\" \"%s\"", bad, out);
        CHECK(xt_run(args, log) == BLR_EXIT_REFUSED,
              "codec %d rejects archive kind %d", i, kinds[j]));
      data[ARC_AT_KIND] = ARC_KOGG; }
    { u8 cfg = data[ARC_AT_A];
      Fj(2,
        data[ARC_AT_A] = (u8) (j ? 255 : 1);  xt_spew(bad, data, n);
        snprintf(args, sizeof args, "d \"%s\" \"%s\"", bad, out);
        CHECK(xt_run(args, log) == BLR_EXIT_REFUSED &&
              xt_file_contains(log, "configuration"),
              "codec %d rejects configuration byte %d", i, data[ARC_AT_A]));
      data[ARC_AT_A] = cfg; }
    xfree(data));
  xt_unlink(arc);  xt_unlink(bad);  xt_unlink(out);  xt_unlink(log);
}

void xt_run_regress(void) {
  char args[8192];
  const char * path;
  const char * log = xt_tmp("cli.log"), * arc = xt_tmp("reg.blr");
  const char * out = xt_tmp("reg.out");
  const struct regression * p;
  sz i;
  if (!xt_can_run("regress")) return;
  xt_section_begin("regress");
  if (!xt_binary || !xt_regress) {
    CHECK(0, "BLR and BLR_TEST_REGRESS must be set");  return;
  }
#ifdef BLR_WIN32
  _putenv("BLR_MEMCAP=512");
#else
  putenv((char *) "BLR_MEMCAP=512");
#endif
  for (p = REGRESS; p->name; p++) {
    int rc;
    path = xt_fixture(xt_regress, p->name);
    snprintf(args, sizeof args, "%s e \"%s\" \"%s\"", p->opts, path, arc);
    rc = xt_run(args, log);
    CHECK(rc == p->status, "%s %s: exit %d, expected %d", p->name, p->opts, rc,
          p->status);
    if (p->msg)
      CHECK(xt_file_contains(log, p->msg), "%s: no message '%s'", p->name, p->msg);
    if (rc == BLR_EXIT_OK) {
      snprintf(args, sizeof args, "d \"%s\" \"%s\"", arc, out);
      CHECK(xt_run(args, log) == 0 && xt_same_file(path, out),
            "%s %s: accepted but does not round-trip", p->name, p->opts);
    }
    xt_trace("%-36s %s", p->name, rc ? "refused" : "accepted");
  }
  Fi(ARRAY_LEN(ARCREG) - 1,
    const char * msg = (sizeof (size_t) < 8 || xt_wasi) && ARCREG[i].msg32
                     ? ARCREG[i].msg32 : ARCREG[i].msg;
    path = xt_fixture(xt_regress, ARCREG[i].name);
    xt_unlink(out);
    snprintf(args, sizeof args, "d \"%s\" \"%s\"", path, out);
    CHECK(xt_run(args, log) == BLR_EXIT_REFUSED &&
          xt_file_contains(log, msg) && xt_file_size(out) < 0,
          "%s is not refused with '%s'", ARCREG[i].name, msg));
  xt_unlink(log);  xt_unlink(arc);  xt_unlink(out);
}

static void t_damaged(void) {
  char args[8192];
  const char * fx = xt_fixture(xt_data, "short.ogg");
  const char * log = xt_tmp("cli.log"), * arc = xt_tmp("dmg.blr");
  const char * bad = xt_tmp("dmgbad.blr"), * out = xt_tmp("dmg.out");
  static const long CUT[] = { 9, 10, 12, 20, -2, -1 };
  u8 * b;
  sz n, i, k;
  xt_section_begin("cli damaged archives");
  snprintf(args, sizeof args, "-2 e \"%s\" \"%s\"", fx, arc);
  if (xt_run(args, log) != 0) {
    CHECK(0, "encode for the damage test");  return;
  }
  b = slurp(arc, &n);
  Fi(ARRAY_LEN(CUT),
    sz cut = CUT[i] < 0 ? n + (sz) CUT[i] : (sz) CUT[i];
    int rc;
    if (cut >= n) continue;
    xt_spew(bad, b, cut);
    xt_unlink(out);
    snprintf(args, sizeof args, "d \"%s\" \"%s\"", bad, out);
    rc = xt_run(args, log);
    CHECK(rc == BLR_EXIT_REFUSED ||
          (rc == BLR_EXIT_OK && xt_same_file(fx, out)),
          "archive truncated to %lu bytes: exit %d", (unsigned long) cut, rc));
  Fk(2,
    sz at = k ? n - 3 : (sz) 12;
    int rc;
    if (at >= n) continue;
    b[at] ^= 0x55;
    xt_spew(bad, b, n);
    b[at] ^= 0x55;
    xt_unlink(out);
    snprintf(args, sizeof args, "d \"%s\" \"%s\"", bad, out);
    rc = xt_run(args, log);
    CHECK((rc == BLR_EXIT_REFUSED && xt_file_size(out) < 0) ||
          (rc == BLR_EXIT_OK && xt_same_file(fx, out)),
          "byte %lu flipped: exit %d", (unsigned long) at, rc));
  xfree(b);
  xt_unlink(log);  xt_unlink(arc);  xt_unlink(bad);  xt_unlink(out);
}

static void t_mp3_damaged(void) {
  static const int CFG[] = { 405, 440, 441, 442, 443, 444, 445, 447 };
  static const char * const FX[] = { "cbr128_tags.mp3", "lsf22_mono.mp3" };
  char args[8192];
  const char * log = xt_tmp("mdmg.log"), * arc = xt_tmp("mdmg.blr");
  const char * bad = xt_tmp("mdmgbad.blr"), * out = xt_tmp("mdmg.out");
  int i, j, k;
  xt_section_begin("cli damaged mp3 archives");
  Fi(2, Fj((int) ARRAY_LEN(CFG),
    const char * fx = xt_fixture(xt_data, FX[i]);
    sz n;
    u8 * b, * d;
    b = slurp(fx, &n);
    arc_sum_set(crc32c(0, b, n));
    xfree(b);
    if (mp3_pack(fx, arc, CFG[j])) {
      CHECK(0, "%s: encode in configuration %d", FX[i], CFG[j]);  continue;
    }
    b = slurp(arc, &n);
    d = xmalloc(n);
    Fk(8,
      sz len = n, at = n / 2, z = ARC_HDRMIN, e = ARC_AT_A;
      sz top = ARC_AT_SIZE + 3;
      int rc;
      memcpy(d, b, n);
      switch (k) {
      case 0: len = n / 2;  break;
      case 1: len = n - 7;  break;
      case 2: len = MIN(n, 48);  break;
      case 3: d[n / 3] ^= 0x5a;  break;
      case 4: memset(d + at, 0, MIN(64, n - at));  break;
      case 5: d[2 * n / 3] ^= 0x10;  break;
      case 6: d[top] = 0x7f;  break;
      default:
        d[top] = 0x7f;
        if (d[e] == 3 && z + 12 <= n) { d[z + 7] = 0x7f;  d[z + 11] = 0x7f; }
        break;
      }
      xt_spew(bad, d, len);
      xt_unlink(out);
      snprintf(args, sizeof args, "d \"%s\" \"%s\"", bad, out);
      rc = xt_run(args, log);
      CHECK((rc == BLR_EXIT_REFUSED && xt_file_size(out) < 0) ||
            (rc == BLR_EXIT_OK && xt_same_file(fx, out)),
            "%s in configuration %d, damage %d: exit %d, output %s", FX[i],
            CFG[j], k, rc,
            xt_file_size(out) < 0 ? "removed" : rc ? "left" : "wrong"));
    xfree(b);  xfree(d)));
  xt_unlink(log);  xt_unlink(arc);  xt_unlink(bad);  xt_unlink(out);
}

static sz sum_at(const u8 * a, sz n) {
  return n >= ARC_HDRMIN && arc_is(a, n) ? ARC_AT_SUM : 0;
}

#ifdef XT_POSIX
static int piped_env(const char * env, const char * arc, const char * out,
                     const char * log) {
  char cmd[8192];
  const char * st = xt_tmp("sum.rc");
  long rc = -1;
  FILE * f;
  xt_unlink(st);
  snprintf(cmd, sizeof cmd,
           "{ %s \"%s\" d \"%s\" %s 2> \"%s\"; echo $? > \"%s\"; } "
           "| cat > \"%s\"", env, xt_binary, arc, xt_wasi ? "-" : "/dev/stdout",
           log, st, out);
  if (system(cmd) == -1) return -1;
  if ((f = fopen(st, "r"))) {
    if (fscanf(f, "%ld", &rc) != 1) rc = -1;
    fclose(f);
  }
  xt_unlink(st);
  return (int) rc;
}

static int piped(const char * arc, const char * out, const char * log) {
  return piped_env("", arc, out, log);
}

static int scratch_left(const char * dir) {
  DIR * d = opendir(dir);
  struct dirent * e;
  int n = 0;
  if (!d) return 0;
  while ((e = readdir(d)))
    if (!strncmp(e->d_name, ".balrogg-", 9)) n++;
  closedir(d);
  return n;
}

static void special_ok(const char * in, const char * what, int scratch) {
  char args[8192], env[4200], dir[4096];
  const char * arc = xt_tmp("sp.blr"), * out = xt_tmp("sp.out");
  const char * log = xt_tmp("sp.log"), * td = xt_tmp("sp.dir"), * sl;
  snprintf(args, sizeof args, "-2 e \"%s\" \"%s\"", in, arc);
  if (xt_run(args, log)) { CHECK(0, "%s: encodes", what);  return; }
  snprintf(args, sizeof args, "d \"%s\" \"%s\"", arc, out);
  CHECK(xt_run(args, log) == 0 && xt_same_file(in, out),
        "%s: decodes to a file", what);
  strcpy(dir, out);
  sl = strrchr(dir, '/');
  if (sl) dir[sl - dir] = 0;
  else strcpy(dir, ".");
  CHECK(!scratch_left(dir), "%s: no scratch file beside the output", what);
  snprintf(args, sizeof args, "d \"%s\" /dev/null", arc);
  CHECK(xt_run(args, log) == 0, "%s: decodes to /dev/null", what);
  xt_mkdir(td);
  snprintf(env, sizeof env, "TMPDIR=\"%s\"", td);
  xt_unlink(out);
  CHECK(piped_env(env, arc, out, log) == 0 && xt_same_file(in, out),
        "%s: decodes through a pipe", what);
  CHECK(!scratch_left(td), "%s: no scratch file left in TMPDIR", what);
  xt_rmdir(td);
  if (!scratch) {
    snprintf(env, sizeof env, "TMPDIR=\"%s\"", td);
    xt_unlink(out);
    CHECK(piped_env(env, arc, out, log) == 0 && xt_same_file(in, out),
          "%s: decodes through a pipe with no temporary directory", what);
  }
  xt_unlink(arc);  xt_unlink(out);  xt_unlink(log);
}

static int shell_rc(const char * cmd) {
  int st = system(cmd);
  return st == -1 || !WIFEXITED(st) ? -1 : WEXITSTATUS(st);
}

static void stdout_alias(const char * in) {
  char cmd[8192];
  const char * arc = xt_tmp("so.blr"), * arc2 = xt_tmp("so2.blr");
  const char * out = xt_tmp("so.out"), * log = xt_tmp("so.log");
  u8 * a, * b;
  sz n, m;
  int k;
  snprintf(cmd, sizeof cmd, "\"%s\" -2 e \"%s\" \"%s\" 2> \"%s\"", xt_binary,
           in, arc, log);
  if (shell_rc(cmd)) { CHECK(0, "encode for /dev/stdout");  return; }
  snprintf(cmd, sizeof cmd,
           "{ \"%s\" -2 e \"%s\" /dev/stdout 2> \"%s\"; echo $? > \"%s\"; "
           "} | cat > \"%s\"", xt_binary, in, log, out, arc2);
  k = shell_rc(cmd);
  a = slurp(out, &n);
  CHECK(!k && a && n >= 2 && a[0] == '0' && a[1] == '\n' &&
        xt_same_file(arc, arc2), "an encode writes its archive through a pipe");
  xfree(a);
  xt_unlink(arc2);
  snprintf(cmd, sizeof cmd, "\"%s\" -2 e \"%s\" /dev/stdout > \"%s\"",
           xt_binary, in,
           arc2);
  CHECK(shell_rc(cmd) == 0 && xt_same_file(arc, arc2),
        "an encode to /dev/stdout redirected to a file");
  snprintf(cmd, sizeof cmd, "\"%s\" d \"%s\" /dev/stdout > \"%s\"", xt_binary,
           arc, out);
  CHECK(shell_rc(cmd) == 0 && xt_same_file(in, out),
        "a decode to /dev/stdout redirected to a file");
  xt_spew(out, (const u8 *) "head", 4);
  snprintf(cmd, sizeof cmd, "\"%s\" d \"%s\" /dev/stdout >> \"%s\"", xt_binary,
           arc, out);
  k = shell_rc(cmd);
  a = slurp(out, &n);  b = slurp(in, &m);
  CHECK(!k && a && b && n == m + 4 && !memcmp(a, "head", 4) &&
        !memcmp(a + 4, b, m), "a decode to /dev/stdout appends with >>");
  xfree(a);  xfree(b);
  xt_unlink(arc);  xt_unlink(arc2);  xt_unlink(out);  xt_unlink(log);
}

static int dir_files(const char * dir) {
  DIR * d = opendir(dir);
  struct dirent * e;
  int n = 0;
  if (!d) return 0;
  while ((e = readdir(d)))
    if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) n++;
  closedir(d);
  return n;
}

static void pipe_encode(const char * in, const char * what) {
  char cmd[8192];
  const char * arc = xt_tmp("pe.blr"), * arc2 = xt_tmp("pe2.blr");
  const char * log = xt_tmp("pe.log"), * td = xt_tmp("pe.dir");
  snprintf(cmd, sizeof cmd, "\"%s\" -n -2 e \"%s\" \"%s\" 2> \"%s\"",
           xt_binary, in, arc, log);
  if (shell_rc(cmd)) { CHECK(0, "%s: encodes to a file", what);  return; }
  xt_mkdir(td);
  snprintf(cmd, sizeof cmd,
           "TMPDIR=\"%s\" \"%s\" -n -2 e \"%s\" - 2> \"%s\" | cat > \"%s\"",
           td, xt_binary, in, log, arc2);
  CHECK(shell_rc(cmd) == 0 && xt_same_file(arc, arc2),
        "%s: an encode through a pipe gives the archive of a file", what);
  CHECK(!dir_files(td), "%s: an encode through a pipe leaves no temporary "
        "file", what);
  xt_rmdir(td);
  xt_unlink(arc);  xt_unlink(arc2);  xt_unlink(log);
}

static void std_paths(const char * in) {
  char cmd[8192];
  const char * arc = xt_tmp("sd.blr"), * arc2 = xt_tmp("sd2.blr");
  const char * out = xt_tmp("sd.out"), * log = xt_tmp("sd.log");
  const char * td = xt_tmp("sd.dir");
  snprintf(cmd, sizeof cmd, "\"%s\" -n -2 e \"%s\" \"%s\" 2> \"%s\"", xt_binary,
           in, arc,
           log);
  if (shell_rc(cmd)) { CHECK(0, "encode for stdin");  return; }
  xt_mkdir(td);
  snprintf(cmd, sizeof cmd,
           "cat \"%s\" | TMPDIR=\"%s\" \"%s\" -2 e - \"%s\" 2> \"%s\"", in,
           td, xt_binary, arc2, log);
  CHECK(shell_rc(cmd) == 0 && xt_same_file(arc, arc2),
        "an encode reads a pipe on stdin");
  CHECK(!dir_files(td), "reading stdin leaves no temporary file");
  xt_unlink(arc2);
  snprintf(cmd, sizeof cmd, "\"%s\" -n -2 e \"%s\" - > \"%s\" 2> \"%s\"",
           xt_binary, in,
           arc2, log);
  CHECK(shell_rc(cmd) == 0 && xt_same_file(arc, arc2),
        "an encode to - writes stdout");
  xt_unlink(out);
  snprintf(cmd, sizeof cmd,
           "cat \"%s\" | TMPDIR=\"%s\" \"%s\" d - - 2> \"%s\" | cat > \"%s\"",
           arc, td, xt_binary, log, out);
  CHECK(shell_rc(cmd) == 0 && xt_same_file(in, out),
        "a decode reads stdin and writes stdout");
  xt_unlink(out);
  snprintf(cmd, sizeof cmd, "\"%s\" d - \"%s\" < \"%s\" 2> \"%s\"", xt_binary,
           out, arc,
           log);
  CHECK(shell_rc(cmd) == 0 && xt_same_file(in, out),
        "a decode reads a file on stdin");
  snprintf(cmd, sizeof cmd,
           "printf 'junk' | TMPDIR=\"%s\" \"%s\" d - \"%s.x\" 2> \"%s\"", td,
           xt_binary, out, log);
  CHECK(shell_rc(cmd) == BLR_EXIT_REFUSED && !dir_files(td),
        "junk on stdin is refused and leaves no temporary file");
  snprintf(cmd, sizeof cmd, "\"%s\" -b e - < \"%s\" 2> \"%s\"", xt_binary, in,
           log);
  CHECK(shell_rc(cmd) == BLR_EXIT_USAGE, "- is refused in batch mode");
  xt_rmdir(td);
  xt_unlink(arc);  xt_unlink(arc2);  xt_unlink(out);  xt_unlink(log);
}

static void reader_quits(const char * in) {
  struct timespec ms = { 0, 1000000L };
  char args[8192], c;
  const char * arc = xt_tmp("rq.blr"), * log = xt_tmp("rq.log"), * td = xt_tmp("rq.dir");
  int fd[2], st = 0, i, done = 0;
  pid_t p;
  snprintf(args, sizeof args, "-2 e \"%s\" \"%s\"", in, arc);
  if (xt_run(args, log) || pipe(fd)) { CHECK(0, "a pipe and an archive");  return; }
  xt_mkdir(td);
  fflush(stdout);  fflush(stderr);
  if (!(p = fork())) {
    int e = open(log, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    dup2(fd[1], 1);  close(fd[0]);  close(fd[1]);
    if (e >= 0) dup2(e, 2);
    setenv("TMPDIR", td, 1);
    execl(xt_binary, xt_binary, "d", arc, xt_wasi ? "-" : "/dev/stdout",
          (char *) NULL);
    _exit(127);
  }
  close(fd[1]);
  CHECK(p > 0 && read(fd[0], &c, 1) == 1, "a decode writes to a pipe");
  close(fd[0]);
  for (i = 0; p > 0 && i < 20000 && !done; i++) {
    done = waitpid(p, &st, WNOHANG) == p;
    if (!done) nanosleep(&ms, NULL);
  }
  if (p > 0 && !done) { kill(p, SIGKILL);  waitpid(p, &st, 0); }
  CHECK(done && (WIFSIGNALED(st) ? WTERMSIG(st) == SIGPIPE
                                 : WEXITSTATUS(st) == BLR_EXIT_IO),
        "a decode stops when the reader quits");
  CHECK(!scratch_left(td), "a decode that stops leaves no scratch file");
  xt_rmdir(td);  xt_unlink(arc);  xt_unlink(log);
}

static void dash_kept(const char * in) {
  char args[8192], bin[4200], arc[4200], keep[4200], c;
  const char * td = xt_tmp("dk.dir"), * log = xt_tmp("dk.log");
  int fd[2], st = 0, n = 0;
  pid_t p;
  xt_mkdir(td);
  snprintf(arc, sizeof arc, "%s/dk.blr", td);
  snprintf(keep, sizeof keep, "%s/-", td);
  snprintf(bin, sizeof bin, "%s%s", xt_binary[0] == '/' ? "" : "../",
           xt_binary);
  snprintf(args, sizeof args, "-2 e \"%s\" \"%s\"", in, arc);
  if (xt_run(args, log) || pipe(fd)) {
    CHECK(0, "a pipe and an archive");  return;
  }
  xt_spew(keep, (const u8 *) "keep me", 7);
  fflush(stdout);  fflush(stderr);
  if (!(p = fork())) {
    int e = open("/dev/null", O_WRONLY);
    dup2(fd[1], 1);  close(fd[0]);  close(fd[1]);
    if (e >= 0) dup2(e, 2);
    if (!chdir(td)) execl(bin, bin, "d", "dk.blr", "-", (char *) NULL);
    _exit(127);
  }
  close(fd[1]);
  if (p > 0 && read(fd[0], &c, 1) == 1) n = 1;
  close(fd[0]);
  if (p > 0) while (waitpid(p, &st, 0) < 0) {}
  CHECK(n && (WIFSIGNALED(st) ? WTERMSIG(st) == SIGPIPE
                              : WEXITSTATUS(st) == BLR_EXIT_IO),
        "a decode to - stops when the reader quits");
  CHECK(xt_file_size(keep) == 7 && xt_file_contains(keep, "keep me"),
        "a decode to - that stops keeps a file named -");
  xt_unlink(keep);  xt_unlink(arc);  xt_unlink(log);  xt_rmdir(td);
}

static void stdin_private(const char * in) {
  struct timespec ms = { 0, 1000000L };
  const char * td = xt_tmp("pv.dir"), * arc = xt_tmp("pv.blr");
  const char * back = xt_tmp("pv.out"), * log = xt_tmp("pv.log");
  char args[8192], name[4200];
  int fd[2], st = 0, i, md = -1, plain = plain_mode();
  void (* pipe_was)(int);
  sz n;
  u8 * b = slurp(in, &n);
  pid_t p;
  xt_mkdir(td);  xt_unlink(arc);
  if (pipe(fd)) { CHECK(0, "a pipe for stdin");  xfree(b);  return; }
  fflush(stdout);  fflush(stderr);
  if (!(p = fork())) {
    int e = open("/dev/null", O_WRONLY);
    dup2(fd[0], 0);  close(fd[0]);  close(fd[1]);
    if (e >= 0) dup2(e, 2);
    setenv("TMPDIR", td, 1);
    execl(xt_binary, xt_binary, "-2", "e", "-", arc, (char *) NULL);
    _exit(127);
  }
  close(fd[0]);
  for (i = 0; p > 0 && i < 20000 && md < 0; i++) {
    DIR * d = opendir(td);
    struct dirent * e;
    struct stat s;
    while (d && (e = readdir(d)))
      if (e->d_name[0] == '.' && strstr(e->d_name, ".blr-tmp.")) {
        snprintf(name, sizeof name, "%s/%s", td, e->d_name);
        if (!stat(name, &s)) md = (int) (s.st_mode & 07777);
      }
    if (d) closedir(d);
    if (md < 0) nanosleep(&ms, NULL);
  }
  pipe_was = signal(SIGPIPE, SIG_IGN);
  if (p > 0 && write(fd[1], b, n) != (ssize_t) n) md = 0777;
  close(fd[1]);
  signal(SIGPIPE, pipe_was);
  if (p > 0) while (waitpid(p, &st, 0) < 0) {}
  CHECK(md >= 0 && (xt_wasi || !(md & 077)), "the copy of stdin is private");
  CHECK(WIFEXITED(st) && !WEXITSTATUS(st) && file_mode(arc) == plain &&
        !dir_files(td), "an archive of stdin takes the default mode");
  snprintf(args, sizeof args, "d \"%s\" \"%s\"", arc, back);
  CHECK(xt_run(args, log) == 0 && xt_same_file(in, back) &&
        file_mode(back) == plain, "the archive of stdin decodes");
  xfree(b);  xt_rmdir(td);
  xt_unlink(arc);  xt_unlink(back);  xt_unlink(log);
}
#endif

static void t_checksum(void) {
  static const char * const FX[] = {
    "tiny.ogg", "chain3.ogg", "silence_st_64k.opus", "lsf22_mono.mp3",
    "cbr128_tags.mp3", "id3_tags_st.flac", "st_ogg.oga", "th_vorbis.ogv",
    "sp_wb.spx"
  };
  static const char * const LEV[] = { "-1", "-8", "-1", "-1", "-4", "-3",
                                      "-1", "-5", "-8" };
  static const char * const BT[] = { "sumb0.ogg", "sumb1.opus", "sumb2.mp3" };
  char args[8192], copy[3][64], blr[3][64];
  const char * log = xt_tmp("cli.log"), * arc = xt_tmp("cli.blr");
  const char * bad = xt_tmp("cli2.blr");
  const char * out = xt_tmp("cli.out"), * raw = xt_tmp("sum.mp3");
  sz n, m, at, i;
  u8 * a, * b;
  int k, ok;
  xt_rng r;
  xt_section_begin("cli checksums");
  Fk((int) ARRAY_LEN(FX),
    const char * fx = xt_fixture(xt_data, FX[k]);
    snprintf(args, sizeof args, "%s e \"%s\" \"%s\"", LEV[k], fx, arc);
    if (xt_run(args, log)) { CHECK(0, "%s: encode", FX[k]);  continue; }
    a = slurp(arc, &n);  b = slurp(fx, &m);
    at = sum_at(a, n);
    CHECK(at && n >= at + 4 && rd32le(a + at) == crc32c(0, b, m),
          "%s: the archive records the CRC-32C of the file", FX[k]);
    xt_unlink(out);
    snprintf(args, sizeof args, "d \"%s\" \"%s\"", arc, out);
    CHECK(xt_run(args, log) == 0 && xt_same_file(fx, out), "%s: decodes",
          FX[k]);
    if (at) {
      a[at + 1] ^= 0x20;  xt_spew(bad, a, n);  a[at + 1] ^= 0x20;
      xt_unlink(out);
      snprintf(args, sizeof args, "d \"%s\" \"%s\"", bad, out);
      CHECK(xt_run(args, log) == BLR_EXIT_REFUSED &&
            xt_file_contains(log, "checksum mismatch") &&
            xt_file_size(out) < 0,
            "%s: a wrong checksum is refused and leaves no output", FX[k]);
    }
    xfree(a);  xfree(b));
  xt_seed(&r, 20261101UL);
  b = xmalloc(8192);
  memcpy(b, "ID3\003\000\000\000\000\000\000", 10);
  for (i = 10; i < 8192; i++) b[i] = (u8) xt_next(&r, 256);
  xt_spew(raw, b, 8192);
  snprintf(args, sizeof args, "-1 e \"%s\" \"%s\"", raw, arc);
  if (!xt_run(args, log)) {
    a = slurp(arc, &n);
    a[n / 2] ^= 0x01;  xt_spew(bad, a, n);
    xt_unlink(out);
    snprintf(args, sizeof args, "d \"%s\" \"%s\"", bad, out);
    CHECK(xt_run(args, log) == BLR_EXIT_REFUSED &&
          xt_file_contains(log, "checksum mismatch") && xt_file_size(out) < 0,
          "a flipped stored byte is refused and leaves no output");
#ifdef XT_POSIX
    xt_spew(bad, a, n);
    CHECK(piped(bad, out, log) == BLR_EXIT_REFUSED &&
          xt_file_contains(log, "checksum mismatch") &&
          xt_file_contains(log, xt_wasi ? "- is wrong"
                                        : "/dev/stdout is wrong"),
          "a pipe output is checked at its end");
    a[n / 2] ^= 0x01;  xt_spew(bad, a, n);
    CHECK(piped(bad, out, log) == 0 && xt_same_file(raw, out),
          "a pipe output checks");
#endif
    xfree(a);
  } else CHECK(0, "encode of stored MP3 bytes");
  xfree(b);
#ifdef XT_POSIX
  snprintf(args, sizeof args, "-1 e \"%s\" \"%s\"",
           xt_fixture(xt_data, "lsf22_mono.mp3"), arc);
  CHECK(xt_run(args, log) == 0 && piped(arc, out, log) == 0 &&
        xt_same_file(xt_fixture(xt_data, "lsf22_mono.mp3"), out),
        "an MP3 archive decodes through a pipe");
  Fi(2,
    snprintf(args, sizeof args, "-1 e \"%s\" \"%s\"",
             xt_fixture(xt_data, i ? "silence_st_64k.opus" : "chain3.ogg"),
             arc);
    if (xt_run(args, log)) { CHECK(0, "encode for /dev/null");  continue; }
    snprintf(args, sizeof args, "d \"%s\" /dev/null", arc);
    CHECK(xt_run(args, log) == 0, "%s archive decodes to /dev/null",
          i ? "an Opus" : "a Vorbis");
    a = slurp(arc, &n);
    at = sum_at(a, n);
    a[at] ^= 0x01;  xt_spew(bad, a, n);  xfree(a);
    snprintf(args, sizeof args, "d \"%s\" /dev/null", bad);
    CHECK(xt_run(args, log) == BLR_EXIT_REFUSED &&
          xt_file_contains(log, "checksum mismatch") &&
          xt_file_size("/dev/null") >= 0,
          "a wrong checksum is caught on /dev/null"));
#endif
  Fi(3,
    const char * fx = xt_fixture(xt_data, i == 0 ? "tiny.ogg"
                                          : i == 1 ? "silence_st_64k.opus"
                                          : "m25_8k.mp3");
    strcpy(copy[i], xt_tmp(BT[i]));
    strcpy(blr[i], xt_batch_name(1, copy[i]));
    b = slurp(fx, &n);  xt_spew(copy[i], b, n);  xfree(b));
  snprintf(args, sizeof args, "-1 -b e \"%s\" \"%s\" \"%s\"", copy[0], copy[1],
           copy[2]);
  CHECK(xt_run(args, log) == 0, "batch encode");
  a = slurp(blr[1], &n);
  at = sum_at(a, n);
  if (at) a[at + 3] ^= 0x80;
  xt_spew(blr[1], a, n);  xfree(a);
  Fi(3, xt_unlink(copy[i]));
  snprintf(args, sizeof args, "-b d \"%s\" \"%s\" \"%s\"", blr[0], blr[1],
           blr[2]);
  ok = xt_run(args, log) == BLR_EXIT_REFUSED &&
       xt_file_contains(log, "1 of 3 failed") &&
       xt_file_contains(log, "checksum mismatch") && xt_file_size(copy[1]) < 0;
  CHECK(ok && xt_same_file(xt_fixture(xt_data, "tiny.ogg"), copy[0]) &&
        xt_same_file(xt_fixture(xt_data, "m25_8k.mp3"), copy[2]),
        "a batch decode refuses the archive with a wrong checksum and keeps "
        "the others");
  Fi(3, xt_unlink(copy[i]);  xt_unlink(blr[i]));
  xt_unlink(log);  xt_unlink(arc);  xt_unlink(bad);  xt_unlink(out);
  xt_unlink(raw);
}

#ifndef BLR_DOS
static int mp3_block(const char * arc, int c, int make) {
  char p[4096];
  int k, bad = 0;
  for (k = -1; k < 10; k++) {
    snprintf(p, sizeof p, ".%s.blr-tmp", arc);
    if (k < 0) snprintf(p + strlen(p), sizeof p - strlen(p), ".b%c", c);
    else snprintf(p + strlen(p), sizeof p - strlen(p), ".b%c%d", c, k);
    if (make) bad |= xt_mkdir(p) != 0;
    else xt_rmdir(p);
  }
  return bad;
}
#endif

static void t_mp3_leftovers(void) {
#ifndef BLR_DOS
  char args[8192];
  const char * log = xt_tmp("mlo.log"), * in = xt_tmp("mlo.mp3");
  const char * arc = xt_tmp("mlo.blr");
  u8 * t = xmalloc(4096);
  xt_rng r;
  int i, rc;
  xt_section_begin("cli mp3 leftovers");
  xt_unlink(arc);
  CHECK(!mp3_block(arc, 'q', 1),
        "directories that block the second trial's archive");
  snprintf(args, sizeof args, "-2 e \"%s\" \"%s\"",
           xt_fixture(xt_data, "cbr128_tags.mp3"), arc);
  rc = xt_run(args, log);
  CHECK(rc == BLR_EXIT_OK && xt_file_size(arc) > 0,
        "a small second trial needs no file beside the output: exit %d", rc);
  mp3_block(arc, 'q', 0);
  xt_seed(&r, 3);
  memcpy(t, "ID3\3\0\0\0\0\0\0", 10);
  Fi(4086, t[10 + i] = (u8) xt_next(&r, 255));
  xt_spew(in, t, 4096);
  xt_unlink(arc);
  CHECK(!mp3_block(arc, 'f', 1),
        "directories that block the fallback's archive");
  snprintf(args, sizeof args, "-4 e \"%s\" \"%s\"", in, arc);
  rc = xt_run(args, log);
  CHECK(rc == BLR_EXIT_OK && xt_file_size(arc) > 0,
        "a small fallback needs no file beside the output: exit %d", rc);
  mp3_block(arc, 'f', 0);
  xfree(t);
  xt_unlink(log);  xt_unlink(in);  xt_unlink(arc);
#endif
}

typedef struct { u8 * b;  sz n, cap; } obuf;

static void ob_put(obuf * o, const u8 * d, sz n) {
  o->b = xgrow(o->b, &o->cap, o->n + n, 1, 65536);
  memcpy(o->b + o->n, d, n);  o->n += n;
}

static void ob_page(obuf * o, ogg_page * p, const u8 * body) {
  u8 * img = xmalloc(OGG_HDRMIN + OGG_MAXSEG + OGG_MAXSEG * OGG_MAXSEG);
  sz n;
  ogg_pack(p);
  n = xt_ogg_emit(p, img, body);
  ob_put(o, img, n);
  xfree(img);
}

static void merged_link(obuf * o, const u8 * src, sz len, int keep,
                        u32 serial) {
  ogg_page p, m;
  sz at = 0, got, mbody = 0, i;
  u8 * body = xmalloc(4 * OGG_MAXSEG * OGG_MAXSEG);
  int state = 0, audio = 0, seq = 0;
  memset(&m, 0, sizeof m);
  while (at < len) {
    const u8 * b;
    got = ogg_parse(&p, src + at, len - at);
    if (!got) break;
    b = src + at + OGG_HDRMIN + p.nseg;
    at += got;
    p.serial = serial;  p.seq = (u32) seq;
    if (state == 0) { ob_page(o, &p, b);  seq++;  state = 1;  continue; }
    if (state == 1) {
      Fi((sz) p.np, m.plen[m.np++] = p.plen[i]);
      memcpy(body + mbody, b, p.blen);  mbody += p.blen;
      if (!(b[0] & 1)) {
        m.type = (u8) (p.type & 4);  m.glo = p.glo;  m.ghi = p.ghi;
        m.serial = serial;
        m.seq = (u32) seq++;  m.tail = 0;
        ob_page(o, &m, body);  state = 2;  audio = 1;
      }
      continue;
    }
    audio++;
    if (keep && audio > keep + 1) break;
    if (keep && audio == keep + 1) p.type |= 4;
    ob_page(o, &p, b);  seq++;
  }
  xfree(body);
}

static void t_constructed(void) {
  char args[8192];
  const char * fx = xt_fixture(xt_data, "lowbr.ogg");
  const char * log = xt_tmp("cli.log"), * in = xt_tmp("con.ogg");
  const char * arc = xt_tmp("con.blr"), * out = xt_tmp("con.out");
  int i;
  ogg_page p;
  sz n, at, got, last = 0;
  u8 * b;
  obuf o;
  xt_section_begin("cli constructed files");
  b = slurp(fx, &n);

  for (at = 0; at < n; at += got) {
    got = ogg_parse(&p, b + at, n - at);
    if (!got) break;
    last = at;
  }
  o.b = NULL;  o.n = o.cap = 0;
  ob_put(&o, b, last);
  got = ogg_parse(&p, b + last, n - last);
  p.type = (u8) (p.type & ~4);
  ob_page(&o, &p, b + last + OGG_HDRMIN + p.nseg);
  xt_spew(in, o.b, o.n);
  snprintf(args, sizeof args, "e \"%s\" \"%s\"", in, arc);
  CHECK(xt_run(args, log) == 0,
        "a file without an end-of-stream page encodes");
  snprintf(args, sizeof args, "d \"%s\" \"%s\"", arc, out);
  CHECK(xt_run(args, log) == 0 && xt_same_file(in, out),
        "a file without an end-of-stream page round-trips");
  xfree(o.b);

  o.b = NULL;  o.n = o.cap = 0;
  merged_link(&o, b, n, 0, 0x1000);
  merged_link(&o, b, n, 2, 0x1001);
  xt_spew(in, o.b, o.n);
  snprintf(args, sizeof args, "-3 e \"%s\" \"%s\"", in, arc);
  CHECK(xt_run(args, log) == 0, "a merged header page encodes");
  snprintf(args, sizeof args, "d \"%s\" \"%s\"", arc, out);
  CHECK(xt_run(args, log) == 0 && xt_same_file(in, out),
        "a chain with merged header pages round-trips");
  xfree(o.b);

  Fi(2,
    int inserted = 0;
    u8 * pad = xcalloc(OGG_MAXSEG * OGG_MAXSEG, 1);
    u8 * body = xmalloc(OGG_MAXSEG * OGG_MAXSEG);
    o.b = NULL;  o.n = o.cap = 0;
    for (at = 0; at < n; at += got) {
      const u8 * src;
      got = ogg_parse(&p, b + at, n - at);
      if (!got) break;
      src = b + at + OGG_HDRMIN + p.nseg;
      if (!inserted && p.np && !(src[0] & 1)) {
        ogg_page first = p;
        int j;
        memcpy(pad, src, p.plen[0]);
        first.type = 0;  first.glo = first.ghi = (u32) -1;
        first.np = 1;  first.plen[0] = OGG_MAXSEG * OGG_MAXSEG;
        first.tail = 1;
        ob_page(&o, &first, pad);
        for (j = p.np; j > 0; j--) p.plen[j] = p.plen[j - 1];
        p.plen[0] = (u32) i;  p.np++;  p.type |= 1;
        body[0] = 0;
        memcpy(body + i, src, p.blen);
        src = body;
        inserted = 1;
      }
      if (inserted) p.seq++;
      ob_page(&o, &p, src);
    }
    xt_spew(in, o.b, o.n);
    snprintf(args, sizeof args, "-5 e \"%s\" \"%s\"", in, arc);
    CHECK(inserted && xt_run(args, log) == 0,
          "padded continuation with %d-byte closure encodes", i);
    snprintf(args, sizeof args, "d \"%s\" \"%s\"", arc, out);
    CHECK(xt_run(args, log) == 0 && xt_same_file(in, out),
          "padded continuation with %d-byte closure is lossless", i);
    xfree(o.b);  xfree(body);  xfree(pad));
  xfree(b);
  xt_unlink(log);  xt_unlink(in);  xt_unlink(arc);  xt_unlink(out);
}

static void put_length(u8 * a, sz len) { wr64le(a + ARC_AT_SIZE, len); }

static void t_recorded_length(void) {
  char args[8192];
  const char * log = xt_tmp("cli.log"), * in = xt_tmp("rep.ogg");
  const char * arc = xt_tmp("rep.blr"), * bad = xt_tmp("rep2.blr");
  const char * out = xt_tmp("rep.out");
  sz n, an, at, got, len = 0;
  u8 * b = slurp(xt_fixture(xt_data, "tiny.ogg"), &n), * a;
  ogg_page p;
  obuf o;
  int k;
  xt_section_begin("cli recorded length");
  o.b = NULL;  o.n = o.cap = 0;
  Fk(64,
    for (at = 0; at < n && (got = ogg_parse(&p, b + at, n - at)) != 0;
         at += got) {
      p.serial = 0x5000 + (u32) k;
      ob_page(&o, &p, b + at + OGG_HDRMIN + p.nseg);
    });
  xt_spew(in, o.b, o.n);
  snprintf(args, sizeof args, "-17 e \"%s\" \"%s\"", in, arc);
  if (xt_run(args, log)) { CHECK(0, "64 copies of a link encode");  goto done; }
  a = slurp(arc, &an);
  len = (sz) rd64le(a + ARC_AT_SIZE);
  CHECK(len == o.n, "the archive records the length of the original");
  CHECK(an < 2 * n, "the copies are replayed");
  put_length(a, 2 * n);  xt_spew(bad, a, an);
  xt_unlink(out);
  snprintf(args, sizeof args, "d \"%s\" \"%s\"", bad, out);
  CHECK(xt_run(args, log) == BLR_EXIT_REFUSED &&
        xt_file_contains(log, "exceeds the recorded length") &&
        xt_file_size(out) < 0,
        "replays past the recorded length are refused and leave no output");
  put_length(a, o.n + 1);  xt_spew(bad, a, an);
  CHECK(xt_run(args, log) == BLR_EXIT_REFUSED &&
        xt_file_contains(log, "bytes decoded, expected") &&
        xt_file_size(out) < 0,
        "an output short of the recorded length is refused and leaves no "
        "output");
  xfree(a);
done:
  xfree(b);  xfree(o.b);
  xt_unlink(log);  xt_unlink(in);  xt_unlink(arc);  xt_unlink(bad);
  xt_unlink(out);
}

static sz page_at(const u8 * b, sz n, int k) {
  sz at = 0, got;
  ogg_page p;
  while (k-- > 0 && (got = ogg_parse(&p, b + at, n - at)) != 0) at += got;
  return at;
}

static void t_cut_links(void) {
  char args[8192];
  const char * log = xt_tmp("cli.log"), * in = xt_tmp("cut.ogg");
  const char * arc = xt_tmp("cut.blr"), * out = xt_tmp("cut.out");
  const char * ref = xt_tmp("cutref.blr");
  sz na, nb, a1, a2, a3, cut;
  u8 * a = slurp(xt_fixture(xt_data, "lowbr.ogg"), &na);
  u8 * b = slurp(xt_fixture(xt_data, "tiny.ogg"), &nb);
  ogg_page p;
  obuf o;
  int i;
  xt_section_begin("cli cut links");
  a1 = page_at(a, na, 1);  a2 = page_at(a, na, 2);  a3 = page_at(a, na, 3);
  cut = page_at(b, nb, 1);

  Fi(3,
    const char * dst = i < 2 ? arc : ref;
    o.b = NULL;  o.n = o.cap = 0;
    if (i < 2) ob_put(&o, b, cut);
    ob_put(&o, a, na);
    if (i) ob_put(&o, b, nb);
    ob_put(&o, a, a3);
    xt_spew(in, o.b, o.n);
    snprintf(args, sizeof args, "-4 e \"%s\" \"%s\"", in, dst);
    CHECK(xt_run(args, log) == 0, "cut-link chain %d encodes", i);
    snprintf(args, sizeof args, "d \"%s\" \"%s\"", dst, out);
    CHECK(xt_run(args, log) == 0 && xt_same_file(in, out),
          "cut-link chain %d round-trips", i);
    xfree(o.b));
  CHECK(xt_file_size(arc) <= xt_file_size(ref) + (long) cut,
        "a cut link leaves later header references on their own setup");

  o.b = NULL;  o.n = o.cap = 0;
  ob_put(&o, a, na);
  ob_put(&o, a, a1);
  CHECK(ogg_parse(&p, a + a1, na - a1) == a2 - a1 && p.np == 2,
        "lowbr.ogg carries its comment and setup on page 1");
  { const u8 * body = a + a1 + OGG_HDRMIN + p.nseg;
    p.np = 1;  ob_page(&o, &p, body); }
  ob_put(&o, a + a2, a3 - a2);
  xt_spew(in, o.b, o.n);
  snprintf(args, sizeof args, "e \"%s\" \"%s\"", in, arc);
  CHECK(xt_run(args, log) == BLR_EXIT_REFUSED &&
        xt_file_contains(log, "audio before the setup header"),
        "audio before the setup header is refused");
  xfree(o.b);
  xfree(a);  xfree(b);
  xt_unlink(log);  xt_unlink(in);  xt_unlink(arc);  xt_unlink(ref);
  xt_unlink(out);
}

static int page_list(const u8 * b, sz n, sz * at, int max) {
  ogg_page p;
  sz got;
  int k = 0;
  at[0] = 0;
  while (k < max && at[k] < n &&
         (got = ogg_parse(&p, b + at[k], n - at[k])) != 0) {
    at[k + 1] = at[k] + got;  k++;
  }
  return k;
}

static void junk(obuf * o, xt_rng * r, sz n) {
  sz i;
  Fi(n, u8 c = (u8) (i % 7 ? xt_next(r, 256) : 0);  ob_put(o, &c, 1));
}

static int odd_rt(const char * in, const char * what, int gaps) {
  char args[8192];
  const char * log = xt_tmp("odd.log"), * arc = xt_tmp("odd.blr");
  const char * out = xt_tmp("odd.out");
  int ok;
  sz n;
  u8 * a;
  xt_unlink(arc);  xt_unlink(out);
  snprintf(args, sizeof args, "e \"%s\" \"%s\"", in, arc);
  if (xt_run(args, log)) {
    CHECK(xt_file_size(arc) < 0, "%s: a refused encode leaves its output", what);
    xt_unlink(log);
    return 0;
  }
  a = slurp(arc, &n);
  CHECK(n >= ARC_HDRMIN && arc_is(a, n) && a[ARC_AT_KIND] == ARC_KOGG &&
        (a[ARC_AT_B] & ARC_FGAPS) == (gaps ? ARC_FGAPS : 0),
        "%s: archive flags %d, %s gaps", what,
        n >= ARC_HDRMIN ? a[ARC_AT_B] : -1, gaps ? "with" : "without");
  xfree(a);
  snprintf(args, sizeof args, "d \"%s\" \"%s\"", arc, out);
  ok = xt_run(args, log) == 0 && xt_same_file(in, out);
  xt_unlink(arc);  xt_unlink(out);  xt_unlink(log);
  return ok;
}

static void t_odd_pages(void) {
  const char * in = xt_tmp("odd.ogg");
  sz na, nb, no, at[64];
  u8 * a = slurp(xt_fixture(xt_data, "lowbr.ogg"), &na);
  u8 * b = slurp(xt_fixture(xt_data, "tiny.ogg"), &nb);
  u8 * op = slurp(xt_fixture(xt_data, "silk_mono_16k.opus"), &no);
  int np = page_list(a, na, at, 63), i, k;
  ogg_page p;
  obuf o;
  xt_rng r;
  xt_section_begin("cli odd pages");
  xt_seed(&r, 7);

  o.b = NULL;  o.n = o.cap = 0;
  Fk(np,
    ob_put(&o, a + at[k], at[k + 1] - at[k]);
    if (k < 2) junk(&o, &r, k ? 82 : 966));
  junk(&o, &r, 17);
  xt_spew(in, o.b, o.n);
  CHECK(odd_rt(in, "bytes between Vorbis pages", 1),
        "bytes between Vorbis pages do not round-trip");
  xfree(o.b);

  CHECK(odd_rt(xt_fixture(xt_data, "lowbr.ogg"), "lowbr.ogg", 0),
        "lowbr.ogg does not round-trip");
  o.b = NULL;  o.n = o.cap = 0;
  ob_put(&o, a, na);  ob_put(&o, a + at[np - 1], at[np] - at[np - 1]);
  o.b[o.n - 1] ^= 0x40;
  xt_spew(in, o.b, o.n);
  CHECK(odd_rt(in, "a bad trailing page", 1),
        "a trailing page with a bad CRC does not round-trip");
  xfree(o.b);

  o.b = NULL;  o.n = o.cap = 0;
  ob_put(&o, a, at[np - 1]);
  ogg_parse(&p, a + at[np - 1], na - at[np - 1]);
  p.type = (u8) (p.type & ~4);
  ob_page(&o, &p, a + at[np - 1] + OGG_HDRMIN + p.nseg);
  p.type = 4;  p.seq++;  p.np = 1;  p.plen[0] = 0;  p.tail = 0;
  ob_page(&o, &p, a);
  xt_spew(in, o.b, o.n);
  CHECK(odd_rt(in, "an empty packet", 0),
        "an empty packet on the last page does not round-trip");
  xfree(o.b);

  o.b = NULL;  o.n = o.cap = 0;
  ob_put(&o, a, na);
  ogg_parse(&p, a + at[np - 1], na - at[np - 1]);
  Fk(3,
    p.seq++;  p.glo += 1024;
    ob_page(&o, &p, a + at[np - 1] + OGG_HDRMIN + p.nseg));
  ob_put(&o, b, nb);  junk(&o, &r, 40);  ob_put(&o, a, na);
  xt_spew(in, o.b, o.n);
  CHECK(odd_rt(in, "pages after the end of stream", 1),
        "pages after the end of stream do not round-trip");
  xfree(o.b);

  np = page_list(op, no, at, 63);
  o.b = NULL;  o.n = o.cap = 0;
  Fk(np,
    ob_put(&o, op + at[k], at[k + 1] - at[k]);
    if (k == 1 || k == np / 2) junk(&o, &r, 300));
  xt_spew(in, o.b, o.n);
  CHECK(odd_rt(in, "bytes between Opus pages", 1),
        "bytes between Opus pages do not round-trip");
  xfree(o.b);
  o.b = NULL;  o.n = o.cap = 0;
  ob_put(&o, op, no);
  i = np / 2;
  o.b[at[i] + 5] |= 2;  ogg_crc_set(o.b + at[i], at[i + 1] - at[i]);
  xt_spew(in, o.b, o.n);
  CHECK(odd_rt(in, "a stray Opus BOS", 0),
        "an Opus audio page with BOS does not round-trip");

  ob_put(&o, op, at[2]);
  o.b[no + OGG_HDRMIN + 1 + 18] = 2;  o.b[no + 14] ^= 1;
  ogg_crc_set(o.b + no, at[1]);
  o.b[no + at[1] + 14] ^= 1;
  ogg_crc_set(o.b + no + at[1], at[2] - at[1]);
  xt_spew(in, o.b, o.n);
  CHECK(!odd_rt(in, "an unsupported second link", 0),
        "an unsupported channel mapping in a later link is accepted");
  xfree(o.b);
  xfree(a);  xfree(b);  xfree(op);
  xt_unlink(in);
}

static void t_codec_choices(void) {
  static const char * const floors[] = { "flooralt.ogg", "floorhi.ogg" };
  const char * input = xt_tmp("edges.ogg"), * arc = xt_tmp("edges.blr");
  const char * out = xt_tmp("edges.out"), * log = xt_tmp("edges.log");
  char args[8192];
  int variant, lev;
  xt_section_begin("valid codec choices");
  for (variant = -1; variant < 9; variant++) {
    if (variant < 2) {
      sz n, at = 0, got;
      u8 * b = slurp(xt_fixture(xt_data, floors[MAX(0, variant)]), &n);
      obuf o = { NULL, 0, 0 };
      ogg_page p;
      while ((got = ogg_parse(&p, b + at, n - at)) != 0) {
        const u8 * src = b + at + OGG_HDRMIN + p.nseg;
        if (p.type & 4) {
          u8 body[600], packet[3];
          int i, j;
          CHECK(p.plen[0] == sizeof packet, "three-byte floor fixture");
          memcpy(packet, src, sizeof packet);
          if (variant < 0) packet[2] &= (u8) ~12;
          Fi(200, memcpy(body + 3 * i, packet, 3));
          p.np = 200;
          Fi(p.np, p.plen[i] = 3);
          Fj(100,
            p.seq = (u32) j + 2;  p.type = j == 99 ? 4 : 0;
            p.glo = (u32) (j + 1) * 6400 - 32;  p.ghi = 0;
            ob_page(&o, &p, body));
        } else ob_page(&o, &p, src);
        at += got;  if (at == n) break;
      }
      xt_spew(input, o.b, o.n);  xfree(o.b);  xfree(b);
    } else {
      sz len, at = 0, got;
      u8 * b = slurp(xt_fixture(xt_data, "celt_st_128k.opus"), &len);
      u8 * body = xmalloc(2 * 65025), * pad = xmalloc(61440);
      obuf o = { NULL, 0, 0 };
      ogg_page p;
      u32 seq = 0;
      int changed = 0;
      while ((got = ogg_parse(&p, b + at, len - at)) != 0) {
        const u8 * src = b + at + OGG_HDRMIN + p.nseg;
        if (variant < 5 && p.seq == 1) {
          sz n = variant == 2 ? 4095 : variant == 3 ? 4096 : 7062;
          CHECK(p.np == 1 && p.blen < n, "OpusTags fixture fits padding");
          memcpy(body, src, p.blen);  memset(body + p.blen, 0, n - p.blen);
          p.plen[0] = (u32) n;  src = body;  changed = 1;
        } else if (variant >= 5 && p.seq == 2) {
          sz old = p.plen[0], n, extra, nhdr = 2, i;
          CHECK(p.np > 1 && (src[0] & 3) == 0, "single-frame Opus fixture");
          n = variant == 8 ? 61440 : old + 2 + (sz) (variant + 6) * 255;
          extra = n - old - 2;
          pad[0] = src[0] | 3;  pad[1] = 0x41;
          Fi(extra / 255, pad[nhdr++] = 255);
          pad[nhdr++] = (u8) (extra % 255);
          memcpy(pad + nhdr, src + 1, old - 1);
          memset(pad + nhdr + old - 1, 0, n - nhdr - old + 1);
          if (variant == 8) {
            ogg_page first = p;
            first.type = 0;  first.np = 1;  first.plen[0] = (u32) n;
            first.tail = 0;  first.glo = 960;  first.ghi = 0;
            first.seq = seq++;
            ob_page(&o, &first, pad);
            for (i = 1; i < (sz) p.np; i++) p.plen[i - 1] = p.plen[i];
            p.np--;  src += old;
          } else {
            memcpy(body, pad, n);  memcpy(body + n, src + old, p.blen - old);
            p.plen[0] = (u32) n;  src = body;
          }
          changed = 1;
        }
        p.seq = seq++;  ob_page(&o, &p, src);  at += got;
        if (at == len) break;
      }
      CHECK(changed && at == len, "Opus variant %d constructed", variant);
      xt_spew(input, o.b, o.n);
      xfree(o.b);  xfree(body);  xfree(pad);  xfree(b);
    }
    for (lev = 1; lev <= 9; lev += 4) {
      int ok;
      snprintf(args, sizeof args, "-%d e \"%s\" \"%s\"", lev, input, arc);
      ok = xt_run(args, log) == 0;
      CHECK(ok, "valid codec variant %d encodes at -%d", variant, lev);
      if (!ok) continue;
      if (variant < 2) {
        static long canonical[2];
        long size = xt_file_size(arc);
        if (variant < 0) canonical[lev == 9] = size;
        else CHECK(size <= canonical[lev == 9] + 128,
                   "floor variant %d retains canonical compression at -%d",
                   variant, lev);
        CHECK(size < xt_file_size(input) / 20,
              "floor variant %d compresses repeated exceptional packets at -%d",
              variant, lev);
      }
      snprintf(args, sizeof args, "d \"%s\" \"%s\"", arc, out);
      CHECK(xt_run(args, log) == 0 && xt_same_file(input, out),
            "valid codec variant %d is lossless at -%d", variant, lev);
    }
  }
  xt_unlink(input);  xt_unlink(arc);  xt_unlink(out);  xt_unlink(log);
}

static void t_opus_lengths(void) {
  static const char * const NAMES[] = {
    "silk_mono_16k.opus", "hyb_mono_40k.opus"
  };
  static const int SIZE[] = { 1, 2, 3, 4, -1, -3, 600, 1276 };
  const char * in = xt_tmp("len.opus"), * arc = xt_tmp("len.blr");
  const char * out = xt_tmp("len.out"), * log = xt_tmp("len.log");
  char args[8192];
  int f, lev;
  xt_section_begin("cli Opus packet lengths");
  for (f = 0; f < 2; f++) {
    sz n, at = 0, got;
    u8 * b = slurp(xt_fixture(xt_data, NAMES[f]), &n);
    u8 * body = xcalloc(1, 2 * 65025);
    obuf o = { NULL, 0, 0 };
    ogg_page p;
    int k = 0;
    while ((got = ogg_parse(&p, b + at, n - at)) != 0) {
      const u8 * src = b + at + OGG_HDRMIN + p.nseg;
      if (p.seq >= 2) {
        sz to = 0;
        int i;
        Fi(p.np,
          sz old = p.plen[i], len = old;
          if (i % 5 == 2) {
            int s = SIZE[k++ & 7];
            len = s < 0 ? old - s : (sz) s;
          }
          if (to + len + (p.blen - (sz) (src - b - at - OGG_HDRMIN - p.nseg))
              > 48000) len = old;
          memset(body + to, k & 8 ? 0 : 0x5A, len);
          memcpy(body + to, src, MIN(old, len));
          src += old;  to += len;
          p.plen[i] = (u32) len);
        src = body;
      }
      ob_page(&o, &p, src);
      at += got;
      if (at == n) break;
    }
    CHECK(k > 16, "%s: %d packets resized", NAMES[f], k);
    xt_spew(in, o.b, o.n);  xfree(o.b);  xfree(body);  xfree(b);
    for (lev = 2; lev <= 20; lev += 6) {
      snprintf(args, sizeof args, "-%d e \"%s\" \"%s\"", lev, in, arc);
      CHECK(xt_run(args, log) == 0, "resized %s encodes at -%d", NAMES[f], lev);
      snprintf(args, sizeof args, "d \"%s\" \"%s\"", arc, out);
      CHECK(xt_run(args, log) == 0 && xt_same_file(in, out),
            "resized %s is lossless at -%d", NAMES[f], lev);
    }
    for (lev = 8; lev <= 20; lev += 6) {
      snprintf(args, sizeof args, "-%d e \"%s\" \"%s\"", lev, in, arc);
      CHECK(xt_run(args, log) == 0, "resized %s encodes at -%d", NAMES[f], lev);
      b = slurp(arc, &n);
      for (at = 64; at < n; at += n / 24 + 1) {
        int rc;
        b[at] ^= 0x55;
        xt_spew(arc, b, n);
        snprintf(args, sizeof args, "-f d \"%s\" \"%s\"", arc, out);
        rc = xt_run(args, log);
        CHECK(rc == BLR_EXIT_OK || rc == BLR_EXIT_REFUSED,
              "%s archive at -%d, byte %lu flipped: exit %d", NAMES[f], lev,
              (unsigned long) at, rc);
        b[at] ^= 0x55;
      }
      xfree(b);
    }
  }
  xt_unlink(in);  xt_unlink(arc);  xt_unlink(out);  xt_unlink(log);
}

static void t_repeat(void) {
  static const struct { const char * name;  int flip, lev[4]; } R[] = {
    { "celt_st_128k.opus", 1, { 2, 12, 17, 20 } },
    { "surround51.opus", 1, { 2, 17, 20, 0 } },
    { "tone_stereo.ogg", 0, { 2, 12, 0, 0 } },
    { "sp_wb.spx", 0, { 2, 12, 0, 0 } }
  };
  const char * in = xt_tmp("rep.ogg"), * arc = xt_tmp("rep.blr");
  const char * out = xt_tmp("rep.out"), * log = xt_tmp("rep.log");
  char args[8192];
  int f, j, lev;
  xt_section_begin("cli repeated packets");
  for (f = 0; f < (int) ARRAY_LEN(R); f++) {
    const char * one = xt_fixture(xt_data, R[f].name);
    sz n, at, got, single;
    u8 * b = slurp(one, &n);
    u8 * body = xcalloc(1, 2 * 65025);
    obuf o = { NULL, 0, 0 };
    ogg_page p;
    u32 seq = 0;
    int pass, k = 0;
    for (pass = 0; pass < 4; pass++)
      for (at = 0; at < n && (got = ogg_parse(&p, b + at, n - at)) != 0; at += got) {
        sz to = 0;
        int i;
        if (p.seq < 2 && pass) continue;
        memcpy(body, b + at + OGG_HDRMIN + p.nseg, p.blen);
        Fi(p.np,
          if (pass == 2 && p.seq >= 2 && k++ % 3 == 1 && p.plen[i] > 32 &&
              R[f].flip)
            body[to + p.plen[i] / 2] ^= 0x10;
          to += p.plen[i]);
        p.seq = seq++;  p.type = (u8) (p.type & ~4);
        ob_page(&o, &p, body);
      }
    CHECK(k > 16, "%s: %d packets", R[f].name, k);
    xt_spew(in, o.b, o.n);  xfree(o.b);  xfree(body);  xfree(b);
    for (j = 0; j < 4 && (lev = R[f].lev[j]) != 0; j++) {
      snprintf(args, sizeof args, "-%d -f e \"%s\" \"%s\"", lev, one, arc);
      CHECK(xt_run(args, log) == 0, "%s encodes at -%d", R[f].name, lev);
      xfree(slurp(arc, &single));
      snprintf(args, sizeof args, "-%d -f e \"%s\" \"%s\"", lev, in, arc);
      CHECK(xt_run(args, log) == 0, "repeated %s encodes at -%d", R[f].name,
            lev);
      snprintf(args, sizeof args, "-f d \"%s\" \"%s\"", arc, out);
      CHECK(xt_run(args, log) == 0 && xt_same_file(in, out),
            "repeated %s is lossless at -%d", R[f].name, lev);
      b = slurp(arc, &n);
      CHECK(n < 2 * single, "repeated %s at -%d: %lu bytes, once %lu",
            R[f].name, lev, (unsigned long) n, (unsigned long) single);
      for (at = 64; at < n; at += n / 48 + 1) {
        int rc;
        b[at] ^= 0x55;
        xt_spew(arc, b, n);
        rc = xt_run(args, log);
        CHECK(rc == BLR_EXIT_OK || rc == BLR_EXIT_REFUSED,
              "%s archive at -%d, byte %lu flipped: exit %d", R[f].name, lev,
              (unsigned long) at, rc);
        b[at] ^= 0x55;
      }
      xfree(b);
    }
  }
  xt_unlink(in);  xt_unlink(arc);  xt_unlink(out);  xt_unlink(log);
}

static void t_levels(void) {
  static const char * const NAMES[] = {
    "lowbr.ogg", "sweep.ogg", "chain3.ogg", "vibrato.ogg",
    "silk_speech_12k.opus", "silk_mono_16k.opus", "hyb_mono_40k.opus",
    "celt_st_128k.opus"
  };
  static const char * const BAD[] = { "-0", "-21", "-100", "-04x" };
  const char * arc = xt_tmp("lev.blr");
  const char * out = xt_tmp("lev.out"), * log = xt_tmp("lev.log");
  char args[8192];
  int i, lev;
  xt_section_begin("cli levels");
  Fi(8,
    const char * in = xt_fixture(xt_data, NAMES[i]);
    for (lev = 1; lev <= 20; lev++) {
      snprintf(args, sizeof args, "-%d e \"%s\" \"%s\"", lev, in, arc);
      CHECK(xt_run(args, log) == 0, "%s encodes at -%d", NAMES[i], lev);
      snprintf(args, sizeof args, "d \"%s\" \"%s\"", arc, out);
      CHECK(xt_run(args, log) == 0 && xt_same_file(in, out),
            "%s is lossless at -%d", NAMES[i], lev);
    });
  Fi(4,
    snprintf(args, sizeof args, "%s e \"%s\" \"%s\"", BAD[i],
             xt_fixture(xt_data, NAMES[0]), arc);
    CHECK(xt_run(args, log) == BLR_EXIT_USAGE, "%s is a usage error", BAD[i]));
  xt_unlink(arc);  xt_unlink(out);  xt_unlink(log);
}

static int kind_of(const char * path) {
  sz n;
  u8 * a;
  arc_head h;
  int k;
  if (xt_file_size(path) < 0) return -1;
  a = slurp(path, &n);
  k = arc_head_get(a, n, &h) ? -1
    : h.kind << 8 | (h.kind == ARC_KOGG ? h.b : 0);
  xfree(a);
  return k;
}

static long hlen_of(const char * path) {
  sz n;
  u8 * a = slurp(path, &n);
  arc_head h;
  long r = arc_head_get(a, n, &h) ? -1 : (long) h.len;
  xfree(a);
  return r;
}

static int rt_kind(const char * in, const char * lev, long * size) {
  char args[8192];
  const char * log = xt_tmp("rob.log"), * arc = xt_tmp("rob.blr");
  const char * out = xt_tmp("rob.out");
  int k;
  xt_unlink(arc);  xt_unlink(out);
  snprintf(args, sizeof args, "%s e \"%s\" \"%s\"", lev, in, arc);
  if (xt_run(args, log)) {
    k = xt_file_size(arc) < 0 ? -1 : -2;
    xt_unlink(log);  xt_unlink(arc);
    return k;
  }
  k = kind_of(arc);
  if (size) *size = xt_file_size(arc);
  snprintf(args, sizeof args, "d \"%s\" \"%s\"", arc, out);
  if (xt_run(args, log) || !xt_same_file(in, out)) k = -2;
  xt_unlink(arc);  xt_unlink(out);  xt_unlink(log);
  return k;
}

#define K_OGG(k) ((k) >= 0 && (k) >> 8 == ARC_KOGG && !((k) & ARC_FSPEEX))
#define K_SPX(k) ((k) >= 0 && (k) >> 8 == ARC_KOGG && (k) & ARC_FSPEEX)
#define K_THEO(k) ((k) >= 0 && (k) >> 8 == ARC_KTHEO)

static void disguise(u8 * b, sz n) {
  sz at = 0, got;
  ogg_page p;
  while (at < n && (got = ogg_parse(&p, b + at, n - at)) != 0) {
    u8 * q = b + at + OGG_HDRMIN + p.nseg;
    if (p.type & 2 && p.blen > 7 && !memcmp(q + 1, "theora", 6)) {
      q[1] = 'x';  ogg_crc_set(b + at, got);
    }
    at += got;
  }
}

static void reserial(u8 * b, sz n, u32 x) {
  sz at = 0, got;
  ogg_page p;
  while (at < n && (got = ogg_parse(&p, b + at, n - at)) != 0) {
    wr32le(b + at + 14, p.serial ^ x);  ogg_crc_set(b + at, got);  at += got;
  }
}

static void repage(obuf * o, const u8 * src, sz len, sz room, int nhdr) {
  u8 * pk = xmalloc(len);
  sz * pl = NULL, npk = 0, cap = 0, gcap = 0, at = 0, got, nb = 0, cur = 0;
  sz k, i, off = 0, left, piece = 0;
  u32 * gr = NULL, serial = 0, seq = 0;
  ogg_page p, q;
  while (at < len && (got = ogg_parse(&p, src + at, len - at)) != 0) {
    const u8 * b = src + at + OGG_HDRMIN + p.nseg;
    serial = p.serial;
    Fi((sz) p.np,
      memcpy(pk + nb, b, p.plen[i]);  b += p.plen[i];
      nb += p.plen[i];  cur += p.plen[i];
      if (!(i == (sz) p.np - 1 && p.tail)) {
        pl = xgrow(pl, &cap, npk + 1, sizeof *pl, 256);
        gr = xgrow(gr, &gcap, npk + 1, sizeof *gr, 256);
        pl[npk] = cur;  gr[npk++] = p.glo;  cur = 0;
      });
    at += got;
  }
  memset(&q, 0, sizeof q);
  q.serial = serial;
  for (k = 0; k < (sz) nhdr && k < npk; k++) {
    q.type = (u8) (k ? 0 : 2);  q.seq = seq++;  q.np = 1;  q.plen[0] = (u32) pl[k];
    ob_page(o, &q, pk + off);  off += pl[k];
  }
  left = k < npk ? pl[k] : 0;
  while (k < npk) {
    sz used = 0, start = off;
    int nseg = 0;
    q.type = (u8) (q.tail ? 1 : 0);  q.np = 0;  q.tail = 0;  q.seq = seq++;
    q.glo = q.ghi = 0xFFFFFFFFUL;
    while (k < npk && nseg < OGG_MAXSEG && used < room) {
      sz sg = MIN(left, (sz) OGG_MAXSEG);
      piece += sg;  left -= sg;  used += sg;  nseg++;
      if (sg < OGG_MAXSEG) {
        q.plen[q.np++] = (u32) piece;  piece = 0;  q.glo = gr[k];  q.ghi = 0;
        k++;  left = k < npk ? pl[k] : 0;
      }
    }
    if (piece) { q.plen[q.np++] = (u32) piece;  q.tail = 1;  piece = 0; }
    if (k == npk && !q.tail) q.type |= 4;
    ob_page(o, &q, pk + start);  off = start + used;
  }
  xfree(pk);  xfree(pl);  xfree(gr);
}

static sz id3_tag(u8 * t, sz size, int footer, xt_rng * r) {
  sz i, body = size - 10 - (footer ? 10 : 0);
  memcpy(t, "ID3\4\0", 5);  t[5] = (u8) (footer ? 0x10 : 0);
  t[6] = (u8) (body >> 21 & 127);  t[7] = (u8) (body >> 14 & 127);
  t[8] = (u8) (body >> 7 & 127);  t[9] = (u8) (body & 127);
  Fi(body, t[10 + i] = (u8) xt_next(r, 256));
  if (footer) { memcpy(t + size - 10, t, 10);  memcpy(t + size - 10, "3DI", 3); }
  return size;
}

static void t_leading(void) {
  const char * in = xt_tmp("lead.ogg");
  sz na, no, i;
  u8 * a = slurp(xt_fixture(xt_data, "lowbr.ogg"), &na);
  u8 * op = slurp(xt_fixture(xt_data, "silk_mono_16k.opus"), &no);
  u8 * t = xmalloc(80000);
  long plain = 0, tagged = 0;
  obuf o;
  xt_rng r;
  int k;
  xt_section_begin("cli leading bytes");
  xt_seed(&r, 12);

  k = rt_kind(xt_fixture(xt_data, "lowbr.ogg"), "-4", &plain);
  Fi(2,
    sz tl = id3_tag(t, i ? 70000 : 3000, (int) i, &r);
    o.b = NULL;  o.n = o.cap = 0;
    ob_put(&o, t, tl);  ob_put(&o, a, na);
    xt_spew(in, o.b, o.n);
    k = rt_kind(in, "-4", &tagged);
    CHECK(K_OGG(k) && !(k & ARC_FOPUS) && k & ARC_FGAPS,
          "Vorbis after a %lu-byte ID3v2 tag: kind %d", (unsigned long) tl, k);
    CHECK(tagged <= plain + (long) (tl + tl / 50) + 128,
          "Vorbis after an ID3v2 tag: %ld bytes, %ld without the tag",
          tagged, plain);
    xfree(o.b));

  o.b = NULL;  o.n = o.cap = 0;
  Fi(100, t[i] = (u8) xt_next(&r, 256));
  ob_put(&o, t, 100);  ob_put(&o, op, no);
  xt_spew(in, o.b, o.n);
  k = rt_kind(in, "-4", NULL);
  CHECK(K_OGG(k) && k & ARC_FOPUS && k & ARC_FGAPS,
        "Opus after 100 junk bytes: kind %d", k);
  xfree(o.b);

  o.b = NULL;  o.n = o.cap = 0;
  Fi(70000, t[i] = (u8) (xt_next(&r, 255) + 1));
  ob_put(&o, t, 70000);  ob_put(&o, a, na);
  xt_spew(in, o.b, o.n);
  CHECK(rt_kind(in, "-4", NULL) == -1,
        "an Ogg stream after 70000 junk bytes is not found");
  xfree(o.b);

  k = rt_kind(xt_fixture(xt_data, "cbr128_tags.mp3"), "-4", NULL);
  CHECK(k >> 8 == ARC_KMP3, "an MP3 file with an ID3v2 tag: kind %d", k);
  xfree(a);  xfree(op);  xfree(t);
  xt_unlink(in);
}

static sz header_end(const u8 * b, sz n, int npk) {
  sz at = 0, got;
  ogg_page p;
  int i;
  while (at < n && (got = ogg_parse(&p, b + at, n - at)) != 0) {
    Fi(p.np, if (!(i == p.np - 1 && p.tail) && !--npk) return at + got);
    at += got;
  }
  return n;
}

static void t_cut_packets(void) {
  static const struct { const char * name;  sz room;  int nhdr; } FX[] = {
    { "surround51.ogg", 500, 3 }, { "surround51.opus", 1500, 2 },
    { "surround71.ogg", 1500, 3 }
  };
  static const char * const CUT[] = { "vorbis_cut.ogg", "opus_cut.opus" };
  const char * in = xt_tmp("cut.ogg");
  int f, i, k, tails;
  xt_section_begin("cli cut packets");
  Fi(2,
    k = rt_kind(xt_fixture(xt_data, CUT[i]), "-4", NULL);
    CHECK(K_OGG(k) && k & ARC_FEXT, "%s: kind %d", CUT[i], k));
  for (f = 0; f < (int) ARRAY_LEN(FX); f++) {
    sz n, he, cut, at = 0, got;
    u8 * b = slurp(xt_fixture(xt_data, FX[f].name), &n);
    obuf o;
    ogg_page p;
    int ok = 0, ext = 0, tries = 0;
    o.b = NULL;  o.n = o.cap = 0;
    repage(&o, b, n, FX[f].room, FX[f].nhdr);
    for (tails = 0; at < o.n && (got = ogg_parse(&p, o.b + at, o.n - at)); at += got)
      tails += p.tail;
    CHECK(tails > 0, "%s: repaged with packets across pages", FX[f].name);
    he = header_end(o.b, o.n, FX[f].nhdr);
    for (cut = he + 1; cut < o.n; cut += (o.n - he) / 23 + 1) {
      xt_spew(in, o.b, cut);
      k = rt_kind(in, "-4", NULL);
      tries++;
      ok += K_OGG(k);  ext += K_OGG(k) && k & ARC_FEXT;
      if (!K_OGG(k))
        CHECK(0, "%s cut at %lu of %lu: kind %d", FX[f].name,
              (unsigned long) cut, (unsigned long) o.n, k);
    }
    CHECK(ok == tries && ext > 0, "%s: %d of %d cuts round-trip, %d strip",
          FX[f].name, ok, tries, ext);
    xt_spew(in, o.b, he - 1);
    k = rt_kind(in, "-4", NULL);
    CHECK(k == -1, "%s cut inside its headers: kind %d", FX[f].name, k);
    if (!f) {
      sz nt, pa[257];
      u8 * t = slurp(xt_fixture(xt_data, "tiny.ogg"), &nt);
      int np = page_list(o.b, o.n, pa, 256), j;
      for (j = np - 1; j > 0; j--) {
        ogg_parse(&p, o.b + pa[j - 1], o.n - pa[j - 1]);
        if (p.tail) break;
      }
      o.n = pa[j] + (pa[j + 1] - pa[j]) / 2;
      ob_put(&o, t, nt);
      xt_spew(in, o.b, o.n);
      k = rt_kind(in, "-4", NULL);
      CHECK(j > 0 && K_OGG(k) && k & ARC_FEXT,
            "a link cut inside a packet, then another link: kind %d", k);
      xfree(t);
    }
    xfree(o.b);  xfree(b);
  }
  xt_unlink(in);
}

static void interleave(obuf * o, const u8 * a, sz na, const u8 * b, sz nb) {
  sz pa[257], pb[257];
  int ka = page_list(a, na, pa, 256), kb = page_list(b, nb, pb, 256), i = 0,
      j = 0;
  ob_put(o, a, pa[1]);  ob_put(o, b, pb[1]);
  for (i = j = 1; i < ka || j < kb;) {
    if (i < ka) { ob_put(o, a + pa[i], pa[i + 1] - pa[i]);  i++; }
    if (j < kb && (j < i || i >= ka)) { ob_put(o, b + pb[j], pb[j + 1] - pb[j]);  j++; }
  }
}

static sz mix_header_end(const u8 * b, sz n) {
  u32 ser[8];
  int need[8], ns = 0, i, left = 0;
  sz at = 0, got;
  ogg_page p;
  while (at < n && (got = ogg_parse(&p, b + at, n - at)) != 0) {
    const u8 * body = b + at + OGG_HDRMIN + p.nseg;
    Fi(ns, if (ser[i] == p.serial) break);
    if (i == ns && ns < 8 && p.type & 2) {
      ser[ns] = p.serial;
      need[ns++] = !memcmp(body, "\001vorbis", 7) ? 3 : 2;  left++;
    }
    at += got;
    if (i < ns && need[i] > 0) {
      int k, whole = 0;
      Fk(p.np, whole += !(k == p.np - 1 && p.tail));
      need[i] -= whole;
      if (need[i] <= 0 && !--left) return at;
    }
  }
  return n;
}

static void t_mixed(void) {
  const char * in = xt_tmp("mix.ogg");
  sz na, nx, nv, nt, i, he, cut;
  u8 * a = slurp(xt_fixture(xt_data, "lowbr.ogg"), &na);
  u8 * x = slurp(xt_fixture(xt_data, "silk_mono_16k.opus"), &nx);
  u8 * v = slurp(xt_fixture(xt_data, "tiny.ogg"), &nv);
  u8 * tvo = slurp(xt_fixture(xt_data, "theora_vorbis_opus.ogv"), &nt);
  long sa = 0, sx = 0, sv = 0, sm = 0;
  obuf o, r;
  int k, ok = 0, bad = 0, refused = 0, late = 0;
  xt_section_begin("cli mixed Vorbis and Opus");
  reserial(v, nv, 0x0F0F0001UL);
  rt_kind(xt_fixture(xt_data, "lowbr.ogg"), "-4", &sa);
  rt_kind(xt_fixture(xt_data, "silk_mono_16k.opus"), "-4", &sx);
  rt_kind(xt_fixture(xt_data, "tiny.ogg"), "-4", &sv);

  o.b = NULL;  o.n = o.cap = 0;
  interleave(&o, a, na, x, nx);
  xt_spew(in, o.b, o.n);
  k = rt_kind(in, "-4", &sm);
  CHECK(K_OGG(k) && k & ARC_FOPUS && k & ARC_FEXT && !(k & ARC_FGAPS),
        "interleaved Vorbis and Opus: kind %d", k);
  CHECK(sm <= sa + sx + 64, "interleaved Vorbis and Opus: %ld bytes, "
        "%ld and %ld apart", sm, sa, sx);
  xfree(o.b);

  o.b = NULL;  o.n = o.cap = 0;
  interleave(&o, x, nx, a, na);
  xt_spew(in, o.b, o.n);
  k = rt_kind(in, "-4", NULL);
  CHECK(K_OGG(k) && k & ARC_FOPUS && k & ARC_FEXT,
        "interleaved Opus and Vorbis: kind %d", k);
  xfree(o.b);

  o.b = NULL;  o.n = o.cap = 0;
  ob_put(&o, v, nv);  ob_put(&o, x, nx);  ob_put(&o, a, na);
  xt_spew(in, o.b, o.n);
  k = rt_kind(in, "-4", &sm);
  CHECK(K_OGG(k) && k & ARC_FOPUS && k & ARC_FEXT && !(k & ARC_FGAPS),
        "a chain of Vorbis, Opus and Vorbis: kind %d", k);
  CHECK(sm <= sa + sx + sv + 96, "a chain of Vorbis, Opus and Vorbis: "
        "%ld bytes, %ld apart", sm, sa + sx + sv);
  xfree(o.b);

  o.b = NULL;  o.n = o.cap = 0;
  interleave(&o, a, na, x, nx);
  r.b = NULL;  r.n = r.cap = 0;
  interleave(&r, x, nx, v, nv);
  reserial(r.b, r.n, 0x00770077UL);
  ob_put(&o, r.b, r.n);
  xt_spew(in, o.b, o.n);
  k = rt_kind(in, "-4", NULL);
  CHECK(K_OGG(k) && k & ARC_FOPUS && k & ARC_FEXT,
        "a chain of two links, each Vorbis and Opus: kind %d", k);
  xfree(r.b);
  rt_kind(in, "-1", &sm);
  CHECK(sm > 0, "the same chain at -1");
  xfree(o.b);

  Fi(2,
    k = rt_kind(xt_fixture(xt_data, "theora_vorbis_opus.ogv"), i ? "-8" : "-1",
                &sv);
    CHECK(K_THEO(k), "Theora, Vorbis and Opus from a muxer at %s: kind %d",
          i ? "-8" : "-1", k);
    { u8 * c = xmalloc(nt);
      memcpy(c, tvo, nt);  disguise(c, nt);  xt_spew(in, c, nt);  xfree(c); }
    k = rt_kind(in, i ? "-8" : "-1", &sm);
    CHECK(K_OGG(k) && k & ARC_FOPUS && k & ARC_FEXT && k & ARC_FGAPS,
          "an unknown stream, Vorbis and Opus from a muxer at %s: kind %d",
          i ? "-8" : "-1", k);
    CHECK(sv < sm, "Theora takes %ld bytes, %ld as an unknown stream", sv, sm));

  Fi(nt / 97 + 1,
    cut = 1 + i * 97;
    if (cut >= nt) break;
    xt_spew(in, tvo, cut);
    k = rt_kind(in, "-4", NULL);
    if (!K_THEO(k) && !(k == -1 && cut < 100)) bad++);
  CHECK(!bad, "cut files with Theora, Vorbis and Opus: %d wrong", bad);
  bad = 0;

  disguise(tvo, nt);
  Fi(2,
    k = rt_kind(xt_fixture(xt_data, "mux_vs.ogg"), i ? "-8" : "-1", NULL);
    CHECK(K_SPX(k) && k & ARC_FEXT, "Vorbis and Speex at %s: kind %d",
          i ? "-8" : "-1", k);
    k = rt_kind(xt_fixture(xt_data, "sp_vbr.spx"), i ? "-20" : "-2", NULL);
    CHECK(K_SPX(k), "Speex at %s: kind %d", i ? "-20" : "-2", k));
  { sz nq;
    u8 * vs = slurp(xt_fixture(xt_data, "mux_vs.ogg"), &nq);
    const sz end = mix_header_end(vs, nq);
    bad = 0;
    CHECK(end < nq * 2 / 3, "the headers of the Speex mux end early");
    Fi(nq / 97,
      const sz n = (sz) (i + 1) * 97;
      xt_spew(in, vs, n);
      k = rt_kind(in, i & 1 ? "-9" : "-2", NULL);
      if (!K_SPX(k) && !K_OGG(k) && !(k == -1 && n < end)) bad++);
    CHECK(!bad, "cut files with Vorbis and Speex: %d wrong", bad);
    bad = 0;  xfree(vs); }
  { sz nq, b;
    u8 * vs = slurp(xt_fixture(xt_data, "th_speex.ogv"), &nq);
    ogg_page p;
    k = rt_kind(xt_fixture(xt_data, "th_speex.ogv"), "-8", &sv);
    CHECK(K_THEO(k), "Theora and Speex: kind %d", k);
    for (b = 0; b < nq; b += ogg_parse(&p, vs + b, nq - b)) {
      u8 * q = vs + b + OGG_HDRMIN + vs[b + 26];
      if (!memcmp(q, "Speex   ", 8)) {
        q[0] = 'x';
        ogg_crc_set(vs + b, ogg_parse(&p, vs + b, nq - b));
        break;
      }
    }
    xt_spew(in, vs, nq);  xfree(vs);
    k = rt_kind(in, "-8", &sm);
    CHECK(K_THEO(k) && sv < sm, "Speex next to Theora takes %ld bytes, %ld as "
          "an unknown stream", sv, sm); }

  he = mix_header_end(tvo, nt);
  CHECK(he > 0 && he < nt / 2, "the headers of the muxed fixture end early");
  for (cut = 1; cut < nt; cut += nt / 97 + 1) {
    xt_spew(in, tvo, cut);
    k = rt_kind(in, "-4", NULL);
    if (K_OGG(k)) ok++;
    else if (k == -1 && cut < he) refused++;
    else if (k == -1) late++;
    else bad++;
  }
  CHECK(!bad && !late && ok > 40,
        "cut muxed files: %d round-trip, %d refused in headers, %d refused "
        "later, %d wrong", ok, refused, late, bad);
  xfree(a);  xfree(x);  xfree(v);  xfree(tvo);
  xt_unlink(in);
}

static void clear_eos(u8 * b, sz n) {
  sz at = 0, got;
  ogg_page p;
  while (at < n && (got = ogg_parse(&p, b + at, n - at)) != 0) {
    b[at + 5] = (u8) (b[at + 5] & ~4);  ogg_crc_set(b + at, got);  at += got;
  }
}

static void by_seq(obuf * o, const u8 * b, sz n) {
  sz at, got;
  u32 s;
  int more = 1;
  ogg_page p;
  for (s = 0; more; s++)
    for (more = 0, at = 0; at < n && (got = ogg_parse(&p, b + at, n - at));
         at += got) {
      if (p.seq == s) ob_put(o, b + at, got);
      more |= p.seq > s;
    }
}

static void t_chains(void) {
  const char * in = xt_tmp("chain.ogg");
  const char * lf = "o07-chain-of-66-links.opus", * mf = "o08-mixed-chain.ogg";
  sz nl, nm, nf;
  u8 * l, * m, * f;
  obuf o;
  int k;
  xt_section_begin("cli long and mixed chains");
  if (!xt_regress) {
    CHECK(0, "BLR_TEST_REGRESS must be set");  return;
  }
  l = slurp(xt_fixture(xt_regress, lf), &nl);
  m = slurp(xt_fixture(xt_regress, mf), &nm);
  f = slurp(xt_fixture(xt_data, "mono_ff.oga"), &nf);
  k = rt_kind(xt_fixture(xt_regress, lf), "-4", NULL);
  CHECK(K_OGG(k) && k & ARC_FOPUS && !(k & (ARC_FGAPS | ARC_FEXT)),
        "a chain of 66 Opus links codes every link: kind %d", k);
  k = rt_kind(xt_fixture(xt_regress, mf), "-4", NULL);
  CHECK(K_OGG(k) && k & ARC_FOPUS && k & ARC_FEXT && !(k & ARC_FGAPS),
        "a chain of Vorbis, Opus and Speex links codes every link: kind %d",
        k);

  o.b = NULL;  o.n = o.cap = 0;
  ob_put(&o, l, nl);  ob_put(&o, m, nm);
  xt_spew(in, o.b, o.n);
  k = rt_kind(in, "-4", NULL);
  CHECK(K_OGG(k) && k & ARC_FOPUS && k & ARC_FEXT && !(k & ARC_FGAPS),
        "a chain of 72 links of three codecs codes every link: kind %d", k);
  ob_put(&o, f, nf);
  xt_spew(in, o.b, o.n);
  k = rt_kind(in, "-4", NULL);
  CHECK(K_OGG(k) && k & ARC_FOPUS && k & ARC_FGAPS,
        "a FLAC link after them is stored: kind %d", k);
  o.n = 0;
  ob_put(&o, f, nf);  ob_put(&o, m, nm);
  xt_spew(in, o.b, o.n);
  k = rt_kind(in, "-4", NULL);
  CHECK(k >= 0 && k >> 8 == ARC_KFLAC,
        "a mixed chain after a FLAC link round-trips: kind %d", k);

  o.n = 0;
  by_seq(&o, l, nl);
  xt_spew(in, o.b, o.n);
  k = rt_kind(in, "-4", NULL);
  CHECK(K_OGG(k) && k & ARC_FOPUS && k & ARC_FEXT && k & ARC_FGAPS,
        "66 Opus streams at once round-trip with the excess stored: kind %d",
        k);
  clear_eos(l, nl);
  xt_spew(in, l, nl);
  k = rt_kind(in, "-4", NULL);
  CHECK(K_OGG(k) && k & ARC_FOPUS && !(k & ARC_FGAPS),
        "a chain of 66 Opus links without end pages codes every link: "
        "kind %d", k);
  xfree(o.b);  xfree(l);  xfree(m);  xfree(f);
  xt_unlink(in);
}

static void t_mux(void) {
  const char * in = xt_tmp("mux.ogg");
  sz na, nb, nt, nx, ny, at[257];
  u8 * a = slurp(xt_fixture(xt_data, "lowbr.ogg"), &na);
  u8 * b = slurp(xt_fixture(xt_data, "tiny.ogg"), &nb);
  u8 * tv = slurp(xt_fixture(xt_data, "theora_vorbis.ogv"), &nt);
  u8 * x = slurp(xt_fixture(xt_data, "silk_mono_16k.opus"), &nx);
  u8 * y = slurp(xt_fixture(xt_data, "silence_st_64k.opus"), &ny);
  long sa = 0, sb = 0, sm = 0;
  obuf o;
  ogg_page p;
  int k, np;
  xt_section_begin("cli multiplexed streams");
  reserial(b, nb, 0x5A5A0001UL);  reserial(y, ny, 0x00A50003UL);

  rt_kind(xt_fixture(xt_data, "lowbr.ogg"), "-4", &sa);
  xt_spew(in, b, nb);  rt_kind(in, "-4", &sb);
  o.b = NULL;  o.n = o.cap = 0;
  interleave(&o, a, na, b, nb);
  xt_spew(in, o.b, o.n);
  k = rt_kind(in, "-4", &sm);
  CHECK(K_OGG(k) && k & ARC_FEXT && !(k & ARC_FOPUS),
        "two interleaved Vorbis streams: kind %d", k);
  CHECK(sm <= sa + sb + 64, "two interleaved Vorbis streams: %ld bytes, "
        "%ld and %ld apart", sm, sa, sb);
  xfree(o.b);

  o.b = NULL;  o.n = o.cap = 0;
  interleave(&o, x, nx, y, ny);
  xt_spew(in, o.b, o.n);
  k = rt_kind(in, "-4", NULL);
  CHECK(K_OGG(k) && k & ARC_FEXT && k & ARC_FOPUS,
        "two interleaved Opus streams: kind %d", k);
  xfree(o.b);

  k = rt_kind(xt_fixture(xt_data, "theora_vorbis.ogv"), "-4", NULL);
  CHECK(K_THEO(k), "Theora and Vorbis: kind %d", k);
  disguise(tv, nt);
  xt_spew(in, tv, nt);
  k = rt_kind(in, "-4", NULL);
  CHECK(K_OGG(k) && k & ARC_FGAPS, "an unknown stream and Vorbis: kind %d", k);

  np = page_list(tv, nt, at, 256);
  o.b = NULL;  o.n = o.cap = 0;
  ob_put(&o, tv + at[1], at[2] - at[1]);  ob_put(&o, tv, at[1]);
  ob_put(&o, tv + at[2], nt - at[2]);
  xt_spew(in, o.b, o.n);
  k = rt_kind(in, "-4", NULL);
  CHECK(np > 4 && K_OGG(k) && k & ARC_FGAPS,
        "Vorbis before an unknown stream: kind %d", k);
  { u8 * c = xmalloc(o.n);
    memcpy(c, o.b, o.n);  ob_put(&o, c, nt);  xfree(c); }
  reserial(o.b + nt, nt, 0x33UL);
  xt_spew(in, o.b, o.n);
  k = rt_kind(in, "-4", NULL);
  CHECK(K_OGG(k) && k & ARC_FGAPS, "a chain of two multiplexed links: kind %d", k);
  xfree(o.b);  xfree(tv);

  tv = slurp(xt_fixture(xt_data, "theora_vorbis.ogv"), &nt);
  np = page_list(tv, nt, at, 256);
  o.b = NULL;  o.n = o.cap = 0;
  ob_put(&o, tv + at[1], at[2] - at[1]);  ob_put(&o, tv, at[1]);
  ob_put(&o, tv + at[2], nt - at[2]);
  xt_spew(in, o.b, o.n);
  k = rt_kind(in, "-4", NULL);
  CHECK(np > 4 && K_THEO(k), "Vorbis before Theora: kind %d", k);
  ob_put(&o, tv, nt);
  reserial(o.b + nt, nt, 0x33UL);
  xt_spew(in, o.b, o.n);
  k = rt_kind(in, "-4", NULL);
  CHECK(K_THEO(k), "a chain of two links with Theora: kind %d", k);
  xfree(o.b);

  { static const u8 fishead[64] = "fishead\0\3\0";
    u8 bone[80];
    np = page_list(a, na, at, 256);
    o.b = NULL;  o.n = o.cap = 0;
    memset(&p, 0, sizeof p);
    p.type = 2;  p.serial = 0x5CE1E7UL;  p.np = 1;  p.plen[0] = sizeof fishead;
    ob_page(&o, &p, fishead);
    ob_put(&o, a, at[1]);
    memset(bone, 0, sizeof bone);  memcpy(bone, "fisbone", 8);
    p.type = 0;  p.seq = 1;  p.plen[0] = sizeof bone;  ob_page(&o, &p, bone);
    p.type = 4;  p.seq = 2;  p.np = 0;  ob_page(&o, &p, bone);
    ob_put(&o, a + at[1], na - at[1]);
    xt_spew(in, o.b, o.n);
    k = rt_kind(in, "-4", NULL);
    CHECK(K_OGG(k) && k & ARC_FGAPS, "Skeleton and Vorbis: kind %d", k);
    xfree(o.b); }

  o.b = NULL;  o.n = o.cap = 0;
  interleave(&o, a, na, x, nx);
  xt_spew(in, o.b, o.n);
  k = rt_kind(in, "-4", NULL);
  CHECK(K_OGG(k) && k & ARC_FOPUS && k & ARC_FEXT && !(k & ARC_FGAPS),
        "Vorbis with an Opus stream codes both: kind %d", k);
  xfree(o.b);
  xfree(a);  xfree(b);  xfree(tv);  xfree(x);  xfree(y);
  xt_unlink(in);
}

static void t_special(void) {
#ifdef XT_POSIX
  static const struct { const char * name;  int scratch; } F[] = {
    { "tiny.ogg", 0 }, { "chain3.ogg", 0 }, { "silence_st_64k.opus", 0 },
    { "cbr128_tags.mp3", 0 }, { "theora_vorbis.ogv", 1 },
    { "vorbis_cut.ogg", 1 }, { "opus_cut.opus", 1 }, { "mux_vv.ogg", 1 },
    { "mux_vo_chain.ogg", 1 }, { "theora_vorbis_opus.ogv", 1 },
    { "th_420.ogv", 0 }, { "th_flac.ogv", 0 },
    { "sp_uwb.spx", 0 }, { "mux_vs.ogg", 1 }
  };
  const char * in = xt_tmp("sp.ogg");
  sz i, na, nb;
  u8 * a, * b;
  obuf o;
  xt_section_begin("cli special outputs");
  Fi(sizeof F / sizeof *F,
    special_ok(xt_fixture(xt_data, F[i].name), F[i].name, F[i].scratch));
  a = slurp(xt_fixture(xt_data, "sweep.ogg"), &na);
  o.b = NULL;  o.n = o.cap = 0;
  ob_put(&o, (const u8 *) "ID3\3\0\0\0\0\0\x10", 10);
  { u8 z[16];  memset(z, 0, sizeof z);  ob_put(&o, z, 16); }
  ob_put(&o, a, na);
  xt_spew(in, o.b, o.n);
  special_ok(in, "an ID3v2 tag before Vorbis", 1);
  xfree(o.b);  xfree(a);
  a = slurp(xt_fixture(xt_data, "tiny.ogg"), &na);
  b = slurp(xt_fixture(xt_data, "silence_st_64k.opus"), &nb);
  o.b = NULL;  o.n = o.cap = 0;
  ob_put(&o, a, na);  ob_put(&o, b, nb);
  xt_spew(in, o.b, o.n);
  special_ok(in, "Vorbis then Opus", 0);
  o.n = 0;
  ob_put(&o, (const u8 *) "junk before the first page", 26);
  ob_put(&o, a, na);  ob_put(&o, b, nb);
  xt_spew(in, o.b, o.n);
  special_ok(in, "junk, Vorbis then Opus", 1);
  o.n = 0;
  ob_put(&o, b, nb);  ob_put(&o, a, na);  ob_put(&o, a, na);
  reserial(o.b + nb + na, na, 0x00330001UL);
  xt_spew(in, o.b, o.n);
  special_ok(in, "Opus then two Vorbis links", 0);
  o.n = 0;
  ob_put(&o, a, na);  ob_put(&o, b, nb);  ob_put(&o, a, na);
  reserial(o.b + nb + na, na, 0x00330001UL);
  xt_spew(in, o.b, o.n);
  special_ok(in, "Vorbis, Opus and Vorbis again", 1);
  xfree(a);
  a = slurp(xt_fixture(xt_data, "celt_st_128k.opus"), &na);
  o.n = 0;
  ob_put(&o, (const u8 *) "junk before the first page", 26);
  ob_put(&o, a, na);
  xt_spew(in, o.b, o.n);
  reader_quits(in);
  dash_kept(in);
  if (!xt_wasi) stdout_alias(xt_fixture(xt_data, "chain3.ogg"));
  std_paths(xt_fixture(xt_data, "chain3.ogg"));
  stdin_private(xt_fixture(xt_data, "chain3.ogg"));
  xfree(a);
  a = slurp(xt_fixture(xt_data, "crc_lr48k.mp3"), &na);
  o.n = 0;
  Fi(48, ob_put(&o, a, na));
  xt_spew(in, o.b, o.n);
  pipe_encode(in, "an MP3 file with an archive over 1 MiB");
  xfree(o.b);  xfree(a);  xfree(b);  xt_unlink(in);
#endif
}

#ifdef XT_POSIX
static int mtime_is(const char * path, long t, unsigned mode) {
  struct stat st;
  return !stat(path, &st) && (long) st.st_mtime == t &&
         (!mode || (st.st_mode & 07777) == mode);
}
#endif

static void t_details(void) {
#ifdef XT_POSIX
  char args[8192];
  const char * in = xt_tmp("dt.ogg"), * arc = xt_tmp("dt.blr");
  const char * out = xt_tmp("dt.out"), * log = xt_tmp("dt.log");
  struct utimbuf u;
  struct stat st;
  arc_head h;
  sz n;
  u8 * a = slurp(xt_fixture(xt_data, "tiny.ogg"), &n);
  xt_section_begin("cli file details");
  xt_spew(in, a, n);  xfree(a);
  u.actime = u.modtime = 1234567890;
  if (chmod(in, 0640) || utime(in, &u) || stat(in, &st)) {
    CHECK(0, "set the time and mode of a file");  return;
  }
  snprintf(args, sizeof args, "-1 e \"%s\" \"%s\"", in, arc);
  CHECK(xt_run(args, log) == 0, "a file with details encodes");
  a = slurp(arc, &n);
  CHECK(!arc_head_get(a, n, &h) && h.meta.sec == 1234567890 &&
        (xt_wasi ? h.meta.has == FM_TIME
                 : h.meta.has == FM_ALL && h.meta.mode == 0640 &&
                   h.meta.uid == (u32) st.st_uid &&
                   h.meta.gid == (u32) st.st_gid),
        "the archive stores the time, mode and owner");
  CHECK(mtime_is(arc, 1234567890, xt_wasi ? 0 : 0640),
        "the archive file takes the time and mode of the input");
  u.actime = u.modtime = 1000000000;  utime(arc, &u);
  snprintf(args, sizeof args, "d \"%s\" \"%s\"", arc, out);
  CHECK(xt_run(args, log) == 0 && xt_same_file(in, out) &&
        mtime_is(out, 1234567890, xt_wasi ? 0 : 0640),
        "decoding restores the stored time and mode");
  xt_unlink(out);
  snprintf(args, sizeof args, "-n d \"%s\" \"%s\"", arc, out);
  CHECK(xt_run(args, log) == 0 && !mtime_is(out, 1234567890, 0),
        "-n does not restore the details");
  if (getuid() && !xt_wasi) {
    wr32le(a + h.len - 8, 0);  wr32le(a + h.len - 12, 04755);
    xt_spew(arc, a, n);
    xt_unlink(out);
    snprintf(args, sizeof args, "d \"%s\" \"%s\"", arc, out);
    CHECK(xt_run(args, log) == 0 && mtime_is(out, 1234567890, 0755),
          "set-user-ID is dropped when the owner cannot be restored");
  }
  xfree(a);
  snprintf(args, sizeof args, "-n -f -1 e \"%s\" \"%s\"", in, arc);
  CHECK(xt_run(args, log) == 0, "an encode with -n");
  a = slurp(arc, &n);
  CHECK(!arc_head_get(a, n, &h) && !h.meta.has && h.len == ARC_HDRMIN,
        "-n stores no details");
  xfree(a);
  u.actime = u.modtime = 1000000000;  utime(arc, &u);
  xt_unlink(out);
  snprintf(args, sizeof args, "d \"%s\" \"%s\"", arc, out);
  CHECK(xt_run(args, log) == 0 && mtime_is(out, 1000000000, 0),
        "without stored details the output takes the time of the archive");
  { u8 * c;
    a = slurp(arc, &n);  c = xmalloc(n + 12);
    memcpy(c, a, ARC_HDRMIN);  c[ARC_AT_META] = FM_TIME;
    wr64le(c + ARC_HDRMIN, 1234567890);  wr32le(c + ARC_HDRMIN + 8, 0);
    memcpy(c + ARC_HDRMIN + 12, a + ARC_HDRMIN, n - ARC_HDRMIN);
    xt_spew(arc, c, n + 12);  xfree(c);  xfree(a); }
  chmod(arc, 0600);  xt_unlink(out);
  CHECK(xt_run(args, log) == 0 && xt_same_file(in, out) &&
        mtime_is(out, 1234567890, (unsigned) plain_mode()),
        "a stored time without a mode leaves the default mode");
  xt_unlink(out);
  snprintf(args, sizeof args, "-n d \"%s\" \"%s\"", arc, out);
  CHECK(xt_run(args, log) == 0 && file_mode(out) == plain_mode(),
        "-n gives the output the default mode");
  xt_unlink(in);  xt_unlink(arc);  xt_unlink(out);  xt_unlink(log);
#endif
}

static void t_stored(void) {
  char args[8192];
  const char * in = xt_tmp("store.opus"), * arc = xt_tmp("store.blr");
  const char * out = xt_tmp("store.out"), * log = xt_tmp("store.log");
  sz n, at[64], m, i;
  u8 * op = slurp(xt_fixture(xt_data, "silk_mono_16k.opus"), &n), * tags, * a;
  ogg_page p;
  obuf o;
  xt_rng r;
  xt_section_begin("cli stored files");
  xt_seed(&r, 99);
  page_list(op, n, at, 63);
  tags = xmalloc(20028);
  memcpy(tags, "OpusTags\4\0\0\0test\1\0\0\0", 20);
  wr32le(tags + 20, 20000);
  Fi(20000, tags[24 + i] = (u8) xt_next(&r, 256));
  o.b = NULL;  o.n = o.cap = 0;
  ob_put(&o, op, at[1]);
  ogg_parse(&p, op + at[1], n - at[1]);
  p.np = 1;  p.tail = 0;  p.plen[0] = 20024;
  ob_page(&o, &p, tags);
  ob_put(&o, op + at[2], at[3] - at[2]);
  xt_spew(in, o.b, o.n);
  snprintf(args, sizeof args, "-8 e \"%s\" \"%s\"", in, arc);
  { int rc = xt_run(args, log), k = rc ? -1 : kind_of(arc);
    CHECK(!rc && k >> 8 == ARC_KSTORE &&
          xt_file_size(arc) == (long) o.n + hlen_of(arc),
          "an Opus file of random comments is stored: kind %d, %ld bytes of %lu",
          k, xt_file_size(arc), (unsigned long) o.n); }
  snprintf(args, sizeof args, "d \"%s\" \"%s\"", arc, out);
  CHECK(xt_run(args, log) == 0 && xt_same_file(in, out),
        "a stored file expands");
#ifdef XT_POSIX
  special_ok(in, "a stored file", 0);
  pipe_encode(in, "a stored file");
#endif
  a = slurp(arc, &m);
  a[m - 7] ^= 4;  xt_spew(arc, a, m);
  xt_unlink(out);
  CHECK(xt_run(args, log) == BLR_EXIT_REFUSED &&
        xt_file_contains(log, "checksum mismatch") && xt_file_size(out) < 0,
        "a damaged stored file is refused");
  xt_spew(arc, a, m - 1);
  CHECK(xt_run(args, log) == BLR_EXIT_REFUSED && xt_file_size(out) < 0,
        "a cut stored file is refused");
  snprintf(args, sizeof args, "-8 e \"%s\" \"%s\"",
           xt_fixture(xt_data, "lowbr.ogg"), arc);
  { int rc = xt_run(args, log);
    CHECK(!rc && kind_of(arc) >> 8 == ARC_KOGG, "a file that shrinks is not stored"); }
  xfree(a);  xfree(op);  xfree(tags);  xfree(o.b);
  xt_unlink(in);  xt_unlink(arc);  xt_unlink(out);  xt_unlink(log);
}

static void t_verify(void) {
  static const char * const NAMES[] = {
    "tiny.ogg", "chain3.ogg", "silence_st_64k.opus", "cbr128_tags.mp3",
    "lsf22_mono.mp3"
  };
  const char * arc = xt_tmp("ver.blr"), * ref = xt_tmp("ver0.blr");
  const char * log = xt_tmp("ver.log");
  char args[8192];
  int i;
  xt_section_begin("cli verify");
  Fi((int) ARRAY_LEN(NAMES),
    const char * in = xt_fixture(xt_data, NAMES[i]);
    xt_unlink(ref);
    snprintf(args, sizeof args, "-2 e \"%s\" \"%s\"", in, ref);
    CHECK(xt_run(args, log) == 0, "%s encodes", NAMES[i]);
    xt_unlink(arc);
    snprintf(args, sizeof args, "--verify -2 e \"%s\" \"%s\"", in, arc);
    CHECK(xt_run(args, log) == 0 && xt_same_file(arc, ref),
          "%s: --verify passes and writes the same archive", NAMES[i]));
  xt_unlink(arc);
  snprintf(args, sizeof args, "--verify d \"%s\" \"%s\"", ref, arc);
  CHECK(xt_run(args, log) == 0, "--verify is accepted on decode");
  xt_unlink(arc);  xt_unlink(ref);  xt_unlink(log);
}

static void t_verbose(void) {
  static const char * const NAMES[] = {
    "tiny.ogg", "silence_st_64k.opus", "sp_nb.spx", "th_vorbis.ogv",
    "mono8_ff12.flac", "cbr128_tags.mp3", "gold.mp2", "gold.mod", "gold.it",
    "mkv_vorbis.mka", "short.ogg", "ww62.wem", "wwbank.bnk"
  };
  const char * arc = xt_tmp("vbs.blr"), * ref = xt_tmp("vbs0.blr");
  const char * out = xt_tmp("vbs.out"), * log = xt_tmp("vbs.log");
  char args[8192], copy[2][128], blr[2][128];
  int i;
  xt_section_begin("cli verbose");
  Fi((int) ARRAY_LEN(NAMES),
    const char * in = xt_fixture(xt_data, NAMES[i]);
    xt_unlink(ref);  xt_unlink(arc);  xt_unlink(out);
    snprintf(args, sizeof args, "-3 e \"%s\" \"%s\"", in, ref);
    CHECK(xt_run(args, log) == 0, "%s encodes", NAMES[i]);
    snprintf(args, sizeof args, "--verbose -3 e \"%s\" \"%s\"", in, arc);
    CHECK(xt_run(args, log) == 0 && xt_same_file(arc, ref),
          "%s: --verbose writes the same archive", NAMES[i]);
    snprintf(args, sizeof args, "--verbose -p --verify -3 -f e \"%s\" \"%s\"",
             in, arc);
    CHECK(xt_run(args, log) == 0 && xt_same_file(arc, ref),
          "%s: --verbose with -p and --verify writes the same archive",
          NAMES[i]);
    snprintf(args, sizeof args, "--verbose d \"%s\" \"%s\"", ref, out);
    CHECK(xt_run(args, log) == 0 && xt_same_file(in, out),
          "%s: --verbose decodes to the input", NAMES[i]));
  Fi(2,
    sz n;
    u8 * b = slurp(xt_fixture(xt_data, NAMES[i]), &n);
    snprintf(copy[i], sizeof copy[i], "%s", xt_tmp(i ? "vbs1.opus" : "vbs0.ogg"));
    snprintf(blr[i], sizeof blr[i], "%s", xt_batch_name(1, copy[i]));
    xt_spew(copy[i], b, n);  xfree(b);  xt_unlink(blr[i]));
  snprintf(args, sizeof args, "-b -3 e %s %s", copy[0], copy[1]);
  CHECK(xt_run(args, log) == 0, "batch encode for the verbose check");
  Fi(2, xt_unlink(i ? out : ref);  rename(blr[i], i ? out : ref));
  snprintf(args, sizeof args, "--verbose -b -3 --jobs=2 e %s %s", copy[0],
           copy[1]);
  CHECK(xt_run(args, log) == 0 && xt_same_file(blr[0], ref) &&
        xt_same_file(blr[1], out),
        "--verbose batch encoding writes the same archives");
  Fi(2, xt_unlink(copy[i]);  xt_unlink(blr[i]));
  xt_unlink(arc);  xt_unlink(ref);  xt_unlink(out);  xt_unlink(log);
}

static void t_matroska(void) {
  static const char * const NAMES[] = {
    "mkv_vorbis.mka", "opus_speech.webm", "opus_live51.webm", "av_ffv1.mkv"
  };
  const char * arc = xt_tmp("mkv.blr"), * arc2 = xt_tmp("mkv2.blr");
  const char * out = xt_tmp("mkv.out"), * bad = xt_tmp("mkvbad.mkv");
  const char * log = xt_tmp("mkv.log");
  char args[8192];
  int i, k;
  xt_section_begin("cli matroska");
  Fi((int) ARRAY_LEN(NAMES),
    const char * fx = xt_fixture(xt_data, NAMES[i]);
    u8 * b;
    sz n;
    xt_unlink(arc);  xt_unlink(arc2);  xt_unlink(out);
    snprintf(args, sizeof args, "-2 e \"%s\" \"%s\"", fx, arc);
    if (xt_run(args, log)) { CHECK(0, "%s encodes", NAMES[i]);  continue; }
    CHECK(xt_file_size(arc) < xt_file_size(fx), "%s: the archive is smaller",
          NAMES[i]);
    snprintf(args, sizeof args, "d \"%s\" \"%s\"", arc, out);
    CHECK(xt_run(args, log) == 0 && xt_same_file(fx, out),
          "%s round-trips", NAMES[i]);
    snprintf(args, sizeof args, "--verify -2 e \"%s\" \"%s\"", fx, arc2);
    CHECK(xt_run(args, log) == 0 && xt_same_file(arc, arc2),
          "%s: --verify passes and the archive is the same", NAMES[i]);
    b = slurp(fx, &n);
    for (k = 0; k < 6; k++) {
      sz cut = k < 3 ? n * (sz) (k + 1) / 4 : n;
      sz at = n / 7 * (sz) (k + 1);
      int rc;
      if (k >= 3 && at < n) b[at] ^= 0x21;
      xt_spew(bad, b, cut);
      if (k >= 3 && at < n) b[at] ^= 0x21;
      xt_unlink(arc2);  xt_unlink(out);
      snprintf(args, sizeof args, "-1 e \"%s\" \"%s\"", bad, arc2);
      rc = xt_run(args, log);
      if (rc == 0) {
        snprintf(args, sizeof args, "d \"%s\" \"%s\"", arc2, out);
        CHECK(xt_run(args, log) == 0 && xt_same_file(bad, out),
              "%s damaged (%d) round-trips", NAMES[i], k);
      } else CHECK(rc == BLR_EXIT_REFUSED, "%s damaged (%d): exit %d",
                   NAMES[i], k, rc);
    }
    xfree(b);
    b = slurp(arc, &n);
    for (k = 0; k < 6; k++) {
      sz at = 23 + (n - 24) / 6 * (sz) k;
      int rc;
      if (k < 2) xt_spew(bad, b, k ? n - 1 : n / 2);
      else { b[at] ^= 0x10;  xt_spew(bad, b, n);  b[at] ^= 0x10; }
      xt_unlink(out);
      snprintf(args, sizeof args, "d \"%s\" \"%s\"", bad, out);
      rc = xt_run(args, log);
      CHECK((rc == BLR_EXIT_REFUSED && xt_file_size(out) < 0) ||
            (rc == 0 && xt_same_file(fx, out)),
            "%s: damaged archive (%d): exit %d", NAMES[i], k, rc);
    }
    xfree(b));
  {
    const char * fx = xt_fixture(xt_data, "mkv_vorbis.mka");
    u8 * b;
    sz n, j;
    b = slurp(fx, &n);
    for (j = 0; j + 8 <= n; j++)
      if (!memcmp(b + j, "A_VORBIS", 8)) { b[j + 7] = 'Z';  break; }
    xt_spew(bad, b, n);
    xfree(b);
    xt_unlink(arc2);
    snprintf(args, sizeof args, "e \"%s\" \"%s\"", bad, arc2);
    CHECK(xt_run(args, log) == BLR_EXIT_REFUSED &&
          xt_file_contains(log, "no Vorbis or Opus track"),
          "a Matroska file without a Vorbis or Opus track is refused");
  }
  xt_unlink(arc);  xt_unlink(arc2);  xt_unlink(out);  xt_unlink(bad);
  xt_unlink(log);
}

static void t_wwise(void) {
  static const char * const NAMES[] = {
    "ww34.wem", "ww38.wem", "ww44.wem", "ww48.wem", "ww48x.wem", "ww53.wem",
    "ww56.wem", "ww56t.wem", "ww62.wem", "ww62x.wem", "wwogg.wem", "wwop2.wem",
    "wwop6.wem", "wwbank.bnk", "wwpack.pck"
  };
  static const u8 PCM[44] = {
    'R', 'I', 'F', 'F', 36, 0, 0, 0, 'W', 'A', 'V', 'E', 'f', 'm', 't', ' ',
    16, 0, 0, 0, 1, 0, 1, 0, 0x44, 0xAC, 0, 0, 0x88, 0x58, 1, 0, 2, 0, 16, 0,
    'd', 'a', 't', 'a', 0, 0, 0, 0
  };
  const char * arc = xt_tmp("wem.blr"), * arc2 = xt_tmp("wem2.blr");
  const char * out = xt_tmp("wem.out"), * bad = xt_tmp("wembad.wem");
  const char * log = xt_tmp("wem.log");
  char args[8192];
  int i, k;
  xt_section_begin("cli wwise");
  Fi((int) ARRAY_LEN(NAMES),
    const char * fx = xt_fixture(xt_data, NAMES[i]);
    u8 * b;
    sz n;
    xt_unlink(arc);  xt_unlink(arc2);  xt_unlink(out);
    snprintf(args, sizeof args, "-2 e \"%s\" \"%s\"", fx, arc);
    if (xt_run(args, log)) { CHECK(0, "%s encodes", NAMES[i]);  continue; }
    CHECK(xt_file_size(arc) < xt_file_size(fx), "%s: the archive is smaller",
          NAMES[i]);
    snprintf(args, sizeof args, "d \"%s\" \"%s\"", arc, out);
    CHECK(xt_run(args, log) == 0 && xt_same_file(fx, out),
          "%s round-trips", NAMES[i]);
    snprintf(args, sizeof args, "--verify -2 e \"%s\" \"%s\"", fx, arc2);
    CHECK(xt_run(args, log) == 0 && xt_same_file(arc, arc2),
          "%s: --verify passes and the archive is the same", NAMES[i]);
    b = slurp(fx, &n);
    for (k = 0; k < 8; k++) {
      sz cut = k < 3 ? n * (sz) (k + 1) / 4 : n;
      sz at = k < 6 ? n / 9 * (sz) (k + 1) : (sz) (k - 6) * 20 + 22;
      int rc;
      if (k >= 3 && at < n) b[at] ^= 0x21;
      xt_spew(bad, b, cut);
      if (k >= 3 && at < n) b[at] ^= 0x21;
      xt_unlink(arc2);  xt_unlink(out);
      snprintf(args, sizeof args, "-1 e \"%s\" \"%s\"", bad, arc2);
      rc = xt_run(args, log);
      if (rc == 0) {
        snprintf(args, sizeof args, "d \"%s\" \"%s\"", arc2, out);
        CHECK(xt_run(args, log) == 0 && xt_same_file(bad, out),
              "%s damaged (%d) round-trips", NAMES[i], k);
      } else CHECK(rc == BLR_EXIT_REFUSED, "%s damaged (%d): exit %d",
                   NAMES[i], k, rc);
    }
    xfree(b);
    b = slurp(arc, &n);
    for (k = 0; k < 6; k++) {
      sz at = 23 + (n - 24) / 6 * (sz) k;
      int rc;
      if (k < 2) xt_spew(bad, b, k ? n - 1 : n / 2);
      else { b[at] ^= 0x10;  xt_spew(bad, b, n);  b[at] ^= 0x10; }
      xt_unlink(out);
      snprintf(args, sizeof args, "d \"%s\" \"%s\"", bad, out);
      rc = xt_run(args, log);
      CHECK((rc == BLR_EXIT_REFUSED && xt_file_size(out) < 0) ||
            (rc == 0 && xt_same_file(fx, out)),
            "%s: damaged archive (%d): exit %d", NAMES[i], k, rc);
    }
    xfree(b));
  xt_spew(bad, PCM, sizeof PCM);
  xt_unlink(arc2);
  snprintf(args, sizeof args, "e \"%s\" \"%s\"", bad, arc2);
  CHECK(xt_run(args, log) == BLR_EXIT_REFUSED && xt_file_size(arc2) < 0,
        "a PCM WAVE file is refused");
  memcpy(args, "BKHD", 4);
  Fi(60, args[4 + i] = (char) (i * 37 + 11));
  xt_spew(bad, (const u8 *) args, 64);
  snprintf(args, sizeof args, "e \"%s\" \"%s\"", bad, arc2);
  CHECK(xt_run(args, log) == BLR_EXIT_REFUSED && xt_file_size(arc2) < 0,
        "a sound bank without Wwise audio is refused");
  xt_unlink(arc);  xt_unlink(arc2);  xt_unlink(out);  xt_unlink(bad);
  xt_unlink(log);
}

static sz vint_len(u8 c) {
  sz w = 1;
  while (w <= 8 && !(c & (0x80 >> (w - 1)))) w++;
  return w;
}

static sz find4(const u8 * b, sz n, sz from, const char * id) {
  sz j;
  for (j = from; j + 4 <= n; j++) if (!memcmp(b + j, id, 4)) return j;
  return n;
}

static int mkv_pieces(const char * path) {
  sz n, at;
  u8 * b = slurp(path, &n);
  arc_head h;
  int k = 0;
  at = arc_head_get(b, n, &h) ? n + 1 : h.len;
  while (at + 8 <= n) {
    uint64_t m = rd64le(b + at);
    if (m > n - at - 8) { k = 0;  break; }
    at += 8 + (sz) m;  k++;
  }
  if (at != n) k = 0;
  xfree(b);
  return k;
}

static void t_matroska_long(void) {
  static const char TAIL[] = "these bytes are not Matroska";
  const char * fx = xt_fixture(xt_data, "mkv_vorbis.mka");
  const char * big = xt_tmp("mkvlong.mka"), * cut = xt_tmp("mkvcut.mka");
  const char * arc = xt_tmp("mkvlong.blr"), * arc2 = xt_tmp("mkvlong2.blr");
  const char * out = xt_tmp("mkvlong.out"), * log = xt_tmp("mkvlong.log");
  static const u8 UNK[8] = { 0x01, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
  sz n, seg, body, c0, end, vn = (sz) 10 << 20, k = 0, j, r;
  u8 * b = slurp(fx, &n), * f;
  char args[8192];
  xt_rng g;
  xt_section_begin("cli matroska, long");
  seg = find4(b, n, 0, "\x18\x53\x80\x67");
  body = seg + 4 + vint_len(b[seg + 4]);
  c0 = find4(b, n, body, "\x1F\x43\xB6\x75");
  end = n;
  if (c0 >= n) { CHECK(0, "the fixture has a cluster");  xfree(b);  return; }
  f = xmalloc(n + 3 * (end - c0) + 2 * (vn + 9) + sizeof TAIL + 16);
  memcpy(f, b, seg + 4);  k = seg + 4;
  memcpy(f + k, UNK, 8);  k += 8;
  memcpy(f + k, b + body, c0 - body);  k += c0 - body;
  xt_seed(&g, 7);
  for (r = 0; r < 3; r++) {
    memcpy(f + k, b + c0, end - c0);  k += end - c0;
    if (r == 2) break;
    f[k++] = 0xEC;  f[k++] = 0x01;
    for (j = 0; j < 7; j++) f[k++] = (u8) (vn >> (8 * (6 - j)));
    for (j = 0; j < vn; j++) f[k++] = (u8) (j % 997 < 600 ? j : xt_next(&g, 256));
  }
  memcpy(f + k, TAIL, sizeof TAIL);  k += sizeof TAIL;
  xt_spew(big, f, k);
  xt_unlink(arc);  xt_unlink(arc2);  xt_unlink(out);
  snprintf(args, sizeof args, "-1 e \"%s\" \"%s\"", big, arc);
  CHECK(xt_run(args, log) == 0, "a long Matroska file encodes");
  CHECK(mkv_pieces(arc) >= 2, "it is coded in pieces (%d)", mkv_pieces(arc));
  snprintf(args, sizeof args, "d \"%s\" \"%s\"", arc, out);
  CHECK(xt_run(args, log) == 0 && xt_same_file(big, out),
        "it round-trips");
  snprintf(args, sizeof args, "--verify -1 e \"%s\" \"%s\"", big, arc2);
  CHECK(xt_run(args, log) == 0 && xt_same_file(arc, arc2),
        "--verify passes and the archive is the same");
#ifdef XT_POSIX
  pipe_encode(big, "a long Matroska file");
#endif
  {
    sz cuts[3];
    cuts[0] = k - (end - c0) / 2;
    cuts[1] = c0 + (end - c0) + vn / 2;
    cuts[2] = (sz) MKV_PIECE + 5;
    for (r = 0; r < 3; r++) {
      xt_spew(cut, f, cuts[r]);
      xt_unlink(arc2);  xt_unlink(out);
      snprintf(args, sizeof args, "-1 e \"%s\" \"%s\"", cut, arc2);
      CHECK(xt_run(args, log) == 0, "a cut long file (%d) encodes", (int) r);
      snprintf(args, sizeof args, "d \"%s\" \"%s\"", arc2, out);
      CHECK(xt_run(args, log) == 0 && xt_same_file(cut, out),
            "a cut long file (%d) round-trips", (int) r);
    }
  }
  xfree(f);  xfree(b);
  xt_unlink(big);  xt_unlink(cut);  xt_unlink(arc);  xt_unlink(arc2);
  xt_unlink(out);  xt_unlink(log);
}

void xt_run_cli(void) {
  static const xt_unit T[] = {
    { t_options, 1 }, { t_verbs, 1 }, { t_batch, 1 }, { t_safe_output, 1 },
    { t_damaged, 1 }, { t_mp3_damaged, 10 }, { t_checksum, 3 },
    { t_mp3_leftovers, 1 }, { t_constructed, 1 }, { t_recorded_length, 1 },
    { t_cut_links, 1 }, { t_odd_pages, 1 }, { t_leading, 1 },
    { t_cut_packets, 8 }, { t_mux, 2 }, { t_mixed, 38 }, { t_chains, 3 },
    { t_special, 1 }, { t_stored, 1 }, { t_details, 1 }, { t_packet_edges, 5 },
    { t_progress, 1 }, { t_archive_version, 1 }, { t_codec_choices, 5 },
    { t_opus_lengths, 8 }, { t_repeat, 33 }, { t_levels, 30 }, { t_verify, 1 },
    { t_verbose, 5 }, { t_matroska, 3 }, { t_matroska_long, 2 },
    { t_wwise, 19 }
  };
  if (!xt_can_run("cli")) return;
  if (!xt_binary || !xt_data) {
    xt_section_begin("cli");
    CHECK(0, "BLR and BLR_TEST_DATA must be set");
    return;
  }
  xt_run_units(T, ARRAY_LEN(T));
}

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
#include "fmt/arc.h"
#include "vorbis/vorbis.h"
#include "fmt/ogg.h"
#include "opus/opus.h"
#include "mp3/mp3.h"
#include "mp3/l12.h"
#include "mp3/l12m.h"
#include "flac/flac.h"
#include "theora/theora.h"
#include "theora/th.h"
#include "speex/sx.h"
#include "sys/crc.h"
#include "dispatch.h"

static const int VB_ENDS[2] = { 126, 142 };

static void t_streams(const char * arc) {
  archive a;
  sz len;
  u8 * b = slurp(arc, &len);
  blr_file * f = bf_memory(b, len);
  arc_read(&a, f);
  CHECK(a.n >= 1 && a.n % 3 != 0, "%s: %lu streams is not 1 + 3k or 2 + 3k",
        xt_basename(arc), (unsigned long) a.n);
  arc_free(&a);  bf_close(f);  xfree(b);
}

static void t_vorbis(void) {
  char ** files = xt_files(".ogg"), ** p;
  const char * arc = xt_tmp("v.blr"), * out = xt_tmp("v.out");
  const char * arc2 = xt_tmp("v2.blr");
  long tot[2] = { 0, 0 }, in = 0;
  int i;

  xt_section_begin("vorbis round trip");
  if (!*files) CHECK(0, "no Vorbis fixtures: is BLR_TEST_DATA set?");
  for (p = files; *p; p++) {
    long sizes[2];
    Fi(2,
      vb_pack(*p, arc, VB_ENDS[i]);
      vb_unpack(arc, out);
      CHECK(xt_same_file(*p, out), "%s: not lossless in configuration %d",
            xt_basename(*p), VB_ENDS[i]);
      sizes[i] = xt_file_size(arc);
      tot[i] += sizes[i]);
    t_streams(arc);
    if (!strcmp(xt_basename(*p), "chain3.ogg")) {
      vb_pack(*p, arc2, VB_ENDS[1]);
      CHECK(xt_same_file(arc, arc2),
            "chained archive depends on earlier encodes");
    }
    in += xt_file_size(*p);
    xt_trace("%-24s %8ld -> %8ld (%d) %8ld (%d)", xt_basename(*p),
             xt_file_size(*p), sizes[0], VB_ENDS[0], sizes[1], VB_ENDS[1]);
  }
  xt_section_begin("effort scale");
  CHECK(!*files || tot[1] < tot[0],
        "configuration %d (%ld bytes) is not smaller than %d (%ld bytes)",
        VB_ENDS[1], tot[1], VB_ENDS[0], tot[0]);
  xt_trace("vorbis: %ld -> %ld (%d), %ld (%d)", in, tot[0], VB_ENDS[0], tot[1],
           VB_ENDS[1]);
  xt_unlink(arc);  xt_unlink(arc2);  xt_unlink(out);
  xt_files_free(files);
}

static void t_opus(void) {
  char ** files = xt_files(".opus");
  const char * out = xt_tmp("o.out"), * re = xt_tmp("o2.blr");
  char ** arcs;
  long tot[2] = { 0, 0 }, in = 0;
  int i, n = xt_files_count(files);

  xt_section_begin("opus round trip");
  if (!n) CHECK(0, "no Opus fixtures: is BLR_TEST_DATA set?");
  arcs = xmalloc((sz) (n + 1) * sizeof *arcs);
  Fi(n,
    char tag[32];
    snprintf(tag, sizeof tag, "o%d.blr", i);
    arcs[i] = xmalloc(strlen(xt_tmp(tag)) + 1);
    strcpy(arcs[i], xt_tmp(tag));
    CHECK(!opus_pack(files[i], arcs[i], 245), "%s: encode at depth 0 failed",
          xt_basename(files[i]));
    CHECK(!opus_unpack(arcs[i], out), "%s: decode at depth 0 failed",
          xt_basename(files[i]));
    CHECK(xt_same_file(files[i], out), "%s: not lossless at depth 0",
          xt_basename(files[i]));
    tot[0] += xt_file_size(arcs[i]);
    CHECK(!opus_pack(files[i], arcs[i], 335) && !opus_unpack(arcs[i], out) &&
          xt_same_file(files[i], out), "%s: not lossless with the costing pass",
          xt_basename(files[i]));
    CHECK(!opus_pack(files[i], arcs[i], 263), "%s: encode at depth 6 failed",
          xt_basename(files[i]));
    tot[1] += xt_file_size(arcs[i]);
    in += xt_file_size(files[i]));
  Fi(n,
    CHECK(!opus_unpack(arcs[i], out), "%s: decode failed",
          xt_basename(files[i]));
    CHECK(xt_same_file(files[i], out), "%s: not lossless in a shared process",
          xt_basename(files[i])));
  Fi(n,
    CHECK(!opus_pack(files[i], re, 263), "%s: re-encode failed",
          xt_basename(files[i]));
    CHECK(xt_same_file(arcs[i], re), "%s: the archive depends on what was "
          "encoded before it", xt_basename(files[i]));
    xt_trace("%-24s %8ld -> %8ld", xt_basename(files[i]),
             xt_file_size(files[i]), xt_file_size(arcs[i]));
    xt_unlink(arcs[i]);  xfree(arcs[i]));
  xt_section_begin("effort scale");
  CHECK(!n || tot[1] <= tot[0], "depth 6 (%ld bytes) is larger than depth 0 "
        "(%ld bytes)", tot[1], tot[0]);
  xt_trace("opus: %ld -> %ld (depth 0), %ld (depth 6)", in, tot[0], tot[1]);
  xt_unlink(out);  xt_unlink(re);
  xfree(arcs);  xt_files_free(files);
}

static void t_opus_chain(void) {
  static const char * const names[] = {
    "celt_st_128k.opus", "silk_mono_16k.opus", "hyb_mono_40k.opus"
  };
  const char * in = xt_tmp("chain.opus"), * arc = xt_tmp("chain.blr");
  const char * arc2 = xt_tmp("chain2.blr"), * out = xt_tmp("chain.out");
  u8 * joined = NULL;
  sz total = 0;
  long parts = 0;
  int i;
  xt_section_begin("chained Opus");
  Fi(3,
    sz n;
    u8 * b = slurp(xt_fixture(xt_data, names[i]), &n);
    joined = xrealloc(joined, total + n);
    memcpy(joined + total, b, n);  total += n;  xfree(b);
    CHECK(!opus_pack(xt_fixture(xt_data, names[i]), arc, 263),
          "%s: encode failed", names[i]);
    parts += xt_file_size(arc));
  xt_spew(in, joined, total);  xfree(joined);
  CHECK(!opus_pack(in, arc, 263), "chained Opus encode failed");
  CHECK(!opus_unpack(arc, out), "chained Opus decode failed");
  CHECK(xt_same_file(in, out), "chained Opus is not lossless");
  CHECK(!opus_pack(in, arc2, 263) && xt_same_file(arc, arc2),
        "the chained archive depends on earlier encodes");
  xt_trace("opus chain: %ld -> %ld, separately %ld", (long) total,
           xt_file_size(arc), parts);
  xt_unlink(in);  xt_unlink(arc);  xt_unlink(arc2);  xt_unlink(out);
}

static void clear_eos(u8 * b, sz n, int every) {
  sz at, got;
  ogg_page p;
  for (at = 0; at < n; at += got) {
    got = ogg_parse(&p, b + at, n - at);
    FATAL_UNLESS(got, "invalid no-EOS fixture");
    if (every || at + got == n) {
      b[at + 5] &= (u8) ~4;  ogg_crc_set(b + at, got);
    }
  }
}

static void t_no_eos(void) {
  static const char * const names[] = {
    "tiny.ogg", "chain3.ogg", "chain_cont.ogg"
  };
  const char * in = xt_tmp("noeos.ogg"), * arc = xt_tmp("noeos.blr");
  const char * out = xt_tmp("noeos.out");
  int i, j, copies, k;
  xt_section_begin("Vorbis without EOS");
  Fi(3,
    sz n;
    u8 * b = slurp(xt_fixture(xt_data, names[i]), &n);
    u8 * joined = xmalloc(3 * n);
    for (copies = 0; copies <= 2; copies += 2) Fj(2,
      sz total = (sz) (copies + 1) * n;
      Fk(copies + 1, memcpy(joined + (sz) k * n, b, n));
      clear_eos(joined, total, j);
      xt_spew(in, joined, total);
      vb_pack(in, arc, VB_ENDS[0]);  vb_unpack(arc, out);
      CHECK(xt_same_file(in, out), "%s without %s EOS, %d copies", names[i],
            j ? "any" : "a final", copies);
      t_streams(arc));
    xfree(joined);  xfree(b));
  xt_unlink(in);  xt_unlink(arc);  xt_unlink(out);
}

static void t_acm(void) {
  static const char * const VB[] = { "vibrato.ogg", "chain3.ogg" };
  static const struct { const char * name;  int cfg; } OP[] = {
    { "celt_st_96k_60ms.opus", 342 }, { "silk_st_fec_40ms.opus", 392 },
    { "silk_st_fec_40ms.opus", 358 }
  };
  const char * arc = xt_tmp("max.blr"), * out = xt_tmp("max.out");
  int i;
  xt_section_begin("ACM round trip");
  Fi(2,
    const char * in = xt_fixture(xt_data, VB[i]);
    vb_pack(in, arc, 197);  vb_unpack(arc, out);
    CHECK(xt_same_file(in, out), "%s: not lossless with ACM", VB[i]);
    xt_trace("%-24s %8ld -> %8ld (ACM)", VB[i], xt_file_size(in),
             xt_file_size(arc)));
  Fi(3,
    const char * in = xt_fixture(xt_data, OP[i].name);
    CHECK(!opus_pack(in, arc, OP[i].cfg) && !opus_unpack(arc, out) &&
          xt_same_file(in, out), "%s: not lossless with ACM configuration %d",
          OP[i].name, OP[i].cfg);
    xt_trace("%-24s %8ld -> %8ld (ACM %d)", OP[i].name, xt_file_size(in),
             xt_file_size(arc), OP[i].cfg));
  xt_unlink(arc);  xt_unlink(out);
}

static void t_configs(void) {
  static const char * const VB[] = {
    "vibrato.ogg", "chain3.ogg", "flooralt.ogg", "floorhi.ogg"
  };
  static const char * const OP[] = {
    "celt_st_128k.opus", "hyb_mono_40k.opus", "surround51.opus"
  };
  const char * arc = xt_tmp("cfg.blr"), * out = xt_tmp("cfg.out");
  int i, j, k, n;
  xt_section_begin("configurations");
  Fi(4,
    const char * in = xt_fixture(xt_data, VB[i]);
    Fk(vb_nconfig(),
      n = vb_config(k);
      if (vb_config_acm(n)) continue;
      vb_pack(in, arc, n);  vb_unpack(arc, out);
      CHECK(xt_same_file(in, out), "%s: not lossless in configuration %d",
            VB[i], n)));
  Fi(3,
    const char * in = xt_fixture(xt_data, OP[i]);
    Fj(opus_nconfig(),
      n = opus_config_id(j);
      if (opus_config_acm(n)) continue;
      CHECK(!opus_pack(in, arc, n) && !opus_unpack(arc, out) &&
            xt_same_file(in, out),
            "%s: not lossless in configuration %d", OP[i], n)));
  xt_unlink(arc);  xt_unlink(out);
}

static void t_smaller(void) {
  static const char * const VB[] = {
    "tone_stereo.ogg", "surround51.ogg", "sweep.ogg", "chain3.ogg", "tiny.ogg"
  };
  const char * arc = xt_tmp("alt.blr"), * out = xt_tmp("alt.out");
  int i, j, lv;
  xt_section_begin("smaller of two archives");
  Fi(5,
    const char * in = xt_fixture(xt_data, VB[i]);
    for (lv = 17; lv <= 20; lv++) {
      int c[VC_N];
      long n;
      Fj(VC_N, c[j] = vb_level_cfg(lv, j, (sz) xt_file_size(in)));
      vb_pack(in, arc, c[vb_classify(in)]);  n = xt_file_size(arc);
      vb_pack_level(in, arc, c);  vb_unpack(arc, out);
      CHECK(xt_same_file(in, out), "%s: not lossless at level %d", VB[i], lv);
      CHECK(xt_file_size(arc) <= n, "%s: %ld bytes at level %d, %ld with one "
            "configuration", VB[i], (long) xt_file_size(arc), lv, n);
    });
  xt_unlink(arc);  xt_unlink(out);
}

static void t_classes(void) {
  static const struct { const char * name;  int k; } OC[] = {
    { "silk_speech_12k.opus", OC_SILK }, { "silk_mono_16k.opus", OC_SILK },
    { "hyb_mono_40k.opus", OC_MONO }, { "celt_st_128k.opus", OC_LOW },
    { "celt_st_96k_60ms.opus", OC_LOW }, { "silence_st_64k.opus", OC_LOW },
    { "silk_st_fec_40ms.opus", OC_SILK }
  };
  static const struct { const char * name;  int k; } VC[] = {
    { "sweep.ogg", VC_MONO_HI }, { "eq_mono8k.ogg", VC_MONO },
    { "tone_stereo.ogg", VC_MULTI_HI }, { "chain3.ogg", VC_MULTI },
    { "vibrato.ogg", VC_MULTI_X }, { "surround71.ogg", VC_SURR }
  };
  int i;
  xt_section_begin("level classes");
  Fi(7,
    const char * in = xt_fixture(xt_data, OC[i].name);
    int k = opus_classify(in);
    CHECK(k == OC[i].k && opus_classify(in) == k,
          "%s: Opus class %d, expected %d", OC[i].name, k, OC[i].k));
  Fi(6,
    const char * in = xt_fixture(xt_data, VC[i].name);
    int k = vb_classify(in);
    CHECK(k == VC[i].k && vb_classify(in) == k,
          "%s: Vorbis class %d, expected %d", VC[i].name, k, VC[i].k));
  CHECK(opus_classify(xt_fixture(xt_data, "sweep.ogg")) == -1,
        "a Vorbis file has no Opus class");
}

static void mp3_rt(const char * in, const char * name, const int * cfg,
                   int ncfg, long * sizes) {
  const char * arc = xt_tmp("m.blr"), * out = xt_tmp("m.out");
  int i;
  Fi(ncfg,
    CHECK(!mp3_pack(in, arc, cfg[i]) && !mp3_unpack(arc, out) &&
          xt_same_file(in, out),
          "%s: not lossless in MP3 configuration %d", name, cfg[i]);
    if (sizes) sizes[i] += xt_file_size(arc));
  xt_unlink(arc);  xt_unlink(out);
}

static void t_mp3(void) {
  char ** files = xt_files(".mp3"), ** p;
  int cfg[100], n = 0, l1 = 0, l20 = 0, i;
  long sizes[100], in = 0, lo = 0, hi = 0;
  xt_section_begin("mp3 round trip");
  if (!*files) CHECK(0, "no MP3 fixtures: is BLR_TEST_DATA set?");
  Fi(100,
    if (mp3_config(MP_CFG0 + i)) { cfg[n] = MP_CFG0 + i;  sizes[n++] = 0; });
  Fi(n,
    if (cfg[i] == mp3_level_cfg(1)) l1 = i;
    if (cfg[i] == mp3_level_cfg(20)) l20 = i);
  for (p = files; *p; p++) {
    sz len;
    u8 * b = slurp(*p, &len);
    long before[100];
    CHECK(mp3_sniff(b, len, 1), "%s: not taken for MPEG audio",
          xt_basename(*p));
    if (!strncmp(xt_basename(*p), "short_", 6))
      CHECK(!mp3_sniff(b, len, 0), "%s: fewer than 6 frames taken without "
            "the end of the file", xt_basename(*p));
    Fi(n, before[i] = sizes[i]);
    mp3_rt(*p, xt_basename(*p), cfg, n, sizes);
    lo += sizes[l1] - before[l1];
    hi += sizes[l20] - before[l20];
    in += (long) len;
    xt_trace("%-24s %8ld -> %8ld (-1) %8ld (-20)", xt_basename(*p), (long) len,
             sizes[l1] - before[l1], sizes[l20] - before[l20]);
    xfree(b);
  }
  xt_section_begin("mp3 effort scale");
  CHECK(!*files || (hi < lo && lo < in), "MP3: -20 (%ld bytes) is not below "
        "-1 (%ld bytes) below the input (%ld)", hi, lo, in);
  xt_files_free(files);
}

static void t_mp3_damage(void) {
  static const char * const A = "cbr128_tags.mp3";
  static const char * const B = "lsf22_mono.mp3";
  const char * in = xt_tmp("dmg.mp3");
  int cfg[3], i, j;
  sz na, nb;
  u8 * a, * b, * t;
  xt_rng r;
  xt_section_begin("mp3 damaged input");
  a = slurp(xt_fixture(xt_data, A), &na);
  b = slurp(xt_fixture(xt_data, B), &nb);
  t = xmalloc(na + nb + 4096);
  cfg[0] = mp3_level_cfg(1);  cfg[1] = mp3_level_cfg(10);
  cfg[2] = mp3_level_cfg(20);
  xt_seed(&r, 7);
  Fi(6,
    sz n = 0;
    switch (i) {
    case 0: n = na * 2 / 3;  memcpy(t, a, n);  break;
    case 1:
      Fj(1000, t[j] = (u8) xt_next(&r, 256));
      memcpy(t + 1000, a, na);  n = na + 1000;  break;
    case 2: memcpy(t, a, na);  memcpy(t + na, b, nb);  n = na + nb;  break;
    case 3:
      memcpy(t, b, nb);  n = nb;
      for (j = 100; j < (int) n; j += 211) t[j] ^= (u8) (1 + xt_next(&r, 255));
      break;
    case 4: n = 4096;  Fj((int) n, t[j] = (u8) xt_next(&r, 256));  break;
    case 5: n = 0;  break;
    }
    xt_spew(in, t, n);
    mp3_rt(in, i == 0 ? "a cut stream" : i == 1 ? "junk before frames"
               : i == 2 ? "joined streams" : i == 3 ? "flipped bytes"
               : i == 4 ? "random bytes" : "an empty file", cfg, 3, NULL));
  xt_unlink(in);
  xfree(t);  xfree(a);  xfree(b);
}

static void t_mp3_short_frames(void) {
  static const u8 H[4] = { 0xFF, 0xF3, 0x14, 0x04 };
  const char * in = xt_tmp("short.mp3");
  int cfg[5], i;
  u8 * t = xcalloc(1200, 24);
  xt_section_begin("mp3 short frames");
  cfg[0] = MP_CFG0 + 40;  cfg[1] = MP_CFG0 + 41;  cfg[2] = MP_CFG0 + 42;
  cfg[3] = MP_CFG0 + 43;  cfg[4] = MP_CFG0 + 44;
  Fi(1200, memcpy(t + 24 * i, H, 4));
  xt_spew(in, t, 1200 * 24);
  mp3_rt(in, "frames of 24 bytes", cfg, 5, NULL);
  xt_unlink(in);
  xfree(t);
}

static void t_mp3_reservoir(void) {
  const char * in = xt_tmp("reservoir.mp3");
  int cfg[2], i, j;
  sz n = 0;
  u8 * t = xcalloc(512, 37);
  xt_section_begin("mp3 free-format reservoir");
  cfg[0] = MP_CFG0 + 40;  cfg[1] = MP_CFG0 + 44;
  Fi(512,
    u8 * p = t + 37 * i;
    p[0] = 0xFF;  p[1] = 0xFB;  wr16be(p + 4, (u32) i << 7);
    p[36] = (u8) (i & 127));
  xt_spew(in, t, 511 * 37);
  mp3_rt(in, "511 bytes of trailing ancillary data", cfg, 2, NULL);
  t[36] = 0x55;  t[73] = 0x57;
  t[511 * 37 + 7] = 10;  t[511 * 37 + 10] = 8;
  xt_spew(in, t, 512 * 37);
  mp3_rt(in, "ten bits of scalefactors in the reservoir", cfg, 2, NULL);
  xfree(t);
  t = xcalloc(8192, 14);
  Fi(2, Fj(4096,
    u8 * p = t + n;
    p[0] = 0xFF;  p[1] = 0xF3;  p[3] = 0xC0;  p[4] = (u8) i;
    n += 13;
    if (j == 4095) { p[2] = 2;  t[n++] = 0x5A; }));
  xt_spew(in, t, n);
  mp3_rt(in, "one padding byte every 4096 frames", cfg, 2, NULL);
  xt_unlink(in);
  xfree(t);
}

static void t_mp3_cut_start(void) {
  static const sz CUT = 28500;
  const char * fx = xt_fixture(xt_data, "vbr_v4.mp3");
  const char * in = xt_tmp("start.mp3");
  int cfg = mp3_level_cfg(10);
  long whole = 0, tail = 0;
  sz n;
  u8 * b = slurp(fx, &n);
  xt_section_begin("mp3 cut at the start");
  mp3_rt(fx, "vbr_v4.mp3", &cfg, 1, &whole);
  xt_spew(in, b + CUT, n - CUT);
  mp3_rt(in, "vbr_v4.mp3 without its start", &cfg, 1, &tail);
  CHECK((double) tail / (double) (n - CUT) <
        (double) whole / (double) n + 0.05,
        "the end of a file packs worse than all of it: %ld of %lu bytes",
        tail, (unsigned long) (n - CUT));
  xt_unlink(in);
  xfree(b);
}

static void t_mp3_windows(void) {
  static const char * const F[] = {
    "cbr128_tags.mp3", "vbr_v4.mp3", "free_32k.mp3", "crc_lr48k.mp3"
  };
  const char * in = xt_tmp("win.mp3");
  int cfg[2], i, j;
  sz w = mp3_window, n = 0, cap = 1 << 16;
  u8 * t = xmalloc(cap);
  xt_rng r;
  xt_section_begin("mp3 windows");
  cfg[0] = mp3_level_cfg(1);  cfg[1] = mp3_level_cfg(2);
  xt_seed(&r, 11);
  Fj(3, Fi(4,
    sz k;
    u8 * b = slurp(xt_fixture(xt_data, F[i]), &k);
    t = xgrow(t, &cap, n + k + 300, 1, cap);
    memcpy(t + n, b, k);  n += k;
    if (j) { int q;  for (q = 0; q < 300; q++) t[n++] = (u8) xt_next(&r, 256); }
    xfree(b)));
  xt_spew(in, t, n);
  Fi(3,
    mp3_window = (sz) 4096 << (2 * i);
    mp3_rt(in, "a file of many windows", cfg, 2, NULL));
  mp3_window = w;
  xt_unlink(in);
  xfree(t);
}

static void flac_rt(const char * in, const char * name, const int * cfg,
                    int ncfg, long * sizes, int may) {
  const char * arc = xt_tmp("f.blr"), * out = xt_tmp("f.out");
  int i;
  Fi(ncfg,
    int r = flac_pack(in, arc, cfg[i]);
    if (r == BLR_EXIT_REFUSED && may) break;
    CHECK(!r && !flac_unpack(arc, out) && xt_same_file(in, out),
          "%s: not lossless in FLAC configuration %d", name, cfg[i]);
    if (sizes) sizes[i] += xt_file_size(arc));
  xt_unlink(arc);  xt_unlink(out);
}

static int flac_cfgs(int * cfg) {
  int n = 0, i;
  Fi(100, if (flac_config(FLAC_CFG0 + i)) cfg[n++] = FLAC_CFG0 + i);
  return n;
}

#define L12_ODD  1
#define L12_LOUD 2
#define L12_FAINT 4

static sz l12_frames(u8 * t, u32 h, int freeb, int tab, int cnt, int odd, xt_rng * r) {
  sz n = 0;
  int i, j, k, ch, sb;
  l12_frame * f = xcalloc(1, sizeof *f);
  Fi(cnt,
    l12_hdr d;
    u32 x = h | (freeb ? 0 : xt_next(r, 2) << 9);
    int cut = 1 + (int) xt_next(r, 32);
    l12_header(x, freeb, &d);
    l12_shape(f, &d, tab < 0 ? l12_table(&d) : tab);
    do {
      memset(t + n, 0, (sz) d.bytes + 8);
      wr16be(t + n, x >> 16);  wr16be(t + n + 2, x & 0xFFFF);
      for (sb = 0; sb < f->nsb; sb++) for (ch = 0; ch < f->nch; ch++) {
        int a = sb < cut ? (int) xt_next(r, 1u << l12_albits(f, sb)) : 0, c;
        if (ch >= l12_chans(f, sb)) a = f->al[0][sb];
        if (l12_qclass(f, sb, a) == L12_NOQ) a = 0;
        c = l12_qclass(f, sb, a);
        f->al[ch][sb] = (u8) a;  f->qc[ch][sb] = (u8) c;
        f->si[ch][sb] = (u8) xt_next(r, 4);
        Fj(3, f->sf[ch][sb][j] = (u8) (odd & L12_LOUD ? 0 : odd & L12_FAINT ? 62
                                                                             : xt_next(r, 64)));
        f->odd[ch][sb] = 0;
        if (!a) continue;
        Fj(f->ns,
          int mid = l12_qlev[c] >> 1;
          f->q[ch][sb][j] = (i16) ((int) xt_next(r, 2u * (u32) mid + 1) - mid);
          if (!l12_grouped(f, c) && !xt_next(r, 64)) f->q[ch][sb][j] = (i16) -(mid + 1);
          if (odd & L12_LOUD) f->q[ch][sb][j] = (i16) (l12_grouped(f, c) ? -mid : -(mid + 1)));
        if (odd & L12_ODD && l12_grouped(f, c))
          Fj(12, if (!xt_next(r, 8)) {
            i16 * q = f->q[ch][sb] + 3 * j;
            f->odd[ch][sb] |= 1u << j;  q[1] = q[2] = 0;
            q[0] = (i16) xt_next(r, (1u << l12_qbits[c]) -
                                 (u32) (l12_qlev[c] * l12_qlev[c] * l12_qlev[c]));
          });
      }
      cut = cut * 3 / 4;
    } while (!l12_write(f, t + n, d.bytes));
    if (d.crc) {
      k = (int) l12_crc(t + n, f->crcbits) ^ (xt_next(r, 16) ? 0 : 0x1234);
      wr16be(t + n + 4, (u32) k);
    }
    if (!xt_next(r, 3))
      for (k = f->endbit; k < 8 * d.bytes; k++)
        t[n + (sz) (k >> 3)] |= (u8) (xt_next(r, 2) << (7 - (k & 7)));
    n += (sz) d.bytes);
  xfree(f);
  return n;
}

typedef struct { const char * in, * arc, * out;  int cfg; } l12_job;

static int l12_body(void * p) {
  l12_job * j = p;
  return l12_pack(j->in, j->arc, j->cfg) ||
         strcmp(blr_archive_ext(j->arc), ".mp2") || l12_unpack(j->arc, j->out);
}

static void l12_rt(const char * in, const char * name) {
  l12_job j;
  int i;
  j.in = in;  j.arc = xt_tmp("l.blr");  j.out = xt_tmp("l.out");
  Fi(BLR_NLEV,
    blr_op o;
    int rc;
    j.cfg = l12_level_cfg(i + 1, SIZE_MAX);
    if (i && j.cfg == l12_level_cfg(i, SIZE_MAX)) continue;
    blr_op_init(&o, 0);
    rc = blr_op_run(&o, l12_body, &j);
    blr_op_free(&o);
    CHECK(!rc && xt_same_file(in, j.out), "%s: not lossless at level %d", name, i + 1));
  xt_unlink(j.arc);  xt_unlink(j.out);
}

static void t_l12_cli(void) {
  const char * in = xt_tmp("l12.mp2"), * arc = xt_tmp("l.blr"), * out = xt_tmp("l.out");
  const char * log = xt_tmp("l.log");
  u8 * t = xmalloc(1 << 16);
  char cmd[1024];
  int i;
  sz n;
  xt_rng r;
  xt_section_begin("mpeg audio layer I and II command line");
  xt_seed(&r, 19);
  n = l12_frames(t, 0xFFFD8400u, 0, -1, 24, 0, &r);
  xt_spew(in, t, n);
  snprintf(cmd, sizeof cmd, "-f e %.300s %.300s", in, arc);
  CHECK(xt_run(cmd, log) == BLR_EXIT_OK, "Layer II file refused");
  snprintf(cmd, sizeof cmd, "-f d %.300s %.300s", arc, out);
  CHECK(xt_run(cmd, log) == BLR_EXIT_OK && xt_same_file(in, out), "Layer II file not restored");
  Fi(4096, t[i] = (u8) xt_next(&r, 256));
  xt_spew(in, t, 4096);
  snprintf(cmd, sizeof cmd, "-f e %.300s %.300s", in, arc);
  CHECK(xt_run(cmd, log) == BLR_EXIT_REFUSED, "random bytes taken for Layer II");
  xfree(t);  xt_unlink(in);  xt_unlink(arc);  xt_unlink(out);  xt_unlink(log);
}

static void t_l12(void) {
  static const u16 V[] = { 0xFFFC, 0xFFFD, 0xFFFE, 0xFFFF, 0xFFF4, 0xFFF5, 0xFFF6, 0xFFF7 };
  const char * in = xt_tmp("l12.mp2");
  u8 * t = xmalloc(1 << 17);
  char name[64];
  int i, j;
  sz n;
  xt_rng r;
  xt_section_begin("mpeg audio layer I and II round trip");
  xt_seed(&r, 12);
  Fi(8, Fj(12,
    u32 h = (u32) V[i] << 16 | (u32) (2 + xt_next(&r, 13)) << 12 | (u32) (j % 3) << 10 |
            (u32) (j >> 2 & 3) << 6 | xt_next(&r, 4) << 4 | xt_next(&r, 2) << 2;
    int fb = 0;
    if (j == 11) { h &= ~0xF000u;  fb = V[i] >> 1 & 1 ? 400 : 517; }
    n = l12_frames(t, h, fb, -1, 24, j & 1, &r);
    snprintf(name, sizeof name, "header %08lx", (unsigned long) h);
    CHECK(l12_sniff(t, n, 1, 0), "%s: not taken for MPEG audio", name);
    CHECK(!l12_sniff(t, n / 24 * 3, 0, 0), "%s: taken with too few frames", name);
    if (j == 10) n -= 100;
    xt_spew(in, t, n);
    l12_rt(in, name)));
  xfree(t);  xt_unlink(in);
}

static sz l12_coded(const u8 * t, sz n, int cfg, int fill, u8 ** out) {
  l12_frame * f = xmalloc(sizeof *f);
  l12_hdr d;
  rc_enc e;
  l12_mdl * m;
  sz at, len;
  rc_enc_init(&e);
  m = l12_mdl_new(cfg, &e, NULL);
  for (at = 0; at < n; at += (sz) d.bytes) {
    l12_header(rd32be(t + at), 0, &d);
    memset(f, fill, sizeof *f);
    l12_shape(f, &d, l12_table(&d));
    if (l12_parse(f, t + at, d.bytes)) l12_mdl_frame(m, f);
  }
  len = rc_enc_finish(&e);
  *out = xmalloc(len + 1);
  memcpy(*out, rc_enc_data(&e), len);
  rc_enc_free(&e);  l12_mdl_free(m);  xfree(f);
  return len;
}

static void t_l12_state(void) {
  static const u32 H[] = { 0xFFFD8400u, 0xFFFD8464u, 0xFFF744C0u, 0xFFFF8400u };
  u8 * t = xmalloc(1 << 17), * a, * b;
  int i, j;
  xt_rng r;
  xt_section_begin("mpeg audio layer I and II leftover state");
  xt_seed(&r, 17);
  Fi((int) ARRAY_LEN(H), Fj(BLR_NLEV,
    int cfg = l12_level_cfg(j + 1, SIZE_MAX);
    sz n, na, nb;
    if (j && cfg == l12_level_cfg(j, SIZE_MAX)) continue;
    n = l12_frames(t, H[i], 0, -1, 24, 1, &r);
    na = l12_coded(t, n, cfg, 0, &a);  nb = l12_coded(t, n, cfg, 0xA5, &b);
    CHECK(na == nb && !memcmp(a, b, na), "header %08lx, level %d: old frame data was used",
          (unsigned long) H[i], j + 1);
    xfree(a);  xfree(b)));
  xfree(t);
}

#define L12_TILES 64

static void t_l12_twin(void) {
  u8 * s, * t;
  sz n, k;
  long na;
  l12_job j;
  blr_op o;
  int rc;
  xt_section_begin("mpeg audio layer I and II identical channels");
  if (!xt_regress) { CHECK(0, "BLR_TEST_REGRESS must be set");  return; }
  s = slurp(xt_fixture(xt_regress, "p01-same-channels.mp2"), &n);
  t = xmalloc(n * L12_TILES);
  Fk(L12_TILES, memcpy(t + k * n, s, n));
  j.in = xt_tmp("l12.mp2");  j.arc = xt_tmp("l.blr");  j.out = xt_tmp("l.out");
  j.cfg = l12_level_cfg(1, SIZE_MAX);
  xt_spew(j.in, t, n * L12_TILES);
  blr_op_init(&o, 0);
  rc = blr_op_run(&o, l12_body, &j);
  blr_op_free(&o);
  na = xt_file_size(j.arc);
  CHECK(!rc && xt_same_file(j.in, j.out), "identical channels: not lossless");
  CHECK(na < (long) (n * L12_TILES / 20 * 9), "identical channels: %ld of %lu bytes",
        na, (unsigned long) (n * L12_TILES));
  xfree(s);  xfree(t);
  xt_unlink(j.in);  xt_unlink(j.arc);  xt_unlink(j.out);
}

static void t_l12_damage(void) {
  static const char * const NAME[] = {
    "a cut stream", "junk before frames", "joined streams", "flipped bytes",
    "random bytes", "an empty file", "a long gap between frames", "frames without samples",
    "junk after every third frame", "broken allocations",
    "free format in both layers", "full scale next to silence"
  };
  const char * in = xt_tmp("l12.mp2");
  u8 * t = xcalloc(1, 1 << 19), * a = xmalloc(1 << 16), * b = xmalloc(1 << 16);
  int i, j, k;
  sz n, na, nb;
  xt_rng r;
  xt_section_begin("mpeg audio layer I and II damaged input");
  xt_seed(&r, 13);
  na = l12_frames(a, 0xFFFD8400u, 0, -1, 40, 1, &r);
  nb = l12_frames(b, 0xFFF744C0u, 0, -1, 40, 0, &r);
  Fi(12,
    n = 0;
    switch (i) {
    case 0: n = na * 2 / 3;  memcpy(t, a, n);  break;
    case 1:
      Fj(1000, t[j] = (u8) xt_next(&r, 256));
      memcpy(t + 1000, a, na);  n = na + 1000;  break;
    case 2: memcpy(t, a, na);  memcpy(t + na, b, nb);  n = na + nb;  break;
    case 3:
      memcpy(t, b, nb);  n = nb;
      for (j = 100; j < (int) n; j += 211) t[j] ^= (u8) (1 + xt_next(&r, 255));
      break;
    case 4: n = 4096;  Fj((int) n, t[j] = (u8) xt_next(&r, 256));  break;
    case 5: break;
    case 6:
      memcpy(t, a, na);  n = na + 400000;
      Fj(400000, t[na + (sz) j] = (u8) (j % 977 ? j * 7 : 0xFF));
      memcpy(t + n, b, nb);  n += nb;  break;
    case 7:
      memset(t, 0, 20 * 64);  n = 20 * 64;
      Fj(64, wr16be(t + 20 * j, 0xFFFF);  wr16be(t + 20 * j + 2, 0x00C0));  break;
    case 8:
      Fj(12, na = l12_frames(t + n, 0xFFFD8400u, 0, -1, 3, 0, &r);  n += na;
             memset(t + n, 0x20, 14);  n += 14);
      CHECK(l12_sniff(t, n, 0, 0), "%s: not taken for MPEG audio", NAME[i]);
      break;
    case 9:
      Fj(200, na = l12_frames(t + n, 0xFFFD8400u, 0, -1, 1, 0, &r);
              if (j % 4 == 3) Fk(60, t[n + 4 + (sz) k] = (u8) xt_next(&r, 256));
              n += na);
      break;
    case 10:
      Fj(6, u32 h = j & 1 ? 0xFFFF0400u : 0xFFFD0400u;
            n += l12_frames(t + n, h, 1000, j & 1 ? -1 : 3, 12, 0, &r));
      break;
    case 11:
      Fj(120, u32 h = j / 3 & 1 ? 0xFFFDA400u : 0xFFFDA440u;
              n += l12_frames(t + n, h, 0, -1, 1, j / 4 & 1 ? L12_LOUD : L12_FAINT, &r));
      break;
    }
    xt_spew(in, t, n);
    l12_rt(in, NAME[i]));
  xfree(t);  xfree(a);  xfree(b);  xt_unlink(in);
}

static void t_flac(void) {
  static const char * const EXT[2] = { ".flac", ".oga" };
  int cfg[100], n = flac_cfgs(cfg), e, j;
  long sizes[100], in = 0;
  xt_section_begin("flac round trip");
  CHECK(n >= 3 && flac_level_cfg(1, 1 << 20, SIZE_MAX) == cfg[0] &&
        flac_level_cfg(20, 1 << 20, SIZE_MAX) == cfg[n - 2] &&
        flac_level_cfg(20, 1000, 1000) == cfg[n - 1],
        "FLAC levels do not span the configurations");
  Fj(n, sizes[j] = 0);
  for (e = 0; e < 2; e++) {
    char ** files = xt_files(EXT[e]), ** p;
    if (!*files) CHECK(0, "no %s fixtures: is BLR_TEST_DATA set?", EXT[e]);
    for (p = files; *p; p++) {
      long before[100];
      int k = flac_sniff(*p);
      CHECK(k == (e ? FLAC_OGG : FLAC_NATIVE), "%s: sniffed as %d",
            xt_basename(*p), k);
      Fj(n, before[j] = sizes[j]);
      flac_rt(*p, xt_basename(*p), cfg, n, sizes, 0);
      in += xt_file_size(*p);
      xt_trace("%-24s %8ld -> %8ld (-1) %8ld (-20)", xt_basename(*p),
               xt_file_size(*p), sizes[0] - before[0],
               sizes[n - 2] - before[n - 2]);
    }
    xt_files_free(files);
  }
  xt_section_begin("flac effort scale");
  CHECK(sizes[n - 2] < sizes[0] && sizes[0] < in, "FLAC: the top "
        "configuration (%ld bytes) is not below the first (%ld) below the "
        "input (%ld)", sizes[n - 2], sizes[0], in);
}

static void t_flac_damage(void) {
  static const char * const A = "b192_lpc32.flac";
  static const char * const B = "st_ogg.oga";
  const char * in = xt_tmp("dmg.flac");
  int cfg[2], i, j;
  sz na, nb;
  u8 * a, * b, * t;
  xt_rng r;
  xt_section_begin("flac damaged input");
  a = slurp(xt_fixture(xt_data, A), &na);
  b = slurp(xt_fixture(xt_data, B), &nb);
  t = xmalloc(2 * (na + nb) + 8192);
  cfg[0] = flac_level_cfg(1, 1 << 20, SIZE_MAX);
  cfg[1] = flac_level_cfg(8, 1 << 20, SIZE_MAX);
  xt_seed(&r, 9);
  Fi(14,
    sz n = 0;
    const u8 * s = i & 1 ? b : a;
    sz ns = i & 1 ? nb : na;
    switch (i >> 1) {
    case 0: n = ns * 2 / 3;  memcpy(t, s, n);  break;
    case 1:
      memcpy(t, s, ns);  n = ns;
      for (j = (int) ns / 4; j < (int) n; j += 997)
        t[j] ^= (u8) (1 + xt_next(&r, 255));
      break;
    case 2:
      memcpy(t, s, ns);  n = ns;
      Fj(3000, t[n++] = (u8) xt_next(&r, 256));
      break;
    case 3:
      memcpy(t, s, ns / 2);  n = ns / 2;
      Fj(777, t[n++] = (u8) xt_next(&r, 256));
      memcpy(t + n, s + ns / 2, ns - ns / 2);  n += ns - ns / 2;
      break;
    case 4: memcpy(t, s, ns);  memcpy(t + ns, s, ns);  n = 2 * ns;  break;
    case 5:
      memcpy(t, s, ns);  n = ns;
      for (j = 0; j + 1 < (int) n; j++)
        if (t[j] == 0xFF && (t[j + 1] & 0xFE) == 0xF8 && xt_next(&r, 3) == 0)
          t[j + 2] ^= 0x10;
      break;
    case 6: n = 4096;  Fj((int) n, t[j] = (u8) xt_next(&r, 256));  break;
    }
    xt_spew(in, t, n);
    flac_rt(in, i >> 1 == 0 ? "a cut stream" : i >> 1 == 1 ? "flipped bytes"
                : i >> 1 == 2 ? "junk after the frames"
                : i >> 1 == 3 ? "junk between frames"
                : i >> 1 == 4 ? "a stream twice" : i >> 1 == 5
                ? "damaged frame headers" : "random bytes", cfg, 2, NULL,
            i >> 1 == 1 || i >> 1 == 6));
  xt_spew(in, t, 0);
  CHECK(flac_pack(in, xt_tmp("f.blr"), cfg[0]) == BLR_EXIT_REFUSED,
        "an empty file is taken for FLAC");
  memcpy(t, "fLaC\200\0\0\042", 8);  memset(t + 8, 0, 34);
  xt_spew(in, t, 42);
  flac_rt(in, "a STREAMINFO of zeros", cfg, 2, NULL, 1);
  memcpy(t, "fLaC\0\0\0\042", 8);
  xt_spew(in, t, 42);
  CHECK(flac_pack(in, xt_tmp("f.blr"), cfg[0]) == BLR_EXIT_REFUSED,
        "metadata past the end of the file is taken");
  xt_unlink(in);  xt_unlink(xt_tmp("f.blr"));
  xfree(t);  xfree(a);  xfree(b);
}

typedef struct { int enc, lev;  const char * in, * out; } code_job;

static void code_quiet(void * ctx, const char * msg) { (void) ctx;  (void) msg; }

static int code_body(void * p) {
  code_job * j = p;
  return blr_code(j->enc, j->in, j->out, j->lev, 0);
}

static int code_run(int enc, const char * in, const char * out, int lev) {
  code_job j;
  blr_op o;
  int rc;
  j.enc = enc;  j.in = in;  j.out = out;  j.lev = lev;
  blr_op_init(&o, 0);
  o.say = code_quiet;
  rc = blr_op_run(&o, code_body, &j);
  blr_op_free(&o);
  return rc;
}

static void theora_rt(const char * in, const char * name, int lev, long * size) {
  const char * arc = xt_tmp("t.blr"), * out = xt_tmp("t.out");
  int r = code_run(1, in, arc, lev);
  if (size) *size = 0;
  CHECK(!r && !strcmp(blr_archive_ext(arc), ".ogv") &&
        !code_run(0, arc, out, lev) &&
        xt_same_file(in, out), "%s: not lossless at -%d", name, lev);
  if (size) *size = xt_file_size(arc);
  xt_unlink(arc);  xt_unlink(out);
}

static void t_theora(void) {
  char ** files = xt_files(".ogv"), ** p;
  long sum[21], in = 0, n;
  int i;
  xt_section_begin("theora round trip");
  if (!*files) CHECK(0, "no .ogv fixtures: is BLR_TEST_DATA set?");
  Fi(21, sum[i] = 0);
  for (p = files; *p; p++) {
    CHECK(theora_sniff(*p), "%s: not taken for Theora", xt_basename(*p));
    for (i = 1; i <= 20; i++) {
      theora_rt(*p, xt_basename(*p), i, &n);
      CHECK(n < xt_file_size(*p) * 3 / 4, "%s: %ld bytes at -%d, input %ld",
            xt_basename(*p), n, i, xt_file_size(*p));
      sum[i] += n;
    }
    in += xt_file_size(*p);
  }
  xt_files_free(files);
  xt_section_begin("theora effort scale");
  CHECK(sum[20] < sum[8] && sum[8] < sum[1] && sum[1] < in,
        "Theora: %ld bytes at -1, %ld at -8, %ld at -20, input %ld", sum[1],
        sum[8], sum[20], in);
}

static void t_theora_damage(void) {
  static const char * const FX[3] = { "th_vorbis.ogv", "th_422.ogv", "th_444.ogv" };
  static const char * const WHAT[] = {
    "a cut file", "flipped bytes", "flipped bytes, valid checksums",
    "junk between pages", "a file twice", "a page less", "a page twice",
    "a picture of 1048560 pixels", "a setup packet of zeros"
  };
  const char * in = xt_tmp("dmg.ogv");
  int i, j, k;
  xt_rng r;
  xt_section_begin("theora damaged input");
  xt_seed(&r, 21);
  Fi(3,
    sz na, n;
    u8 * a = slurp(xt_fixture(xt_data, FX[i]), &na), * t = xmalloc(2 * na + 8192);
    for (k = 0; k < 9; k++) for (j = 0; j < 6; j++) {
      ogg_page p;
      sz at = 0, len = 0, pick = 1 + xt_next(&r, 6), q = 0;
      memcpy(t, a, na);  n = na;
      while (q < pick && (len = ogg_parse(&p, a + at, na - at)) != 0 &&
             at + len < na) { at += len;  q++; }
      len = ogg_parse(&p, a + at, na - at);
      switch (k) {
      case 0: n = 100 + xt_next(&r, (u32) na - 100);  break;
      case 1:
        for (q = 0; q <= (sz) j * 4; q++)
          t[400 + xt_next(&r, (u32) na - 400)] ^= (u8) (1 + xt_next(&r, 255));
        break;
      case 2: {
        sz b = at + OGG_HDRMIN + (sz) p.nseg;
        if (p.blen) {
          t[b + xt_next(&r, (u32) p.blen)] ^= (u8) (1 + xt_next(&r, 255));
          t[b + xt_next(&r, (u32) p.blen)] ^= (u8) (1 + xt_next(&r, 255));
        }
        ogg_crc_set(t + at, len);
        break; }
      case 3:
        memcpy(t + at + 777, a + at, na - at);  n += 777;
        for (q = 0; q < 777; q++) t[at + q] = (u8) xt_next(&r, 256);
        break;
      case 4: memcpy(t + na, a, na);  n = 2 * na;  break;
      case 5: memmove(t + at, a + at + len, na - at - len);  n -= len;  break;
      case 6: memcpy(t + at + len, a + at, na - at);  n += len;  break;
      case 7:
        len = ogg_parse(&p, t, na);
        t[28 + 10] = 0xFF;  t[28 + 11] = 0xFF;
        if (j & 1) { t[28 + 12] = 0xFF;  t[28 + 13] = 0xFF; }
        ogg_crc_set(t, len);
        break;
      case 8:
        memset(t + at + OGG_HDRMIN + p.nseg + 7, 0, p.blen > 7 ? p.blen - 7 : 0);
        ogg_crc_set(t + at, len);
        break;
      }
      xt_spew(in, t, n);
      theora_rt(in, WHAT[k], j & 1 ? 20 : j & 2 ? 8 : 1, NULL);
    }
    xfree(t);  xfree(a));
  xt_unlink(in);
}

static void t_theora_archives(void) {
  static const int LEV[4] = { 1, 5, 12, 20 };
  const char * in = xt_fixture(xt_data, "th_vorbis.ogv");
  const char * arc = xt_tmp("t.blr"), * bad = xt_tmp("tb.blr"), * out = xt_tmp("t.out");
  int i, j;
  xt_rng r;
  xt_section_begin("theora damaged archives");
  xt_seed(&r, 22);
  Fi(4,
    sz n;
    u8 * a;
    if (code_run(1, in, arc, LEV[i])) { CHECK(0, "th_vorbis.ogv encodes");  continue; }
    a = slurp(arc, &n);
    for (j = 0; j < 40; j++) {
      sz at = xt_next(&r, (u32) n), k = j % 5 ? n : at;
      u8 was = a[at];
      int rc;
      if (j % 5) a[at] ^= (u8) (1 + xt_next(&r, 255));
      xt_spew(bad, a, k);
      a[at] = was;
      xt_unlink(out);
      rc = code_run(0, bad, out, 1);
      CHECK(rc == BLR_EXIT_REFUSED || (!rc && xt_same_file(in, out)),
            "damage at %lu, level -%d: exit %d", (unsigned long) at, LEV[i], rc);
    }
    xfree(a));
  xt_unlink(arc);  xt_unlink(bad);  xt_unlink(out);
}

static sz page_put(u8 * o, const u8 * b, sz n, u32 seq, uint64_t gran) {
  sz at = 0, len = 0;
  int more = 1;
  while (more) {
    u8 * h = o + len;
    int k = 0;
    sz bl = 0;
    while (k < 255 && more) {
      sz l = MIN(n - at - bl, 255);
      h[OGG_HDRMIN + k++] = (u8) l;  bl += l;  more = l == 255;
    }
    memset(h, 0, OGG_HDRMIN);
    memcpy(h, "OggS", 4);  h[5] = at > 0;
    wr64le(h + 6, more ? ~(uint64_t) 0 : gran);
    wr32le(h + 14, 7);  wr32le(h + 18, seq++);  h[26] = (u8) k;
    memcpy(h + OGG_HDRMIN + k, b + at, bl);
    ogg_crc_set(h, OGG_HDRMIN + (sz) k + bl);
    at += bl;  len += OGG_HDRMIN + (sz) k + bl;
  }
  return len;
}

static void t_theora_splits(void) {
  const char * in = xt_tmp("split.ogv");
  sz na, at = 0, len, nh = 0, n, k;
  u8 * a = slurp(xt_fixture(xt_data, "th_420.ogv"), &na), * b = xmalloc(na), * o;
  ogg_page p;
  th_setup s;
  th_frame f;
  int i;
  xt_section_begin("theora picture with many end-of-block runs");
  a[38] = 0;  a[39] = 160;  a[40] = 0;  a[41] = 70;
  while ((len = ogg_parse(&p, a + at, na - at)) != 0 && !(p.glo | p.ghi)) {
    memcpy(b + nh, a + at + OGG_HDRMIN + p.nseg, p.blen);  nh += p.blen;  at += len;
  }
  for (k = 0; k + 7 < nh && memcmp(b + k, "\202theora", 7);) k++;
  memset(&s, 0, sizeof s);
  CHECK(at && th_ident(&s, b, 42) && th_tables(&s, b + k, nh - k) &&
        th_geom(&s, (sz) 1 << 20) && s.nf == 67200, "the headers parse");
  if (s.nf != 67200) { th_setup_free(&s);  xfree(a);  xfree(b);  return; }
  ogg_crc_set(a, OGG_HDRMIN + 1 + 42);
  th_frame_init(&f, &s);
  f.nq = 1;  f.q[0] = 20;  f.ncod = s.nf;  f.nsplit = s.nf - 1;
  f.split = xgrow(f.split, &f.caps, (sz) s.nf, sizeof *f.split, 64);
  memset(f.cod, 1, (sz) s.nf);
  Fi(s.nf, f.split[i] = (u32) i + 1;  f.head[i] = -1);
  k = 0;
  Fi(16 * s.nsb, if (s.hil[i] >= 0) f.list[k++] = s.hil[i]);
  n = th_write(&f, &s);
  o = xmalloc(at + 4 * (n + n / 128 + 4096));
  memcpy(o, a, at);
  Fi(3, at += page_put(o + at, f.out, n, 100u * (u32) (i + 1),
                       (uint64_t) (i + 1) << s.shift));
  CHECK(n && th_parse(&f, &s, f.out, n) && f.nsplit == s.nf - 1,
        "a picture with %d runs parses", f.nsplit);
  xt_spew(in, o, at);
  theora_rt(in, "many runs", 1, NULL);
  theora_rt(in, "many runs", 5, NULL);
  xt_unlink(in);
  th_frame_free(&f);  th_setup_free(&s);
  xfree(a);  xfree(b);  xfree(o);
}

static void t_theora_nested(void) {
  const char * arc = xt_tmp("n.blr"), * out = xt_tmp("n.out");
  sz n, k, i, h = ARC_HDRMIN;
  u8 * a, * b;
  xt_section_begin("theora archive in a theora archive");
  CHECK(!code_run(1, xt_fixture(xt_data, "th_420.ogv"), arc, 1), "it encodes");
  a = slurp(arc, &n);
  k = 20000;
  b = xmalloc(k * (h + 8) + n);
  Fi(k,
    memcpy(b + i * (h + 8), a, h);
    b[i * (h + 8) + ARC_AT_B] = 1;
    wr64le(b + i * (h + 8) + h, (k - 1 - i) * (h + 8) + n));
  memcpy(b + k * (h + 8), a, n);
  xt_spew(arc, b, k * (h + 8) + n);
  CHECK(code_run(0, arc, out, 1) == BLR_EXIT_REFUSED, "it is refused");
  xt_unlink(arc);  xt_unlink(out);
  xfree(a);  xfree(b);
}

static int spx_same(const char * in, int cfg, sz * size) {
  const char * arc = xt_tmp("x.blr"), * out = xt_tmp("x.out");
  ogg_cfgs c;
  int ok;
  memset(&c, 0, sizeof c);
  c.speex = cfg;
  xt_unlink(arc);  xt_unlink(out);
  spx_pack(in, arc, &c);
  *size = (sz) xt_file_size(arc);
  ok = !strcmp(blr_archive_ext(arc), ".spx") && !spx_unpack(arc, out) &&
       xt_same_file(in, out);
  xt_unlink(arc);  xt_unlink(out);
  return ok;
}

static void t_speex(void) {
  char ** files = xt_files(".spx");
  int i, j, n = xt_files_count(files);
  xt_section_begin("speex round trip");
  if (!n) CHECK(0, "no Speex fixtures: is BLR_TEST_DATA set?");
  Fi(n,
    sz a = 0, z = 0, t = 0;
    Fj(BLR_NLEV,
      CHECK(spx_same(files[i], spx_level_cfg(j + 1, SIZE_MAX), &t),
            "%s: not lossless at depth %d", xt_basename(files[i]), j);
      if (!j) a = t;
      z = t);
    CHECK(z < a, "%s: depth 19 (%ld bytes) is not smaller than depth 0 "
          "(%ld bytes)", xt_basename(files[i]), (long) z, (long) a));
  xt_files_free(files);
}

#define SPX_SUM8  0x82838C69UL
#define SPX_SUM20 0x943C90D1UL

static void t_speex_same(void) {
  char ** files = xt_files(".spx"), ** p;
  u32 sum[2] = { 0, 0 };
  int i;
  xt_section_begin("speex archives are the same on every machine");
  for (p = files; *p; p++) Fi(2,
    const char * arc = xt_tmp("x.blr");
    ogg_cfgs c;
    arc_head h;
    u8 * b;
    sz n;
    memset(&c, 0, sizeof c);
    c.speex = spx_level_cfg(i ? BLR_NLEV : 8, SIZE_MAX);
    spx_pack(*p, arc, &c);
    b = slurp(arc, &n);
    if (!arc_head_get(b, n, &h)) sum[i] = crc32c(sum[i], b + h.len, n - h.len);
    xfree(b);  xt_unlink(arc));
  xt_files_free(files);
  CHECK(sum[0] == SPX_SUM8 && sum[1] == SPX_SUM20,
        "checksums %08lx and %08lx", (unsigned long) sum[0],
        (unsigned long) sum[1]);
}

static void t_speex_packets(void) {
  sx_ctx * c = xmalloc(sizeof *c);
  u8 b[640][72], o[80];
  int len[640], i, j, k, bad = 0;
  xt_rng r;
  xt_section_begin("speex packets");
  xt_seed(&r, 20261227UL);
  Fj(8,
    const int cfg = spx_level_cfg(1 + (int) xt_next(&r, BLR_NLEV), SIZE_MAX);
    const int lay = 1 + j % 3, fpp = j % 4;
    rc_enc e;
    rc_dec d;
    Fi(640,
      len[i] = (int) xt_next(&r, 70);
      Fk(len[i], b[i][k] = (u8) xt_next(&r, 256));
      if (len[i] && xt_next(&r, 4))
        b[i][0] = (u8) (xt_next(&r, 9) << 3 | xt_next(&r, 8));
      if (len[i] && !xt_next(&r, 8)) b[i][0] = (u8) (13 + xt_next(&r, 2)) << 3);
    sx_init(c, cfg);  sx_begin(c, lay, fpp);
    rc_enc_init(&e);
    Fi(640, sx_enc(c, &e, b[i], (sz) len[i]));
    rc_enc_finish(&e);
    sx_free(c);
    sx_init(c, cfg);  sx_begin(c, lay, fpp);
    rc_dec_init(&d, e.buf + 1, e.len - 1);
    Fi(640,
      sz m;
      memset(o, 0, sizeof o);
      m = sx_dec(c, &d, o, sizeof o);
      if (m != (sz) len[i] || memcmp(o, b[i], m)) { bad++;  break; });
    sx_free(c);  rc_enc_free(&e));
  CHECK(!bad, "%d of 8 streams of random packets differ", bad);
  CHECK(!sx_init(c, SPX_CFG0 - 1) && !sx_init(c, SPX_CFG0 + 255),
        "unknown Speex configurations are refused");
  xfree(c);
}

static void t_l12_cmd(void) {
  if (xt_can_run("mpeg audio layer I and II command line")) t_l12_cli();
}

void xt_run_files(void) {
  static const xt_unit T[] = {
    { t_vorbis, 1 }, { t_opus, 1 }, { t_opus_chain, 1 }, { t_no_eos, 1 },
    { t_acm, 2 }, { t_configs, 12 }, { t_smaller, 11 }, { t_classes, 1 },
    { t_mp3, 5 }, { t_mp3_damage, 2 }, { t_mp3_short_frames, 1 },
    { t_mp3_reservoir, 1 }, { t_mp3_cut_start, 1 }, { t_mp3_windows, 1 },
    { t_l12, 17 }, { t_l12_state, 1 }, { t_l12_twin, 3 }, { t_l12_damage, 4 },
    { t_l12_cmd, 1 },
    { t_flac, 5 }, { t_flac_damage, 1 }, { t_speex, 5 }, { t_speex_same, 1 },
    { t_speex_packets, 1 }, { t_theora, 7 }, { t_theora_damage, 7 },
    { t_theora_archives, 3 }, { t_theora_splits, 1 }, { t_theora_nested, 1 }
  };
  xt_run_units(T, ARRAY_LEN(T));
}

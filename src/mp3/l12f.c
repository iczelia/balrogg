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

#include "mp3/l12f.h"
#include "mp3/mp3.h"

#define KBPS       1000
#define NBRI       15
#define L2_BITS_KB 144000

static const u16 BR1[2][NBRI] = {
  { 0, 32, 48, 56, 64, 80, 96, 112, 128, 144, 160, 176, 192, 224, 256 },
  { 0, 32, 64, 96, 128, 160, 192, 224, 256, 288, 320, 352, 384, 416, 448 }
};

static const u16 BR2[2][NBRI] = {
  { 0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160 },
  { 0, 32, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 384 }
};

const u8 l12_qbits[L12_NQ] = {
  5, 7, 3, 10, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16
};

const u16 l12_qlev[L12_NQ] = {
  3, 5, 7, 9, 15, 31, 63, 127, 255, 511, 1023, 2047, 4095, 8191, 16383,
  32767, 65535
};

#define NKIND 6
#define NO    L12_NOQ

static const u8 KIND[NKIND][16] = {
  { NO, 0, 2, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16 },
  { NO, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 16 },
  { NO, 0, 1, 2, 3, 4, 5, 16, NO, NO, NO, NO, NO, NO, NO, NO },
  { NO, 0, 1, 16, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO },
  { NO, 0, 1, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 },
  { NO, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14 }
};

typedef struct { u8 nsb, end[4], kind[4], bits[4]; } l2tab;

static const l2tab TABS[L12_NTAB] = {
  { 27, { 3, 11, 23, 32 }, { 0, 1, 2, 3 }, { 4, 4, 3, 2 } },
  { 30, { 3, 11, 23, 32 }, { 0, 1, 2, 3 }, { 4, 4, 3, 2 } },
  { 8, { 2, 32, 32, 32 }, { 4, 4, 4, 4 }, { 4, 3, 3, 3 } },
  { 12, { 2, 32, 32, 32 }, { 4, 4, 4, 4 }, { 4, 3, 3, 3 } },
  { 30, { 4, 11, 32, 32 }, { 5, 4, 4, 4 }, { 4, 3, 2, 2 } }
};

int l12_header(u32 h, int freeb, l12_hdr * f) {
  int m1, br;
  f->ver = (u8) (h >> 19 & 3);  f->layer = (u8) (4 - (h >> 17 & 3));
  f->bri = (u8) (h >> 12 & 15);  f->sri = (u8) (h >> 10 & 3);
  if ((h >> 21) != 0x7FF || f->ver == 1 || (f->layer != 1 && f->layer != 2) ||
      (h & 3) == 2 || f->bri == 15 || f->sri == 3)
    return 0;
  f->crc = !(h >> 16 & 1);  f->pad = (u8) (h >> 9 & 1);
  f->mode = (u8) (h >> 6 & 3);  f->mext = (u8) (h >> 4 & 3);
  f->nch = f->mode == 3 ? 1 : 2;
  m1 = f->ver == 3;
  f->rate = mp3_rate_hz[m1][(f->ver >> 1) << 2 | f->sri];
  br = (f->layer == 1 ? BR1 : BR2)[m1][f->bri] * KBPS;
  f->br = br;
  if (!br) f->bytes = freeb + (f->layer == 1 ? 4 * f->pad : f->pad);
  else if (f->layer == 1) f->bytes = (12 * br / f->rate + f->pad) * 4;
  else f->bytes = 144 * br / f->rate + f->pad;
  return br || freeb;
}

int l12_table(const l12_hdr * h) {
  int br;
  if (h->layer == 1) return 0;
  if (h->ver != 3) return 4;
  br = h->bri ? BR2[1][h->bri] : (int) ((int64_t) h->bytes * h->rate / L2_BITS_KB);
  br /= h->nch;
  if (br <= 48) return h->rate == 32000 ? 3 : 2;
  return br <= 80 || h->rate == 48000 ? 0 : 1;
}

void l12_shape(l12_frame * f, const l12_hdr * h, int tab) {
  memset(f, 0, sizeof *f);
  f->layer = h->layer;  f->nch = h->nch;  f->tab = (u8) tab;
  f->nsb = f->layer == 1 ? L12_NSB : TABS[tab].nsb;
  f->ns = f->layer == 1 ? L12_NGR : L12_NS;
  f->bound = h->mode == 1 ? (u8) MIN(4 * (h->mext + 1), f->nsb) : f->nsb;
  f->first = h->crc ? 6 : 4;
}

static int band_row(const l2tab * t, int sb) {
  int i = 0;
  while (sb >= t->end[i]) i++;
  return i;
}

int l12_albits(const l12_frame * f, int sb) {
  const l2tab * t = TABS + f->tab;
  return f->layer == 1 ? 4 : t->bits[band_row(t, sb)];
}

int l12_qclass(const l12_frame * f, int sb, int al) {
  const l2tab * t = TABS + f->tab;
  if (f->layer == 1)
    return !al || al == 15 ? NO : al == 1 ? 0 : al == 2 ? 2 : al + 1;
  return KIND[t->kind[band_row(t, sb)]][al];
}

int l12_sfmask(const l12_frame * f, int si) {
  static const u8 M[4] = { 7, 5, 1, 3 };
  return f->layer == 1 ? 1 : M[si];
}

void l12_sffill(u8 * sf, int si) {
  if (si == 1 || si == 2) sf[1] = sf[0];
  if (si == 2) sf[2] = sf[0];
  if (si == 3) sf[2] = sf[1];
}

static INLINE u32 get(const u8 * b, int * pos, int n) {
  u32 v = rd32be(b + (*pos >> 3)) << (*pos & 7) >> (32 - n);
  *pos += n;
  return v;
}

static INLINE void put(u8 * b, int * pos, int n, u32 v) {
  u8 * p = b + (*pos >> 3);
  v <<= 32 - n - (*pos & 7);
  p[0] = (u8) (p[0] | v >> 24);  p[1] = (u8) (p[1] | v >> 16);
  p[2] = (u8) (p[2] | v >> 8);  p[3] = (u8) (p[3] | v);
  *pos += n;
}

static INLINE int granule_bits(const l12_frame * f, int c) {
  if (c == NO) return 0;
  if (f->layer == 1) return c ? l12_qbits[c] : 2;
  return l12_grouped(f, c) ? l12_qbits[c] : 3 * l12_qbits[c];
}

static int sample_bits(const l12_frame * f) {
  int sb, ch, n = 0;
  for (sb = 0; sb < f->nsb; sb++)
    for (ch = 0; ch < l12_chans(f, sb); ch++) n += granule_bits(f, f->qc[ch][sb]);
  return n * L12_NGR;
}

int l12_parse(l12_frame * f, const u8 * b, int len) {
  int pos = 8 * f->first, i, sb, ch, n = 0;
  if (len < f->first) return 0;
  f->nodd = 0;
  memset(f->odd, 0, sizeof f->odd);
  for (sb = 0; sb < f->nsb; sb++) {
    int k = l12_albits(f, sb), nc = l12_chans(f, sb);
    for (ch = 0; ch < f->nch; ch++) {
      int a = ch < nc ? (int) get(b, &pos, k) : f->al[0][sb];
      f->al[ch][sb] = (u8) a;  f->qc[ch][sb] = (u8) l12_qclass(f, sb, a);
      if (a && f->qc[ch][sb] == NO) return 0;
      n += a != 0;
    }
    if (pos > 8 * len) return 0;
  }
  if (f->layer == 2) {
    if (pos + 2 * n > 8 * len) return 0;
    for (sb = 0; sb < f->nsb; sb++)
      Fi(f->nch, if (f->al[i][sb]) f->si[i][sb] = (u8) get(b, &pos, 2));
  }
  f->crcbits = pos - 8 * f->first;
  if (pos + 18 * n > 8 * len) {
    n = 0;
    for (sb = 0; sb < f->nsb; sb++)
      Fi(f->nch, if (f->al[i][sb]) {
        int m = l12_sfmask(f, f->si[i][sb]);
        n += 6 * ((m & 1) + (m >> 1 & 1) + (m >> 2));
      });
    if (pos + n > 8 * len) return 0;
  }
  for (sb = 0; sb < f->nsb; sb++)
    for (ch = 0; ch < f->nch; ch++) {
      u8 * s = f->sf[ch][sb];
      int m;
      if (!f->al[ch][sb]) continue;
      m = l12_sfmask(f, f->si[ch][sb]);
      Fi(3, if (m >> i & 1) s[i] = (u8) get(b, &pos, 6));
      if (f->layer == 2) l12_sffill(s, f->si[ch][sb]);
    }
  if (pos + sample_bits(f) > 8 * len) return 0;
  for (i = 0; i < L12_NGR; i++)
    for (sb = 0; sb < f->nsb; sb++)
      for (ch = 0; ch < l12_chans(f, sb); ch++) {
        int c = f->qc[ch][sb], lev, mid, k;
        i16 * q = f->q[ch][sb];
        if (c == NO) continue;
        lev = l12_qlev[c];  mid = lev >> 1;  k = l12_qbits[c];
        if (f->layer == 1) { q[i] = (i16) (mid - (int) get(b, &pos, c ? k : 2));  continue; }
        q += 3 * i;
        if (l12_grouped(f, c)) {
          int v = (int) get(b, &pos, k), cube = lev * lev * lev;
          if (v >= cube) {
            q[0] = (i16) (v - cube);  q[1] = q[2] = 0;
            f->odd[ch][sb] |= 1u << i;  f->nodd++;
          } else {
            q[0] = (i16) (mid - v % lev);  v /= lev;
            q[1] = (i16) (mid - v % lev);  q[2] = (i16) (mid - v / lev);
          }
        } else {
          q[0] = (i16) (mid - (int) get(b, &pos, k));
          q[1] = (i16) (mid - (int) get(b, &pos, k));
          q[2] = (i16) (mid - (int) get(b, &pos, k));
        }
      }
  f->endbit = pos;
  return 1;
}

int l12_write(l12_frame * f, u8 * b, int len) {
  int pos = 8 * f->first, i, sb, ch;
  for (sb = 0; sb < f->nsb; sb++) {
    int k = l12_albits(f, sb), nc = l12_chans(f, sb);
    if (pos + nc * k > 8 * len) return 0;
    Fi(nc, put(b, &pos, k, f->al[i][sb]));
  }
  if (f->layer == 2)
    for (sb = 0; sb < f->nsb; sb++)
      Fi(f->nch, if (f->al[i][sb]) {
        if (pos + 2 > 8 * len) return 0;
        put(b, &pos, 2, f->si[i][sb]);
      });
  f->crcbits = pos - 8 * f->first;
  for (sb = 0; sb < f->nsb; sb++)
    for (ch = 0; ch < f->nch; ch++) {
      int m;
      if (!f->al[ch][sb]) continue;
      m = l12_sfmask(f, f->si[ch][sb]);
      if (pos + 18 > 8 * len) return 0;
      Fi(3, if (m >> i & 1) put(b, &pos, 6, f->sf[ch][sb][i]));
    }
  if (pos + sample_bits(f) > 8 * len) return 0;
  for (i = 0; i < L12_NGR; i++)
    for (sb = 0; sb < f->nsb; sb++)
      for (ch = 0; ch < l12_chans(f, sb); ch++) {
        int c = f->qc[ch][sb], lev, mid, k;
        const i16 * q = f->q[ch][sb];
        if (c == NO) continue;
        lev = l12_qlev[c];  mid = lev >> 1;  k = l12_qbits[c];
        if (f->layer == 1) { put(b, &pos, c ? k : 2, (u32) (mid - q[i]));  continue; }
        q += 3 * i;
        if (l12_grouped(f, c))
          put(b, &pos, k, f->odd[ch][sb] >> i & 1
              ? (u32) (lev * lev * lev + q[0])
              : (u32) (mid - q[0] + lev * (mid - q[1] + lev * (mid - q[2]))));
        else {
          put(b, &pos, k, (u32) (mid - q[0]));
          put(b, &pos, k, (u32) (mid - q[1]));
          put(b, &pos, k, (u32) (mid - q[2]));
        }
      }
  f->endbit = pos;
  return 1;
}

u32 l12_crc(const u8 * b, int nbits) {
  u32 c = 0xFFFF;
  int i;
  c = mp3_crc8(mp3_crc8(c, b[2]), b[3]);
  Fi(nbits >> 3, c = mp3_crc8(c, b[6 + i]));
  for (i = nbits & ~7; i < nbits; i++) {
    u32 x = (c >> 15 ^ b[6 + (i >> 3)] >> (7 - (i & 7))) & 1;
    c = (c << 1 & 0xFFFF) ^ (x ? 0x8005u : 0);
  }
  return c;
}

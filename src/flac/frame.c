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

#include "flac/fl.h"

typedef int64_t i64;

static const u8 CRC8[256] = {
  0x00, 0x07, 0x0E, 0x09, 0x1C, 0x1B, 0x12, 0x15, 0x38, 0x3F, 0x36, 0x31,
  0x24, 0x23, 0x2A, 0x2D, 0x70, 0x77, 0x7E, 0x79, 0x6C, 0x6B, 0x62, 0x65,
  0x48, 0x4F, 0x46, 0x41, 0x54, 0x53, 0x5A, 0x5D, 0xE0, 0xE7, 0xEE, 0xE9,
  0xFC, 0xFB, 0xF2, 0xF5, 0xD8, 0xDF, 0xD6, 0xD1, 0xC4, 0xC3, 0xCA, 0xCD,
  0x90, 0x97, 0x9E, 0x99, 0x8C, 0x8B, 0x82, 0x85, 0xA8, 0xAF, 0xA6, 0xA1,
  0xB4, 0xB3, 0xBA, 0xBD, 0xC7, 0xC0, 0xC9, 0xCE, 0xDB, 0xDC, 0xD5, 0xD2,
  0xFF, 0xF8, 0xF1, 0xF6, 0xE3, 0xE4, 0xED, 0xEA, 0xB7, 0xB0, 0xB9, 0xBE,
  0xAB, 0xAC, 0xA5, 0xA2, 0x8F, 0x88, 0x81, 0x86, 0x93, 0x94, 0x9D, 0x9A,
  0x27, 0x20, 0x29, 0x2E, 0x3B, 0x3C, 0x35, 0x32, 0x1F, 0x18, 0x11, 0x16,
  0x03, 0x04, 0x0D, 0x0A, 0x57, 0x50, 0x59, 0x5E, 0x4B, 0x4C, 0x45, 0x42,
  0x6F, 0x68, 0x61, 0x66, 0x73, 0x74, 0x7D, 0x7A, 0x89, 0x8E, 0x87, 0x80,
  0x95, 0x92, 0x9B, 0x9C, 0xB1, 0xB6, 0xBF, 0xB8, 0xAD, 0xAA, 0xA3, 0xA4,
  0xF9, 0xFE, 0xF7, 0xF0, 0xE5, 0xE2, 0xEB, 0xEC, 0xC1, 0xC6, 0xCF, 0xC8,
  0xDD, 0xDA, 0xD3, 0xD4, 0x69, 0x6E, 0x67, 0x60, 0x75, 0x72, 0x7B, 0x7C,
  0x51, 0x56, 0x5F, 0x58, 0x4D, 0x4A, 0x43, 0x44, 0x19, 0x1E, 0x17, 0x10,
  0x05, 0x02, 0x0B, 0x0C, 0x21, 0x26, 0x2F, 0x28, 0x3D, 0x3A, 0x33, 0x34,
  0x4E, 0x49, 0x40, 0x47, 0x52, 0x55, 0x5C, 0x5B, 0x76, 0x71, 0x78, 0x7F,
  0x6A, 0x6D, 0x64, 0x63, 0x3E, 0x39, 0x30, 0x37, 0x22, 0x25, 0x2C, 0x2B,
  0x06, 0x01, 0x08, 0x0F, 0x1A, 0x1D, 0x14, 0x13, 0xAE, 0xA9, 0xA0, 0xA7,
  0xB2, 0xB5, 0xBC, 0xBB, 0x96, 0x91, 0x98, 0x9F, 0x8A, 0x8D, 0x84, 0x83,
  0xDE, 0xD9, 0xD0, 0xD7, 0xC2, 0xC5, 0xCC, 0xCB, 0xE6, 0xE1, 0xE8, 0xEF,
  0xFA, 0xFD, 0xF4, 0xF3
};

static const u16 CRC16[256] = {
  0x0000, 0x8005, 0x800F, 0x000A, 0x801B, 0x001E, 0x0014, 0x8011, 0x8033, 0x0036,
  0x003C, 0x8039, 0x0028, 0x802D, 0x8027, 0x0022, 0x8063, 0x0066, 0x006C, 0x8069,
  0x0078, 0x807D, 0x8077, 0x0072, 0x0050, 0x8055, 0x805F, 0x005A, 0x804B, 0x004E,
  0x0044, 0x8041, 0x80C3, 0x00C6, 0x00CC, 0x80C9, 0x00D8, 0x80DD, 0x80D7, 0x00D2,
  0x00F0, 0x80F5, 0x80FF, 0x00FA, 0x80EB, 0x00EE, 0x00E4, 0x80E1, 0x00A0, 0x80A5,
  0x80AF, 0x00AA, 0x80BB, 0x00BE, 0x00B4, 0x80B1, 0x8093, 0x0096, 0x009C, 0x8099,
  0x0088, 0x808D, 0x8087, 0x0082, 0x8183, 0x0186, 0x018C, 0x8189, 0x0198, 0x819D,
  0x8197, 0x0192, 0x01B0, 0x81B5, 0x81BF, 0x01BA, 0x81AB, 0x01AE, 0x01A4, 0x81A1,
  0x01E0, 0x81E5, 0x81EF, 0x01EA, 0x81FB, 0x01FE, 0x01F4, 0x81F1, 0x81D3, 0x01D6,
  0x01DC, 0x81D9, 0x01C8, 0x81CD, 0x81C7, 0x01C2, 0x0140, 0x8145, 0x814F, 0x014A,
  0x815B, 0x015E, 0x0154, 0x8151, 0x8173, 0x0176, 0x017C, 0x8179, 0x0168, 0x816D,
  0x8167, 0x0162, 0x8123, 0x0126, 0x012C, 0x8129, 0x0138, 0x813D, 0x8137, 0x0132,
  0x0110, 0x8115, 0x811F, 0x011A, 0x810B, 0x010E, 0x0104, 0x8101, 0x8303, 0x0306,
  0x030C, 0x8309, 0x0318, 0x831D, 0x8317, 0x0312, 0x0330, 0x8335, 0x833F, 0x033A,
  0x832B, 0x032E, 0x0324, 0x8321, 0x0360, 0x8365, 0x836F, 0x036A, 0x837B, 0x037E,
  0x0374, 0x8371, 0x8353, 0x0356, 0x035C, 0x8359, 0x0348, 0x834D, 0x8347, 0x0342,
  0x03C0, 0x83C5, 0x83CF, 0x03CA, 0x83DB, 0x03DE, 0x03D4, 0x83D1, 0x83F3, 0x03F6,
  0x03FC, 0x83F9, 0x03E8, 0x83ED, 0x83E7, 0x03E2, 0x83A3, 0x03A6, 0x03AC, 0x83A9,
  0x03B8, 0x83BD, 0x83B7, 0x03B2, 0x0390, 0x8395, 0x839F, 0x039A, 0x838B, 0x038E,
  0x0384, 0x8381, 0x0280, 0x8285, 0x828F, 0x028A, 0x829B, 0x029E, 0x0294, 0x8291,
  0x82B3, 0x02B6, 0x02BC, 0x82B9, 0x02A8, 0x82AD, 0x82A7, 0x02A2, 0x82E3, 0x02E6,
  0x02EC, 0x82E9, 0x02F8, 0x82FD, 0x82F7, 0x02F2, 0x02D0, 0x82D5, 0x82DF, 0x02DA,
  0x82CB, 0x02CE, 0x02C4, 0x82C1, 0x8243, 0x0246, 0x024C, 0x8249, 0x0258, 0x825D,
  0x8257, 0x0252, 0x0270, 0x8275, 0x827F, 0x027A, 0x826B, 0x026E, 0x0264, 0x8261,
  0x0220, 0x8225, 0x822F, 0x022A, 0x823B, 0x023E, 0x0234, 0x8231, 0x8213, 0x0216,
  0x021C, 0x8219, 0x0208, 0x820D, 0x8207, 0x0202
};

u8 fl_crc8(const u8 * b, sz n) {
  u8 c = 0;
  sz i;
  Fi(n, c = CRC8[c ^ b[i]]);
  return c;
}

u16 fl_crc16(u16 c, const u8 * b, sz n) {
  sz i;
  Fi(n, c = (u16) (c << 8 ^ CRC16[(c >> 8) ^ b[i]]));
  return c;
}

void fl_blk_init(fl_blk * k) {
  int c;
  memset(k, 0, sizeof *k);
  for (c = 0; c < FL_MAXCH; c++) {
    k->sig[c] = xmalloc((FL_MAXBS + 1) * sizeof (i32));
    k->res[c] = xmalloc((FL_MAXBS + 1) * sizeof (i32));
    k->x[c] = xmalloc((FL_MAXBS + 1) * sizeof (i32));
    k->rice[c] = xmalloc((sz) 1 << FL_MAXPO);
    k->esc[c] = xmalloc((sz) 1 << FL_MAXPO);
  }
  k->cap = 1 << 16;
  k->out = xmalloc(k->cap);
}

void fl_blk_free(fl_blk * k) {
  int c;
  for (c = 0; c < FL_MAXCH; c++) {
    xfree(k->sig[c]);  xfree(k->res[c]);  xfree(k->x[c]);
    xfree(k->rice[c]);  xfree(k->esc[c]);
  }
  xfree(k->out);
  memset(k, 0, sizeof *k);
}

u32 fl_bs_of(int code) {
  if (code == 1) return 192;
  if (code >= 2 && code <= 5) return 576u << (code - 2);
  if (code >= 8) return 256u << (code - 8);
  return 0;
}

int fl_nch(int chc) { return chc < 8 ? chc + 1 : chc <= FC_MS ? 2 : 0; }

int fl_bps_of(int ssc, int si_bps) {
  static const int T[8] = { 0, 8, 12, 0, 16, 20, 24, 32 };
  return ssc ? T[ssc] : si_bps;
}

int fl_sub_bps(const fl_frame * f, int ch) {
  int side = (f->chc == FC_LS || f->chc == FC_MS) ? ch == 1
           : f->chc == FC_RS ? ch == 0 : 0;
  return f->bps + side;
}

typedef struct { const u8 * b;  sz n, pos;  int bad; } br;

static INLINE uint64_t br_win(const br * r) {
  sz at = r->pos >> 3, i;
  uint64_t w = 0;
  if (LIKELY(at + 8 <= r->n)) {
    Fi(8, w = w << 8 | r->b[at + i]);
  } else Fi(8, w = w << 8 | (at + i < r->n ? r->b[at + i] : 0));
  return w << (r->pos & 7);
}

static INLINE u32 br_get(br * r, int k) {
  u32 v;
  if (!k) return 0;
  if (UNLIKELY(r->pos + (sz) k > r->n * 8)) {
    r->bad = 1;  r->pos = r->n * 8;  return 0;
  }
  v = (u32) (br_win(r) >> (64 - k));
  r->pos += (sz) k;
  return v;
}

static INLINE i32 br_sget(br * r, int k) {
  u32 v = br_get(r, k);
  if (!k) return 0;
  if (k < 32 && v >> (k - 1)) v |= ~0u << k;
  return (i32) v;
}

static INLINE u32 br_unary(br * r, u32 lim) {
  u32 q = 0;
  for (;;) {
    uint64_t w;
    int z;
    if (UNLIKELY(r->pos >= r->n * 8)) { r->bad = 1;  return 0; }
    w = br_win(r);
    if (w) {
      z = 64 - (int) blr_ilog64(w);
      if (r->pos + (sz) z + 1 > r->n * 8) { r->bad = 1;  return 0; }
      r->pos += (sz) z + 1;  q += (u32) z;
      if (q > lim) { r->bad = 1;  return 0; }
      return q;
    }
    z = 64 - (int) (r->pos & 7);
    r->pos += (sz) z;  q += (u32) z;
    if (q > lim) { r->bad = 1;  return 0; }
  }
}

static int utf8_get(const u8 * b, sz n, uint64_t * v) {
  int len, i;
  uint64_t x;
  if (!n) return 0;
  if (b[0] < 0x80) { *v = b[0];  return 1; }
  if (b[0] < 0xC0) return 0;
  len = b[0] < 0xE0 ? 2 : b[0] < 0xF0 ? 3 : b[0] < 0xF8 ? 4 : b[0] < 0xFC ? 5
      : b[0] < 0xFE ? 6 : b[0] == 0xFE ? 7 : 0;
  if (!len || (sz) len > n) return 0;
  x = len == 7 ? 0 : (uint64_t) (b[0] & (0x7F >> len));
  for (i = 1; i < len; i++) {
    if ((b[i] & 0xC0) != 0x80) return 0;
    x = x << 6 | (b[i] & 0x3F);
  }
  *v = x;
  return len;
}

static int utf8_put(u8 * b, uint64_t v) {
  int len, i;
  if (v < 0x80) { b[0] = (u8) v;  return 1; }
  len = v < 0x800 ? 2 : v < 0x10000 ? 3 : v < 0x200000 ? 4
      : v < 0x4000000 ? 5 : v < 0x80000000UL ? 6 : 7;
  for (i = len - 1; i > 0; i--) { b[i] = (u8) (0x80 | (v & 0x3F));  v >>= 6; }
  b[0] = len == 7 ? 0xFE : (u8) ((0xFF00 >> len) | v);
  return len;
}

static INLINE i64 fixed_pred(const i32 * v, int order) {
  switch (order) {
  case 1: return v[-1];
  case 2: return 2 * (i64) v[-1] - v[-2];
  case 3: return 3 * ((i64) v[-1] - v[-2]) + v[-3];
  case 4: return 4 * ((i64) v[-1] + v[-3]) - 6 * (i64) v[-2] - v[-4];
  }
  return 0;
}

static INLINE i64 lpc_pred(const i32 * v, const i32 * c, int order, int sh) {
  i64 s = 0;
  int j;
  Fj(order, s += (i64) c[j] * v[-1 - j]);
  return s >> sh;
}

static int sub_parse(br * r, fl_sub * s, int bps, u32 bs, i32 * sig,
                     i32 * res, u8 * rice, u8 * esc) {
  u32 t, i, n;
  int w = 0, sb, p, np;
  if (br_get(r, 1)) return 0;
  t = br_get(r, 6);
  if (br_get(r, 1)) w = 1 + (int) br_unary(r, 40);
  if (r->bad || w >= bps) return 0;
  s->wasted = (u8) w;  sb = bps - w;  s->bps = sb;
  s->order = 0;  s->prec = 0;  s->shift = 0;  s->method = 0;  s->porder = 0;
  if (t == 0) {
    s->type = FT_CONST;
    s->cval = br_sget(r, sb);
    Fi(bs, sig[i] = s->cval);
  } else if (t == 1) {
    s->type = FT_VERB;
    Fi(bs, sig[i] = br_sget(r, sb));
  } else if (t >= 8 && t <= 12) {
    s->type = FT_FIXED;  s->order = (u8) (t - 8);
  } else if (t >= 32) {
    s->type = FT_LPC;  s->order = (u8) ((t & 31) + 1);
  } else return 0;
  if (s->type >= FT_FIXED) {
    u32 o = s->order;
    i32 lo = -(i32) (1u << (sb - 1)), hi = (i32) (1u << (sb - 1)) - 1;
    if (o > bs) return 0;
    Fi(o, sig[i] = br_sget(r, sb));
    if (s->type == FT_LPC) {
      int pr = (int) br_get(r, 4);
      if (pr == 15) return 0;
      s->prec = (u8) (pr + 1);
      s->shift = br_sget(r, 5);
      if (s->shift < 0) return 0;
      Fi(o, s->coef[i] = br_sget(r, s->prec));
    }
    s->method = (u8) br_get(r, 2);
    s->porder = (u8) br_get(r, 4);
    if (r->bad || s->method > 1) return 0;
    np = 1 << s->porder;
    if (bs % (u32) np || (bs >> s->porder) < o) return 0;
    for (p = 0, i = o; p < np; p++) {
      int kb = s->method ? 5 : 4, k = (int) br_get(r, kb);
      n = (bs >> s->porder) - (p ? 0 : o);
      rice[p] = (u8) k;
      if (k == (1 << kb) - 1) {
        int e = (int) br_get(r, 5);
        esc[p] = (u8) e;
        while (n--) res[i++] = br_sget(r, e);
      } else {
        while (n--) {
          u32 q = br_unary(r, k ? 0xFFFFFFFFu >> k : 0xFFFFFFFFu),
              u = q << k | br_get(r, k);
          res[i++] = (i32) (u >> 1 ^ (0u - (u & 1)));
        }
      }
      if (r->bad) return 0;
    }
    for (i = o; i < bs; i++) {
      i64 v = res[i] + (s->type == FT_LPC
                          ? lpc_pred(sig + i, s->coef, (int) o, s->shift)
                          : fixed_pred(sig + i, (int) o));
      if (res[i] == INT32_MIN || v < lo || v > hi) return 0;
      sig[i] = (i32) v;
    }
  }
  if (r->bad) return 0;
  if (w) Fi(bs, sig[i] = (i32) ((u32) sig[i] << w));
  return 1;
}

static sz parse(fl_blk * k, const u8 * b, sz n, int si_bps, sz * used,
                int strict) {
  fl_frame * f = &k->f;
  br r;
  sz at;
  int c, u;
  uint64_t num;
  if (used) *used = 0;
  if (n < 6 || b[0] != 0xFF || (b[1] & 0xFE) != 0xF8) return 0;
  f->strat = b[1] & 1;
  f->bsc = b[2] >> 4;  f->src = b[2] & 15;
  f->chc = b[3] >> 4;  f->ssc = (b[3] >> 1) & 7;
  if (b[3] & 1 || !f->bsc || f->src == 15 || f->chc > FC_MS || f->ssc == 3)
    return 0;
  f->nch = fl_nch(f->chc);
  f->bps = fl_bps_of(f->ssc, si_bps);
  if (f->bps < 4 || f->bps > FL_MAXBPS) return 0;
  u = utf8_get(b + 4, n - 4, &num);
  if (!u) return 0;
  f->num = num;
  at = 4 + (sz) u;
  if (f->bsc == 6 || f->bsc == 7) {
    sz m = f->bsc == 6 ? 1 : 2;
    if (at + m > n) return 0;
    f->bs = (m == 1 ? b[at] : rd16be(b + at)) + 1u;
    at += m;
  } else f->bs = fl_bs_of(f->bsc);
  if (f->bs > FL_MAXBS) return 0;
  f->srx = 0;
  if (f->src >= 12) {
    sz m = f->src == 12 ? 1 : 2;
    if (at + m > n) return 0;
    f->srx = m == 1 ? b[at] : rd16be(b + at);
    at += m;
  }
  if (at >= n) return 0;
  f->crc8 = b[at];
  f->bad8 = fl_crc8(b, at) != f->crc8;
  at++;
  if (strict && f->bad8) return 0;
  r.b = b;  r.n = n;  r.pos = at * 8;  r.bad = 0;
  for (c = 0; c < f->nch; c++)
    if (!sub_parse(&r, f->sub + c, fl_sub_bps(f, c), f->bs, k->sig[c],
                   k->res[c], k->rice[c], k->esc[c]))
      break;
  if (used) *used = r.pos >> 3;
  if (c < f->nch) return 0;
  if (r.pos & 7) {
    int pad = 8 - (int) (r.pos & 7);
    if (br_get(&r, pad)) return 0;
  }
  at = r.pos >> 3;
  if (r.bad || at + 2 > n) return 0;
  f->crc16 = (u16) rd16be(b + at);
  f->bad16 = fl_crc16(0, b, at) != f->crc16;
  f->len = at + 2;
  return strict && f->bad16 ? 0 : f->len;
}

sz fl_parse(fl_blk * k, const u8 * b, sz n, int si_bps) {
  return parse(k, b, n, si_bps, NULL, 0);
}

sz fl_scan(fl_blk * k, const u8 * b, sz n, int si_bps, sz * used,
           int strict) {
  return parse(k, b, n, si_bps, used, strict);
}

int fl_modelable(fl_blk * k) {
  const fl_frame * f = &k->f;
  i32 lo = -(i32) (1u << (f->bps - 1)), hi = (i32) (1u << (f->bps - 1)) - 1;
  int c;
  u32 i;
  fl_stereo(k, 0);
  for (c = 0; c < f->nch; c++) {
    const i32 * x = k->x[c];
    Fi(f->bs, if (x[i] < lo || x[i] > hi) return 0);
  }
  return 1;
}

void fl_stereo(fl_blk * k, int fwd) {
  const fl_frame * f = &k->f;
  i32 * a = k->sig[0], * b = k->sig[1], * l = k->x[0], * r = k->x[1];
  u32 i, bs = f->bs;
  int c;
  if (f->chc < 8) {
    for (c = 0; c < f->nch; c++)
      memcpy(fwd ? k->sig[c] : k->x[c], fwd ? k->x[c] : k->sig[c],
             bs * sizeof (i32));
    return;
  }
  if (!fwd) switch (f->chc) {
  case FC_LS: Fi(bs, l[i] = a[i];  r[i] = (i32) ((i64) a[i] - b[i]));  break;
  case FC_RS: Fi(bs, r[i] = b[i];  l[i] = (i32) ((i64) a[i] + b[i]));  break;
  default:
    Fi(bs, i64 m = (i64) a[i] * 2 | (b[i] & 1);
           l[i] = (i32) ((m + b[i]) >> 1);  r[i] = (i32) ((m - b[i]) >> 1));
  } else switch (f->chc) {
  case FC_LS: Fi(bs, a[i] = l[i];  b[i] = l[i] - r[i]);  break;
  case FC_RS: Fi(bs, a[i] = l[i] - r[i];  b[i] = r[i]);  break;
  default: Fi(bs, a[i] = (i32) (((i64) l[i] + r[i]) >> 1);  b[i] = l[i] - r[i]);
  }
}

int fl_residual(const fl_sub * s, const i32 * sig, u32 bs, i32 * res) {
  u32 i, o = s->order;
  int w = s->wasted;
  if (s->type < FT_FIXED) return 1;
  if (!w) {
    for (i = o; i < bs; i++) {
      i64 e = sig[i] - (s->type == FT_LPC
                          ? lpc_pred(sig + i, s->coef, (int) o, s->shift)
                          : fixed_pred(sig + i, (int) o));
      if (e < -(i64) INT32_MAX || e > INT32_MAX) return 0;
      res[i] = (i32) e;
    }
    return 1;
  }
  { i32 v[FL_MAXORD + 1];
    u32 j;
    for (i = o; i < bs; i++) {
      i64 e;
      Fj(o, v[o - 1 - j] = sig[i - 1 - j] >> w);
      v[o] = sig[i] >> w;
      e = v[o] - (s->type == FT_LPC
                    ? lpc_pred(v + o, s->coef, (int) o, s->shift)
                    : fixed_pred(v + o, (int) o));
      if (e < -(i64) INT32_MAX || e > INT32_MAX) return 0;
      res[i] = (i32) e;
    } }
  return 1;
}

typedef struct { fl_blk * k;  sz len;  uint64_t acc;  int nb; } bw;

static INLINE void bw_byte(bw * w, u8 v) {
  if (UNLIKELY(w->len == w->k->cap)) {
    FATAL_UNLESS(w->k->cap < FL_MAXFRAME, "FLAC frame exceeds %lu bytes",
                 (unsigned long) FL_MAXFRAME);
    w->k->cap *= 2;  w->k->out = xrealloc(w->k->out, w->k->cap);
  }
  w->k->out[w->len++] = v;
}

static INLINE void bw_put(bw * w, u32 v, int k) {
  if (!k) return;
  w->acc = w->acc << k | (v & (0xFFFFFFFFu >> (32 - k)));
  w->nb += k;
  while (w->nb >= 8) { w->nb -= 8;  bw_byte(w, (u8) (w->acc >> w->nb)); }
}

static INLINE void bw_zeros(bw * w, u32 q) {
  while (q >= 32) { bw_put(w, 0, 32);  q -= 32; }
  bw_put(w, 0, (int) q);
}

static void sub_write(bw * w, const fl_sub * s, u32 bs, const i32 * sig,
                      const i32 * res, const u8 * rice, const u8 * esc) {
  u32 i, o = s->order;
  int sb = s->bps, ws = s->wasted, p, np;
  bw_put(w, 0, 1);
  bw_put(w, s->type == FT_CONST ? 0 : s->type == FT_VERB ? 1
          : s->type == FT_FIXED ? 8 + o : 31 + o, 6);
  bw_put(w, ws > 0, 1);
  if (ws) { bw_zeros(w, (u32) ws - 1);  bw_put(w, 1, 1); }
  if (s->type == FT_CONST) { bw_put(w, (u32) s->cval, sb);  return; }
  if (s->type == FT_VERB) {
    Fi(bs, bw_put(w, (u32) (sig[i] >> ws), sb));
    return;
  }
  Fi(o, bw_put(w, (u32) (sig[i] >> ws), sb));
  if (s->type == FT_LPC) {
    bw_put(w, s->prec - 1u, 4);
    bw_put(w, (u32) s->shift, 5);
    Fi(o, bw_put(w, (u32) s->coef[i], s->prec));
  }
  bw_put(w, s->method, 2);
  bw_put(w, s->porder, 4);
  np = 1 << s->porder;
  for (p = 0, i = o; p < np; p++) {
    int kb = s->method ? 5 : 4, k = rice[p];
    u32 n = (bs >> s->porder) - (p ? 0 : o);
    bw_put(w, (u32) k, kb);
    if (k == (1 << kb) - 1) {
      int e = esc[p];
      bw_put(w, (u32) e, 5);
      while (n--) bw_put(w, (u32) res[i++], e);
    } else while (n--) {
      i32 e = res[i++];
      u32 u = (u32) e << 1 ^ (u32) (e >> 31);
      bw_zeros(w, u >> k);
      bw_put(w, 1, 1);
      bw_put(w, u, k);
    }
  }
}

sz fl_write(fl_blk * k) {
  fl_frame * f = &k->f;
  bw w;
  u8 h[16];
  sz n = 4;
  int c;
  w.k = k;  w.len = 0;  w.acc = 0;  w.nb = 0;
  h[0] = 0xFF;  h[1] = (u8) (0xF8 | f->strat);
  h[2] = (u8) (f->bsc << 4 | f->src);
  h[3] = (u8) (f->chc << 4 | f->ssc << 1);
  n += (sz) utf8_put(h + n, f->num);
  if (f->bsc == 6) h[n++] = (u8) (f->bs - 1);
  else if (f->bsc == 7) { wr16be(h + n, f->bs - 1);  n += 2; }
  if (f->src == 12) h[n++] = (u8) f->srx;
  else if (f->src > 12) { wr16be(h + n, f->srx);  n += 2; }
  if (!f->bad8) f->crc8 = fl_crc8(h, n);
  h[n++] = f->crc8;
  { sz i;  Fi(n, bw_byte(&w, h[i])); }
  for (c = 0; c < f->nch; c++)
    sub_write(&w, f->sub + c, f->bs, k->sig[c], k->res[c], k->rice[c],
              k->esc[c]);
  if (w.nb) bw_put(&w, 0, 8 - w.nb);
  if (!f->bad16) f->crc16 = fl_crc16(0, k->out, w.len);
  bw_byte(&w, (u8) (f->crc16 >> 8));
  bw_byte(&w, (u8) f->crc16);
  f->len = w.len;
  return w.len;
}

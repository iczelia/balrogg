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

/*  Part of ogg.c.  Finding an Ogg stream that does not start the file: the
    first page is looked for after an ID3v2 tag, or in the first DX_SPAN
    bytes, and the beginning-of-stream pages that follow it are searched for
    a Vorbis or Opus header.  */

#define DX_SPAN   65536
#define DX_PAGE   (OGG_HDRMIN + OGG_MAXSEG + OGG_MAXSEG * OGG_MAXSEG)

static int dx_head(const ogg_page * p, const u8 * body) {
  if (!(p->type & 2) || p->type & 1 || !p->np) return 0;
  if (p->plen[0] >= 7 && !memcmp(body, "\001vorbis", 7)) return OGG_VORBIS;
  if (p->plen[0] >= 8 && !memcmp(body, "OpusHead", 8)) return OGG_OPUS;
  return 0;
}

static sz id3_end(blr_file * f) {
  u8 h[10];
  sz n;
  if (f->len < sizeof h) return 0;
  bf_read(f, 0, h, sizeof h);
  if (memcmp(h, "ID3", 3) || h[3] == 0xFF || h[4] == 0xFF ||
      (h[6] | h[7] | h[8] | h[9]) & 0x80) return 0;
  n = (sz) h[6] << 21 | (sz) h[7] << 14 | (sz) h[8] << 7 | h[9];
  n += sizeof h + (h[5] & 0x10 ? sizeof h : 0);
  return MIN(n, f->len);
}

int ogg_probe(blr_file * f, sz * head) {
  u8 * image = xmalloc(DX_PAGE), * blk = xmalloc(GAP_BLK + 3);
  sz x = id3_end(f), lim;
  int k = 0;
  ogg_page p;
  lim = x < f->len - MIN(f->len, DX_SPAN) ? x + DX_SPAN : f->len;
  if (!valid_at(f, x, &p, image)) x = resync(f, x, lim, &p, image, blk);
  while (x < f->len) {
    sz n = valid_at(f, x, &p, image);
    if (!n) {
      lim = x < f->len - MIN(f->len, DX_SPAN) ? x + DX_SPAN : f->len;
      x = resync(f, x, lim, &p, image, blk);  continue;
    }
    if (!(p.type & 2)) break;
    k = dx_head(&p, image + OGG_HDRMIN + p.nseg);
    if (k) { *head = x + OGG_HDRMIN + (sz) p.nseg;  break; }
    x += n;
  }
  xfree(image);  xfree(blk);
  return k;
}

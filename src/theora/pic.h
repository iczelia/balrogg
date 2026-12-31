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

#ifndef BLR_TH_PIC_H
#define BLR_TH_PIC_H

#include "theora/th.h"

#define TP_PAD 24
#define TP_ST  16
#define TP_BLK (9 * TP_ST)

typedef struct {
  u8 * mem[3], * p[3][3];
  int st[3], cur, prev, gold;
  sz size;
} th_pic;

void tp_init(th_pic * t, const th_setup * s);
void tp_free(th_pic * t);
void tp_begin(th_pic * t);
void tp_end(th_pic * t, const th_setup * s, const th_frame * f);
void tp_mv(const th_setup * s, const th_frame * f, int pl, int x, int y,
           int * mx, int * my);
void tp_pred(const th_pic * t, const th_setup * s, const th_frame * f, int pl,
             int x, int y, int mode, u8 * out);
void tp_copy(const th_pic * t, int pl, int x, int y);
void tp_put(const th_pic * t, int pl, int x, int y, const u8 * pred, i16 * c,
            int last);

static INLINE u8 * tp_at(const th_pic * t, int which, int pl, int x, int y) {
  return t->p[which][pl] + 8 * (y * t->st[pl] + x);
}

#endif

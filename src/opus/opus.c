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

#include "opus/opus.h"
#include "fmt/arc.h"
#include "fmt/cmt.h"
#include "fmt/ogg.h"
#include "fmt/oggsec.h"
#include "opus/ent.h"
#include "coder/rc.h"
#include "coder/cm.h"
#include "sys/map.h"
#include "sys/prof.h"

#include "opus/parse/opusdec.h"
#include "opus/acm.h"
#include "opus/cwrs.h"

#include <limits.h>

#if defined(HAVE_SSE2) && defined(__SSE2__)
#include <emmintrin.h>
#define OM_SSE2 1
#else
#define OM_SSE2 0
#endif

const char * opus_mode_version(void) { return OPUS_PARSER_VERSION; }

/*  Every mutable variable of this unit lives in one zeroed block per
    operation: each declaration is a segment at a constant offset, and its
    names are macros for the fields.  */
static BLR_TLS u8 * opus_st;
#define OST_NEXT(o, t) (((o) + sizeof (t) + 15) / 16 * 16)
#define OS_(t, o) ((t *) (void *) (opus_st + (o)))
static void opus_enter(void);

#include "opus/rc.c"
#include "opus/cfg.c"
#include "opus/ctx.c"
#include "opus/pvq.c"
#include "opus/side.c"
#include "opus/energy.c"
#include "opus/site.c"
#include "opus/fast.c"
#include "opus/op.c"
#include "opus/frame.c"
#include "opus/stream.c"
#include "opus/pack.c"

static void orec_init(void * p) {
  blr_orec = p;
  orec_mode = OREC_OFF;  orec_th1 = 1;  orec_sctx = -1;
}

void orec_enter(void) {
  blr_orec = blr_st(BLR_ST_OREC, sizeof (orec_st), orec_init);
}

static void opus_enter(void) {
  blr_op * o = blr_cur_op;
  if (!o->st[BLR_ST_OPUS]) {
    opus_st = o->st[BLR_ST_OPUS] = xcalloc(1, OST_NEXT(OSTO_132, ost_132));
#ifdef BLR_PROFILE
    om_comp = P_OOTHER;
#endif
    KP = KP1;
    th_sc = 1024;
    th_inc = 24;
    scb = SCB;
    c0_qib = -1;
    c0_fineb = -1;
    c0_finen = -1;
    bl_lr = BL_LR;
    sc_lr = SC_LR;
    th_band = -1;
    th_frame = -1;
    fr_frame = -1;
    en_frame = -1;
    dn_frame = -1;
    zs_frame = -1;
  }
  opus_st = o->st[BLR_ST_OPUS];
  orec_enter();
}

void opus_tables_init(void) { celt_tables_init(); }

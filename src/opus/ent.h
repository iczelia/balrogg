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

#ifndef BLR_OPUSENT_H
#define BLR_OPUSENT_H

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif
#include "opus/parse/opus_types.h"

#define OREC_OFF      0
#define OREC_ANALYZE  1
#define OREC_SYNTH    2

enum {
  OREC_S_NONE = 0,
  OREC_S_SILK_VAD = 1,
  OREC_S_SILK_LBRR_FLAG = 2,
  OREC_S_SILK_LBRR_SYM = 3,
  OREC_S_SILK_STEREO_PRED = 4,
  OREC_S_SILK_STEREO_IX0 = 5,
  OREC_S_SILK_STEREO_IX1 = 6,
  OREC_S_SILK_MID_ONLY = 7,
  OREC_S_SILK_TYPE_VAD = 8,
  OREC_S_SILK_TYPE_NOVAD = 9,
  OREC_S_SILK_GAIN_DELTA0 = 10,
  OREC_S_SILK_GAIN_MSB = 11,
  OREC_S_SILK_GAIN_LSB = 12,
  OREC_S_SILK_GAIN_DELTA = 13,
  OREC_S_SILK_NLSF_CB1 = 14,
  OREC_S_SILK_NLSF_RES = 15,
  OREC_S_SILK_NLSF_EXT_LO = 16,
  OREC_S_SILK_NLSF_EXT_HI = 17,
  OREC_S_SILK_NLSF_INTERP = 18,
  OREC_S_SILK_LAG_DELTA = 19,
  OREC_S_SILK_LAG_ABS = 20,
  OREC_S_SILK_LAG_LOW = 21,
  OREC_S_SILK_CONTOUR = 22,
  OREC_S_SILK_PER_INDEX = 23,
  OREC_S_SILK_LTP_GAIN = 24,
  OREC_S_SILK_LTP_SCALE = 25,
  OREC_S_SILK_SEED = 26,
  OREC_S_SILK_RATE_LEVEL = 27,
  OREC_S_SILK_PULSES = 28,
  OREC_S_SILK_PULSES_MORE = 29,
  OREC_S_SILK_LSB = 30,
  OREC_S_SILK_SHELL = 31,
  OREC_S_SILK_SIGN = 32,
  OREC_S_CELT_SILENCE = 40,
  OREC_S_CELT_PF_FLAG = 41,
  OREC_S_CELT_PF_OCTAVE = 42,
  OREC_S_CELT_PF_PITCH = 43,
  OREC_S_CELT_PF_GAIN = 44,
  OREC_S_CELT_PF_TAPSET = 45,
  OREC_S_CELT_TRANSIENT = 46,
  OREC_S_CELT_INTRA = 47,
  OREC_S_CELT_COARSE = 48,
  OREC_S_CELT_COARSE_SMALL = 49,
  OREC_S_CELT_COARSE_BIT = 50,
  OREC_S_CELT_TF = 51,
  OREC_S_CELT_TF_SELECT = 52,
  OREC_S_CELT_SPREAD = 53,
  OREC_S_CELT_DYNALLOC = 54,
  OREC_S_CELT_TRIM = 55,
  OREC_S_CELT_SKIP = 56,
  OREC_S_CELT_INTENSITY = 57,
  OREC_S_CELT_DUAL = 58,
  OREC_S_CELT_FINE = 59,
  OREC_S_CELT_THETA = 60,
  OREC_S_CELT_INV = 61,
  OREC_S_CELT_SIGN1 = 62,
  OREC_S_CELT_SIDE_SIGN = 63,
  OREC_S_CELT_PVQ = 64,
  OREC_S_CELT_ANTICOLLAPSE = 65,
  OREC_S_CELT_FINALISE = 66,
  OREC_S_OPUS_REDUNDANCY = 70,
  OREC_S_OPUS_CELT_TO_SILK = 71,
  OREC_S_OPUS_RED_BYTES = 72,
  OREC_S_COUNT = 73,
};

enum {
  OP_ICDF = 0,
  OP_ICDF16,
  OP_LOGP,
  OP_BITS,
  OP_UINT,
  OP_LAPLACE,
  OP_THETA,
  OP_NKINDS
};

typedef opus_uint64 okey;

typedef struct {
  int kind;
  int site;
  const void * pdf;
  opus_uint32 ftb;
  opus_uint32 nsym;
  opus_uint32 aux;
  opus_int32 v;
} oprec;

#if defined(BLR_THREADS) && defined(__GNUC__)
#define OREC_TLS __thread
#elif defined(BLR_THREADS) && defined(_MSC_VER)
#define OREC_TLS __declspec(thread)
#else
#define OREC_TLS
#endif

typedef struct {
  int orec_mode, orec_log, orec_lost;
  int orec_band, orec_ch, orec_LM, orec_intra, orec_band1, orec_bLM;
  int orec_pvqN, orec_pvqK, orec_ftb, orec_pvqoff, orec_pvqrole;
  int orec_frame, orec_cframe, orec_spread, orec_trans, orec_thst, orec_th1;
  int orec_fstart, orec_flen, orec_C, orec_trim, orec_bstart, orec_bend;
  int orec_pdep, orec_pB, orec_pb, orec_tfc;
  int orec_fq[32], orec_fpri[32];
  int orec_sfr, orec_spos, orec_sinfo, orec_sctx, orec_defer, orec_paylen;
  opus_uint32 orec_tell, orec_stor;
  void * oe;
} orec_st;

extern OREC_TLS orec_st * blr_orec;
void orec_enter(void);
void celt_tables_init(void);

#ifndef BLR_COMMON_H
void * xmalloc(size_t n);
void * xcalloc(size_t n, size_t size);
void * xrealloc(void * p, size_t n);
void xfree(void * p);
#endif

#define orec_mode (blr_orec->orec_mode)
#define orec_log (blr_orec->orec_log)
#define orec_lost (blr_orec->orec_lost)
#define orec_band (blr_orec->orec_band)
#define orec_ch (blr_orec->orec_ch)
#define orec_LM (blr_orec->orec_LM)
#define orec_intra (blr_orec->orec_intra)
#define orec_band1 (blr_orec->orec_band1)
#define orec_bLM (blr_orec->orec_bLM)
#define orec_pvqN (blr_orec->orec_pvqN)
#define orec_pvqK (blr_orec->orec_pvqK)
#define orec_ftb (blr_orec->orec_ftb)
#define orec_pvqoff (blr_orec->orec_pvqoff)
#define orec_pvqrole (blr_orec->orec_pvqrole)
#define orec_frame (blr_orec->orec_frame)
#define orec_cframe (blr_orec->orec_cframe)
#define orec_spread (blr_orec->orec_spread)
#define orec_trans (blr_orec->orec_trans)
#define orec_thst (blr_orec->orec_thst)
#define orec_th1 (blr_orec->orec_th1)
#define orec_fstart (blr_orec->orec_fstart)
#define orec_flen (blr_orec->orec_flen)
#define orec_C (blr_orec->orec_C)
#define orec_trim (blr_orec->orec_trim)
#define orec_bstart (blr_orec->orec_bstart)
#define orec_bend (blr_orec->orec_bend)
#define orec_pdep (blr_orec->orec_pdep)
#define orec_pB (blr_orec->orec_pB)
#define orec_pb (blr_orec->orec_pb)
#define orec_tfc (blr_orec->orec_tfc)
#define orec_fq (blr_orec->orec_fq)
#define orec_fpri (blr_orec->orec_fpri)

#define orec_sfr (blr_orec->orec_sfr)
#define orec_spos (blr_orec->orec_spos)
#define orec_sinfo (blr_orec->orec_sinfo)
#define orec_sctx (blr_orec->orec_sctx)
#define orec_defer (blr_orec->orec_defer)
#define orec_paylen (blr_orec->orec_paylen)
#define orec_tell (blr_orec->orec_tell)
#define orec_stor (blr_orec->orec_stor)
#define OREC_SC_PREV 128
#define OREC_SC_PRED 256
#define OREC_SF_LBRR 1
#define OREC_SF_CH   2
#define OREC_SF_IX(f) ((f) >> 2 & 3)
#define OREC_SF_COND 16
#define OREC_SF_HEAD 32
#define OREC_SI_FS(i)   ((i) & 31)
#define OREC_SI_NSUB(i) ((i) >> 5 & 7)
#define OREC_SI_NFR(i)  ((i) >> 8 & 3)
#define OREC_SI_NCH(i)  ((i) >> 10 & 3)
#define OREC_SI_HYB 0x1000

opus_int32 om_icdf(oprec * op);
opus_int32 om_logp(oprec * op);
opus_int32 om_uint(oprec * op);
opus_int32 om_bits(oprec * op);
opus_int32 om_laplace(oprec * op);
opus_int32 om_angle(oprec * op);

struct ec_ctx;
int orec_laplace_decode(struct ec_ctx * ec, unsigned fs, int decay);
int orec_dec_theta(struct ec_ctx * ec, int qn, int stereo, int N, int B0);

int om_shell(int t, int p, int v);
void om_sk_wake(void);
int om_sk_on(void);
int om_sk(const unsigned char * icdf, int site, int ws, const opus_int32 * cx,
          int nc, const opus_int32 * nu, int nn, int v);
int ec_dec_sk(struct ec_ctx * ec, const unsigned char * icdf, int site, int ws,
              const opus_int32 * cx, int nc, const opus_int32 * nu, int nn);
int om_sign(int at, int sum, int hist, int mag, int bit);
short * om_sk_open(int ch, int lag, int type);
void om_sk_close(int n);
int ec_dec_shell(struct ec_ctx * ec, const unsigned char * icdf, int t, int p);
int ec_dec_sign(struct ec_ctx * ec, const unsigned char * icdf, int at,
                int sum, int hist, int mag);
int om_paylen(int hybrid, int cls, int need, int end, int len);
int orec_end(const struct ec_ctx * ec);
void om_frame(unsigned char * buf, const unsigned char * mir, opus_uint32 n);

void oe_begin(void);
void oe_end(void);

void oe_reset(void);

#endif

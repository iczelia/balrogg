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
#include <string.h>
#include "silk.h"

#define QUANTMAX 12
#define SUMMAX   4095
#define NLSF_NONE 0x10000
#define RUNMAX   7
#define NOLAG    20
#define NOLTP    80

#define SK(tab, site, ws, ...) \
    sk_sym(d, tab, site, ws, (const opus_int32[]) { __VA_ARGS__ }, \
           (int) (sizeof((opus_int32[]) { __VA_ARGS__ }) / sizeof(opus_int32)), NULL, 0)

static int sk_sym(ec_dec *d, const opus_uint8 *tab, int site, int ws, const opus_int32 *cx, int nc,
                  const opus_int32 *nu, int nn) {
    return ec_dec_sk(d, tab, site, ws, cx, nc, nu, nn);
}

static int sk_lg(opus_uint32 x) {
    int e = EC_ILOG(x) - 1;
    return e * 256 + (int) ((x << 8 >> e) & 255);
}

static int sk_grow(int k) {
    static const opus_int16 P[14] = {
        256, 300, 351, 410, 480, 562, 657, 769, 900, 1053, 1232, 1442, 1687, 1974
    };
    static const opus_int16 N[14] = {
        256, 219, 187, 160, 137, 117, 100, 85, 73, 62, 53, 45, 39, 33
    };
    k = silk_LIMIT(k, -13, 13);
    return k < 0 ? N[-k] : P[k];
}

static const silk_frame_ref *sk_past(const silk_decoder_state *s) {
    static const silk_frame_ref none;
    return s->last && s->last->valid ? s->last : &none;
}

static void sk_nlsf(silk_decoder_state *s, ec_dec *d, int ok) {
    const silk_NLSF_CB_struct *cb = s->psNLSF_CB;
    const silk_frame_ref *p = sk_past(s);
    opus_int16 ix[MAX_LPC_ORDER], a[MAX_LPC_ORDER], b[MAX_LPC_ORDER];
    opus_uint8 pq[MAX_LPC_ORDER];
    int i, c = s->indices.NLSFIndices[0], t = s->indices.signalType;
    int wide = cb->order == MAX_LPC_ORDER;
    int e = 0, r1 = 9, r2 = 9, two = ok && s->hist.two;
    silk_NLSF_unpack(ix, pq, cb, c);
    if (ok) silk_NLSF_predict(cb, c, p->NLSF_Q15, a);
    if (two) silk_NLSF_predict(cb, c, s->hist.nlsf, b);
    for (i = 0; i < cb->order; i++) {
        int z = ok ? silk_LIMIT(a[i], -5120, 5120) : 0, y = two ? silk_LIMIT(b[i], -5120, 5120) : z;
        int qz = ok ? ((z + 256) >> 9) + 10 : 31, q1 = ok ? ((z + 512) >> 10) + 5 : 11;
        int qe = ((silk_LIMIT(e, -2048, 2048) + 256) >> 9) + 4, ti = ix[i] / 9 * 2 + wide, v, w;
        opus_int32 cx[8], nu[3];
        cx[0] = ti * 32 + qz;  cx[1] = (i * 32 + c) * 4 + t;
        cx[2] = (ti * 16 + q1) * 16 + r1;  cx[3] = (ti * 32 + qz) * 16 + qe;
        cx[4] = (i * 32 + qz) * 4 + t;  cx[5] = (ti * 16 + r1) * 16 + r2;
        cx[6] = (ti * 16 + q1) * 16 + silk_LIMIT(p->indices.NLSFIndices[i + 1], -4, 4) + 4;
        cx[7] = (i * 32 + c) * 16 + q1;
        nu[0] = ok ? (z >> 2) + 1024 : NLSF_NONE;  nu[1] = (y - z) >> 2;  nu[2] = e >> 2;
        orec_spos = i;
        v = sk_sym(d, &cb->ec_iCDF[ix[i]], OREC_S_SILK_NLSF_RES, i, cx, 8, nu, 3);
        if (v == 0) v -= SK(silk_NLSF_EXT_iCDF, OREC_S_SILK_NLSF_EXT_LO, 0, i);
        else if (v == 2 * NLSF_QUANT_MAX_AMPLITUDE)
            v += SK(silk_NLSF_EXT_iCDF, OREC_S_SILK_NLSF_EXT_HI, 0, i);
        w = v - NLSF_QUANT_MAX_AMPLITUDE;
        s->indices.NLSFIndices[i + 1] = (opus_int8) w;
        e = silk_LIMIT(w * 1024 - z, -3072, 3072);
        r2 = r1;  r1 = silk_LIMIT(w, -4, 4) + 4;
    }
    orec_spos = 0;
}

static void sk_voiced(silk_decoder_state *s, ec_dec *d, int cond, int ty, const int *g, int was) {
    SideInfoIndices *x = &s->indices;
    const silk_frame_ref *p = sk_past(s);
    const SideInfoIndices *o = &p->indices;
    int fs = s->fs_kHz, h = fs >> 1, pl = was ? o->lagIndex : -1, nb = s->nb_subfr;
    int k, dl, q, absolute = 1, lag, l1, l2 = 40, l3 = 40;
    if (cond == CODE_CONDITIONALLY && s->ec_prevSignalType == TYPE_VOICED) {
        k = SK(silk_pitch_delta_iCDF, OREC_S_SILK_LAG_DELTA, 0, 1, o->PERIndex, o->contourIndex);
        if (k > 0) {
            x->lagIndex = (opus_int16) (s->ec_prevLagIndex + k - 9);
            absolute = 0;
        }
    }
    if (absolute) {
        int c = was ? silk_LIMIT(pl / h, 0, 39) : 40, m;
        m = SK(silk_pitch_lag_iCDF, OREC_S_SILK_LAG_ABS, 0, c, was ? pl / 2 + 1 : 0,
               silk_LIMIT(o->lagIndex / h, 0, 39) * 3 + o->signalType,
               c * 32 + o->PERIndex * 4 + (o->LTPIndex[3] >> 3), o->signalType);
        k = was ? silk_LIMIT(pl - m * h, -9, h + 8) + 9 : 40;
        k = SK(s->pitch_lag_low_bits_iCDF, OREC_S_SILK_LAG_LOW, 0, k, k * 40 + o->contourIndex,
               m * 32 + 1, k * 4 + o->PERIndex, k * 64 + g[0] / 2);
        x->lagIndex = (opus_int16) (m * h + k);
    }
    lag = s->ec_prevLagIndex = x->lagIndex;
    dl = was ? silk_LIMIT((lag - pl) / (fs / 8), -8, 8) + 8 : NOLAG;
    q = was ? o->contourIndex : 40;
    x->contourIndex = (opus_int8) SK(s->pitch_contour_iCDF, OREC_S_SILK_CONTOUR, 0, q, lag / h, dl,
                                     dl * 41 + q,
                                     ty * 64 + silk_LIMIT(g[nb - 1] - g[0], -15, 15) + 15);
    q = was ? o->PERIndex * 32 + (o->LTPIndex[nb - 1] >> o->PERIndex) : 200;
    x->PERIndex = (opus_int8) SK(silk_LTP_per_index_iCDF, OREC_S_SILK_PER_INDEX, 0, q / 32, q,
                                 x->contourIndex == 0, dl * 8 + q / 32, q / 32 * 64 + g[0]);
    q = x->PERIndex;
    l1 = was && o->PERIndex == q ? 40 + o->LTPIndex[nb - 1] : NOLTP;
    for (k = 0; k < nb; k++) {
        int a = q * 4 + k, step = silk_LIMIT(g[k] - (k ? g[k - 1] : p->gain), -8, 8) + 8, v;
        orec_spos = k;
        v = SK(silk_LTP_gain_iCDF_ptrs[q], OREC_S_SILK_LTP_GAIN, a, a, l1 * 4 + q,
               (l1 * 64 + l2) * 4 + q, a * 64 + x->contourIndex, lag / h * 4 + q, a * 32 + step,
               ((l1 * 64 + l2) * 64 + l3) * 4 + q,
               (a * 64 + o->LTPIndex[k]) * 4 + (was ? o->PERIndex : 3));
        x->LTPIndex[k] = (opus_int8) v;
        l3 = l2;  l2 = k ? l1 : 40;  l1 = v;
    }
    orec_spos = 0;
    x->LTP_scaleIndex = cond == CODE_INDEPENDENTLY
        ? (opus_int8) SK(silk_LTPscale_iCDF, OREC_S_SILK_LTP_SCALE, 0, o->LTP_scaleIndex) : 0;
}

void silk_model_indices(silk_decoder_state *s, ec_dec *d, opus_int frame, opus_int cond) {
    SideInfoIndices *x = &s->indices;
    const silk_frame_ref *p = sk_past(s);
    const SideInfoIndices *o = &p->indices;
    const silk_NLSF_CB_struct *cb = s->psNLSF_CB;
    int ok, was, k, t, ty, v, *g = s->hist.g, nb = s->nb_subfr, pt, dist = 0, run = s->hist.run;
    ok = p->valid && p->order == s->LPC_order;
    pt = o->signalType * 2 + o->quantOffsetType;
    was = p->valid && o->signalType == TYPE_VOICED;

    k = silk_min(s->hist.mean >> 4, 15);
    if (s->VAD_flags[frame])
        ty = SK(silk_type_offset_VAD_iCDF, OREC_S_SILK_TYPE_VAD, 0, pt,
                pt * 64 + p->gain, pt * 8 + run, pt * 16 + k) + 2;
    else
        ty = SK(silk_type_offset_no_VAD_iCDF, OREC_S_SILK_TYPE_NOVAD, 0, pt,
                pt * 64 + p->gain, pt * 8 + run, pt * 16 + k);
    x->signalType = (opus_int8) silk_RSHIFT(ty, 1);
    x->quantOffsetType = (opus_int8) (ty & 1);
    t = x->signalType;

    if (cond == CODE_CONDITIONALLY)
        v = SK(silk_delta_gain_iCDF, OREC_S_SILK_GAIN_DELTA0, 0, ty, pt, p->gain,
               t * 64 + o->signalType);
    else {
        int pg = o->GainsIndices[MAX_NB_SUBFR - 1], a = t * 64 + p->gain, c;
        v = 8 * SK(silk_gain_iCDF[t], OREC_S_SILK_GAIN_MSB, t, a, t * 8 + (p->gain >> 3),
                   (ty * 16 + p->rate) * 64 + p->gain / 2, a * 4 + o->signalType, a * 64 + pg);
        c = silk_LIMIT(p->gain - v, -5, 12) + 5;
        a = c * 8 + ty;
        v += SK(silk_uniform8_iCDF, OREC_S_SILK_GAIN_LSB, 0, c, a,
                (c * 64 + p->gain) * 4 + t, a * 64 + pg, a * 16 + p->rate);
    }
    x->GainsIndices[0] = (opus_int8) v;
    g[0] = silk_gain_step(p->valid ? p->gain : 10, v, cond != CODE_CONDITIONALLY);
    for (k = 1; k < nb; k++) {
        int d0 = g[0] - p->gain, d2 = k > 2 ? x->GainsIndices[k - 2] : 4 * k;
        int d1 = k > 1 || cond == CODE_CONDITIONALLY ? x->GainsIndices[k - 1]
                                                     : 20 + silk_LIMIT(d0, -12, 12);
        int u = g[k - 1] - (k > 1 ? g[k - 2] : p->gain), w = k > 2 ? g[k - 2] - g[k - 3] : 0;
        orec_spos = k;
        v = SK(silk_delta_gain_iCDF, OREC_S_SILK_GAIN_DELTA, k, ty * 4 + k, (k * 64 + d1) * 8 + ty,
               (d1 * 64 + d2) * 4 + (k > 1), g[k - 1] * 8 + ty,
               (k * 8 + ty) * 32 + silk_LIMIT(d0, -8, 8) + 8,
               (o->GainsIndices[k] * 4 + k) * 8 + ty, ((u + 64) * 128 + w + 64) * 4 + t);
        x->GainsIndices[k] = (opus_int8) v;
        g[k] = silk_gain_step(g[k - 1], v, 0);
    }
    if (nb < MAX_NB_SUBFR) x->GainsIndices[MAX_NB_SUBFR - 1] = x->GainsIndices[nb - 1];
    orec_spos = 0;

    k = ok ? silk_NLSF_nearest(cb, p->NLSF_Q15) : 32;
    v = o->NLSFIndices[0];
    x->NLSFIndices[0] = (opus_int8)
        SK(&cb->CB1_iCDF[(t >> 1) * cb->nVectors], OREC_S_SILK_NLSF_CB1, t >> 1, k * 4 + t,
           (k * 4 + t) * 40 + v, v * 8 + ty, (k * 8 + ty) * 4 + o->signalType, t * 64 + g[0]);
    sk_nlsf(s, d, ok);

    if (nb == MAX_NB_SUBFR) {
        opus_int16 q15[MAX_LPC_ORDER];
        silk_NLSF_approx(cb, x->NLSFIndices, q15);
        for (k = 0; ok && k < cb->order; k++) dist += silk_abs(q15[k] - p->NLSF_Q15[k]);
        k = sk_lg(80 * cb->order + dist) - sk_lg(80 * cb->order);
        k = ok ? silk_min((2 * k) >> 8, 9) : 10;
        v = o->NLSFInterpCoef_Q2;
        x->NLSFInterpCoef_Q2 = (opus_int8)
            SK(silk_NLSF_interpolation_factor_iCDF, OREC_S_SILK_NLSF_INTERP, 0, ty * 16 + k,
               v * 8 + ty, (k * 8 + v) * 8 + o->signalType * 2 + t,
               k * 32 + silk_LIMIT(g[0] - p->gain, -7, 8) + 7,
               k * 64 + silk_LIMIT(g[3] - g[0], -15, 15) + 15);
    } else x->NLSFInterpCoef_Q2 = 4;

    if (t == TYPE_VOICED) sk_voiced(s, d, cond, ty, g, was);
    s->ec_prevSignalType = t;

    k = s->hist.count & 3;
    v = o->Seed;
    x->Seed = (opus_int8) SK(silk_uniform4_iCDF, OREC_S_SILK_SEED, 0, k, v, v * 8 + ty,
                             k * 8 + ty, k * 4 + v, k * 64 + g[0]);
    s->hist.count++;
    s->hist.run = p->valid && o->signalType == t ? silk_min(run + 1, RUNMAX) : 0;
    s->hist.two = ok;
    if (ok) memcpy(s->hist.nlsf, p->NLSF_Q15, sizeof(s->hist.nlsf));
}

static int sk_level(int v) {
    return silk_min((2 * (sk_lg(v + 16) - 1024) + 128) >> 8, QUANTMAX);
}

int silk_model_rate(silk_decoder_state *s, ec_dec *d) {
    const silk_frame_ref *p = sk_past(s);
    const SideInfoIndices *x = &s->indices, *o = &p->indices;
    const silk_hist *h = &s->hist;
    int ty = x->signalType * 2 + x->quantOffsetType, r = p->valid ? p->rate : 9;
    int a = silk_min(h->mean >> 3, 40), b = silk_min(h->slow >> 7, 40);
    int w = silk_LIMIT(h->g[0] - p->gain, -9, 9) / 2 + 5;
    return SK(silk_rate_levels_iCDF[x->signalType >> 1], OREC_S_SILK_RATE_LEVEL,
              x->signalType >> 1, ty, ty * 16 + r, ty * 64 + a, ty * 64 + b,
              (ty * 64 + b / 2) * 16 + w, ty * 64 + h->g[0],
              ty * 6 + o->signalType * 2 + o->quantOffsetType, (ty * 16 + r) * 16 + w);
}

void silk_model_pulses(silk_decoder_state *s, ec_dec *d, int rate, int n, opus_int sum[],
                       opus_int shift[]) {
    const silk_frame_ref *p = sk_past(s);
    const SideInfoIndices *x = &s->indices;
    const opus_uint8 *t = silk_pulses_per_block_iCDF[rate];
    silk_hist *h = &s->hist;
    int ty = x->signalType * 2 + x->quantOffsetType, sub = s->subfr_length;
    int lag = x->signalType != TYPE_VOICED ? 0
              : silk_LIMIT(x->lagIndex + 2 * s->fs_kHz, 16, MAX_FRAME_LENGTH);
    int i, k, total = 0, mean = 0, base, m;
    opus_int32 b[4 + MAX_NB_SHELL_BLOCKS], *v = b + 4;
    for (k = 0; k <= SILK_MAX_PULSES; k++) mean += t[k];
    mean >>= 4;
    base = sk_lg(mean + 16);
    m = silk_min(mean >> 4, 15);
    for (k = 0; k < 4; k++) b[k] = h->blk[k];
    for (i = 0; i < n; i++) {
        int f = silk_min(i * 16 / sub, s->nb_subfr - 1);
        int e = i ? silk_min((i * 16 - 1) / sub, s->nb_subfr - 1) : 0;
        int step = (i ? h->g[e] : p->gain) - h->g[f], r = sk_grow(step);
        int back = 0, qa, ql = 13, q1, q2;
        int s1 = v[i - 1] * r >> 8, s2 = v[i - 2] * r >> 8;
        int s3 = v[i - 3] * r >> 8, s4 = v[i - 4] * r >> 8;
        opus_int32 cx[8], nu[6];
        if (lag) {
            int at = i * 16 - lag, neg = silk_LIMIT(-at, 0, 16);
            const opus_int32 *c = h->acc + MAX_FRAME_LENGTH + at;
            if (neg) back = 16 * (c[neg] - c[0]);
            back = silk_min(back, 16 * SUMMAX);
            for (k = at + neg; k < at + 16; k++) back += v[k >> 4] >> 4;
            ql = sk_level(back);
        }
        qa = sk_level((4 * s1 + 2 * s2 + s3 + s4) >> 3);
        q1 = silk_min((s1 + 8) >> 4, 20);
        q2 = sk_level((s2 + s3) >> 1);
        cx[0] = rate * 16 + qa;  cx[1] = (rate * 16 + qa) * 16 + ql;
        cx[2] = (rate * 32 + q1) * 16 + (i == 0);  cx[3] = (rate * 32 + q1) * 16 + q2;
        cx[4] = rate * 32 + i;  cx[5] = (ty * 16 + qa) * 16 + m;
        cx[6] = (rate * 8 + ty) * 8 + silk_LIMIT(step, -3, 3) + 3;  cx[7] = rate;
        nu[0] = sk_lg(s1 + 16) - base;  nu[1] = sk_lg(s2 + 16) - base;
        nu[2] = sk_lg((s3 + s4) / 2 + 16) - base;  nu[3] = lag ? sk_lg(back + 16) - base : 0;
        nu[4] = i ? (sk_lg(total / i + 16) - base) * silk_min(i, 6) / 6 : 0;  nu[5] = 77;
        orec_spos = i;
        k = sk_sym(d, t, OREC_S_SILK_PULSES, rate, cx, 8, nu, 6);
        shift[i] = 0;
        while (k == SILK_MAX_PULSES + 1) {
            shift[i]++;
            k = SK(silk_pulses_per_block_iCDF[N_RATE_LEVELS - 1] + (shift[i] == 10),
                   OREC_S_SILK_PULSES_MORE, 0, shift[i]);
        }
        sum[i] = k;
        v[i] = 16 * silk_min(k << shift[i], SUMMAX);
        total += v[i];
    }
    for (k = 0; k < 4; k++) h->blk[k] = v[n - 4 + k];
    h->mean = total / n;
    h->slow += (total / n * 16 - h->slow) >> 2;
}

void silk_model_keep(silk_decoder_state *s, const opus_int16 *q) {
    opus_int32 *a = s->hist.acc;
    int i, n = s->frame_length;
    memmove(a, a + n, (MAX_FRAME_LENGTH + 1 - n) * sizeof(*a));
    for (i = MAX_FRAME_LENGTH - n; i < MAX_FRAME_LENGTH; i++) {
        int v = silk_abs(q[i - (MAX_FRAME_LENGTH - n)]);
        a[i + 1] = (opus_int32) ((opus_uint32) a[i] + (opus_uint32) silk_min(v, SUMMAX));
    }
}

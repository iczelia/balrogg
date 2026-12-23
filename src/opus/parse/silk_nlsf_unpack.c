/*
Copyright (c) 2006-2011, Skype Limited. All rights reserved.
Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions
are met:
- Redistributions of source code must retain the above copyright notice,
this list of conditions and the following disclaimer.
- Redistributions in binary form must reproduce the above copyright
notice, this list of conditions and the following disclaimer in the
documentation and/or other materials provided with the distribution.
- Neither the name of Internet Society, IETF or IETF Trust, nor the
names of specific contributors, may be used to endorse or promote
products derived from this software without specific prior written
permission.
THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE
LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
POSSIBILITY OF SUCH DAMAGE.
*/

#include "silk.h"

void silk_NLSF_unpack(
          opus_int16            ec_ix[],
          opus_uint8            pred_Q8[],
    const silk_NLSF_CB_struct   *psNLSF_CB,
    const opus_int              CB1_index
)
{
    opus_int   i;
    opus_uint8 entry;
    const opus_uint8 *ec_sel_ptr;

    ec_sel_ptr = &psNLSF_CB->ec_sel[ CB1_index * psNLSF_CB->order / 2 ];
    for( i = 0; i < psNLSF_CB->order; i += 2 ) {
        entry = *ec_sel_ptr++;
        ec_ix  [ i     ] = silk_SMULBB( silk_RSHIFT( entry, 1 ) & 7, 2 * NLSF_QUANT_MAX_AMPLITUDE + 1 );
        pred_Q8[ i     ] = psNLSF_CB->pred_Q8[ i + ( entry & 1 ) * ( psNLSF_CB->order - 1 ) ];
        ec_ix  [ i + 1 ] = silk_SMULBB( silk_RSHIFT( entry, 5 ) & 7, 2 * NLSF_QUANT_MAX_AMPLITUDE + 1 );
        pred_Q8[ i + 1 ] = psNLSF_CB->pred_Q8[ i + ( silk_RSHIFT( entry, 4 ) & 1 ) * ( psNLSF_CB->order - 1 ) + 1 ];
    }
}

#define NLSF_QUANT_LEVEL_ADJ_Q10 102

/* The NLSFs a set of indices decodes to, before stabilisation. */
void silk_NLSF_approx(
    const silk_NLSF_CB_struct   *psNLSF_CB,
    const opus_int8             *NLSFIndices,
    opus_int16                  *NLSF_Q15
)
{
    opus_int   i, o = psNLSF_CB->order, cb = NLSFIndices[ 0 ];
    opus_int16 ec_ix[ MAX_LPC_ORDER ];
    opus_uint8 pred_Q8[ MAX_LPC_ORDER ];
    opus_int32 out_Q10 = 0, res_Q10[ MAX_LPC_ORDER ], t;
    silk_NLSF_unpack( ec_ix, pred_Q8, psNLSF_CB, cb );
    for( i = o - 1; i >= 0; i-- ) {
        opus_int32 pred_Q10 = silk_RSHIFT( silk_SMULBB( out_Q10, (opus_int16)pred_Q8[ i ] ), 8 );
        out_Q10 = silk_LSHIFT( NLSFIndices[ i + 1 ], 10 );
        if( out_Q10 > 0 ) out_Q10 -= NLSF_QUANT_LEVEL_ADJ_Q10;
        else if( out_Q10 < 0 ) out_Q10 += NLSF_QUANT_LEVEL_ADJ_Q10;
        out_Q10 = pred_Q10 + (opus_int32)( ( (opus_int64)out_Q10 * psNLSF_CB->quantStepSize_Q16 ) >> 16 );
        res_Q10[ i ] = out_Q10;
    }
    for( i = 0; i < o; i++ ) {
        t = silk_DIV32_16( silk_LSHIFT( res_Q10[ i ], 14 ), psNLSF_CB->CB1_Wght_Q9[ cb * o + i ] )
          + silk_LSHIFT( (opus_int32)psNLSF_CB->CB1_NLSF_Q8[ cb * o + i ], 7 );
        NLSF_Q15[ i ] = (opus_int16)silk_LIMIT( t, 0, 32767 );
    }
}

/* The residual indices that would bring a stage 1 vector closest to the
   previous frame's NLSFs, quantised the way the encoder does without its
   rate terms. */
void silk_NLSF_predict(
    const silk_NLSF_CB_struct   *psNLSF_CB,
    opus_int                    CB1_index,
    const opus_int16            *NLSF_Q15,
    opus_int8                   *pred
)
{
    opus_int   i, k, o = psNLSF_CB->order;
    opus_int16 ec_ix[ MAX_LPC_ORDER ];
    opus_uint8 pred_Q8[ MAX_LPC_ORDER ];
    opus_int32 out_Q10 = 0, x_Q10, r, q;
    silk_NLSF_unpack( ec_ix, pred_Q8, psNLSF_CB, CB1_index );
    for( i = o - 1; i >= 0; i-- ) {
        opus_int32 pred_Q10 = silk_RSHIFT( silk_SMULBB( out_Q10, (opus_int16)pred_Q8[ i ] ), 8 );
        x_Q10 = silk_RSHIFT( ( NLSF_Q15[ i ] - silk_LSHIFT( (opus_int32)psNLSF_CB->CB1_NLSF_Q8[ CB1_index * o + i ], 7 ) )
                             * (opus_int32)psNLSF_CB->CB1_Wght_Q9[ CB1_index * o + i ], 14 );
        r = silk_LIMIT( x_Q10 - pred_Q10, -16384, 16383 );
        q = ( r * 65536 ) / psNLSF_CB->quantStepSize_Q16;
        k = silk_abs( q ) <= 614 ? 0 : ( silk_abs( q ) + NLSF_QUANT_LEVEL_ADJ_Q10 + 512 ) >> 10;
        k = silk_min( k, NLSF_QUANT_MAX_AMPLITUDE_EXT );
        if( q < 0 ) k = -k;
        pred[ i ] = (opus_int8)k;
        out_Q10 = silk_LSHIFT( k, 10 );
        if( out_Q10 > 0 ) out_Q10 -= NLSF_QUANT_LEVEL_ADJ_Q10;
        else if( out_Q10 < 0 ) out_Q10 += NLSF_QUANT_LEVEL_ADJ_Q10;
        out_Q10 = pred_Q10 + (opus_int32)( ( (opus_int64)out_Q10 * psNLSF_CB->quantStepSize_Q16 ) >> 16 );
    }
}

/* The stage 1 vector nearest to the previous frame's NLSFs. */
opus_int silk_NLSF_nearest(
    const silk_NLSF_CB_struct   *psNLSF_CB,
    const opus_int16            *NLSF_Q15
)
{
    opus_int   i, j, o = psNLSF_CB->order, best = 0;
    opus_int64 d, bd = -1;
    for( j = 0; j < psNLSF_CB->nVectors; j++ ) {
        d = 0;
        for( i = 0; i < o && ( bd < 0 || d < bd ); i++ ) {
            opus_int32 e = NLSF_Q15[ i ] - silk_LSHIFT( (opus_int32)psNLSF_CB->CB1_NLSF_Q8[ j * o + i ], 7 );
            d += ( (opus_int64)e * e * psNLSF_CB->CB1_Wght_Q9[ j * o + i ] ) >> 9;
        }
        if( bd < 0 || d < bd ) { bd = d;  best = j; }
    }
    return best;
}

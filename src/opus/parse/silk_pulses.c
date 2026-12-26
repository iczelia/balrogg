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

static int silk_ref_mass(const opus_int16 *ref, int n) {
    int i, s = 0;
    for (i = 0; i < n; i++) s += silk_abs(ref[i]);
    return s;
}

void silk_decode_pulses(
    silk_decoder_state          *psDec,
    ec_dec                      *psRangeDec,
    opus_int16                  pulses[]
)
{
    opus_int   i, j, k, iter, abs_q, nLS, RateLevelIndex;
    opus_int   sum_pulses[ MAX_NB_SHELL_BLOCKS ], nLshifts[ MAX_NB_SHELL_BLOCKS ];
    opus_int16 *pulses_ptr;
    const opus_uint8 *cdf_ptr;
    const opus_int signalType = psDec->indices.signalType;
    const opus_int quantOffsetType = psDec->indices.quantOffsetType;
    const opus_int frame_length = psDec->frame_length;
    const silk_frame_ref *r = psDec->ref, *l = psDec->last && psDec->last->valid ? psDec->last : NULL;
    const opus_int rich = !(orec_sfr & OREC_SF_LBRR) && om_sk_on();
    opus_int bud = 0;

    if (!r && !orec_defer && !rich) {
        opus_int32 rem = (opus_int32)psRangeDec->storage * 8 - ec_tell(psRangeDec);
        opus_int32 per = rem * 16 / silk_max(1, silk_max(1, psDec->left) * frame_length);
        while (per > 0 && bud < 11) { bud++;  per >>= 1; }
    }
    if (r) orec_sctx = OREC_SC_PRED + r->rate;
    else orec_sctx = OREC_SC_PREV + 10 * bud + (l ? silk_min(l->rate, 9) : 9);
    if( rich ) RateLevelIndex = silk_model_rate( psDec, psRangeDec );
    else RateLevelIndex = ec_dec_icdf( psRangeDec, silk_rate_levels_iCDF[ signalType >> 1 ],
                                       8 , OREC_S_SILK_RATE_LEVEL);
    psDec->work.rate = (opus_int8) RateLevelIndex;

    silk_assert( 1 << LOG2_SHELL_CODEC_FRAME_LENGTH == SHELL_CODEC_FRAME_LENGTH );
    iter = silk_RSHIFT( frame_length, LOG2_SHELL_CODEC_FRAME_LENGTH );
    if( iter * SHELL_CODEC_FRAME_LENGTH < frame_length ) {
        celt_assert( frame_length == 12 * 10 );
        iter++;
    }

    cdf_ptr = silk_pulses_per_block_iCDF[ RateLevelIndex ];
    if( rich ) silk_model_pulses( psDec, psRangeDec, RateLevelIndex, iter, sum_pulses, nLshifts );
    else for( i = 0; i < iter; i++ ) {
        orec_spos = i;
        nLshifts[ i ] = 0;
        if (r) orec_sctx = OREC_SC_PRED + silk_min(silk_ref_mass(r->exc + i * SHELL_CODEC_FRAME_LENGTH, SHELL_CODEC_FRAME_LENGTH), 17);
        else orec_sctx = OREC_SC_PREV + bud;
        sum_pulses[ i ] = ec_dec_icdf( psRangeDec, cdf_ptr, 8 , OREC_S_SILK_PULSES);

        while( sum_pulses[ i ] == SILK_MAX_PULSES + 1 ) {
            nLshifts[ i ]++;
            sum_pulses[ i ] = ec_dec_icdf( psRangeDec,
                    silk_pulses_per_block_iCDF[ N_RATE_LEVELS - 1] + ( nLshifts[ i ] == 10 ), 8 , OREC_S_SILK_PULSES_MORE);
        }
    }

    for( i = 0; i < iter; i++ ) {
        if( sum_pulses[ i ] > 0 ) {
            orec_spos = i << 4;
            silk_shell_decoder( &pulses[ silk_SMULBB( i, SHELL_CODEC_FRAME_LENGTH ) ], psRangeDec, sum_pulses[ i ],
                                r ? r->exc + i * SHELL_CODEC_FRAME_LENGTH : NULL );
        } else {
            silk_memset( &pulses[ silk_SMULBB( i, SHELL_CODEC_FRAME_LENGTH ) ], 0, SHELL_CODEC_FRAME_LENGTH * sizeof( pulses[0] ) );
        }
    }

    for( i = 0; i < iter; i++ ) {
        if( nLshifts[ i ] > 0 ) {
            nLS = nLshifts[ i ];
            pulses_ptr = &pulses[ silk_SMULBB( i, SHELL_CODEC_FRAME_LENGTH ) ];
            for( k = 0; k < SHELL_CODEC_FRAME_LENGTH; k++ ) {
                abs_q = pulses_ptr[ k ];
                for( j = 0; j < nLS; j++ ) {
                    orec_spos = (i << 4 | k) | j << 9;
                    abs_q = silk_LSHIFT( abs_q, 1 );
                    abs_q += ec_dec_icdf( psRangeDec, silk_lsb_iCDF, 8 , OREC_S_SILK_LSB);
                }
                pulses_ptr[ k ] = abs_q;
            }
            sum_pulses[ i ] |= nLS << 5;
        }
    }

    silk_decode_signs( psRangeDec, pulses, frame_length, signalType, quantOffsetType, sum_pulses,
                       psDec->indices.Seed,
                       signalType == TYPE_VOICED ? psDec->indices.lagIndex + 2 * psDec->fs_kHz : 0,
                       r ? r->exc : NULL, psDec->work.exc );
}

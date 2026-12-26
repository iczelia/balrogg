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

#define silk_dec_map(a)                  ( silk_LSHIFT( (a),  1 ) - 1 )

#define silk_RAND(seed)                  ( (opus_int32)( 907633515U + (opus_uint32)(seed) * 196314165U ) )

void silk_decode_signs(
    ec_dec                      *psRangeDec,
    opus_int16                  pulses[],
    opus_int                    length,
    const opus_int              signalType,
    const opus_int              quantOffsetType,
    const opus_int              sum_pulses[ MAX_NB_SHELL_BLOCKS ],
    opus_int                    seed,
    const opus_int              lag,
    const opus_int16            *ref,
    opus_int16                  *exc
)
{
    static const opus_int8 bias[ 2 ][ 2 ] = { { 6, 15 }, { 2, 6 } };
    static const opus_uint8 next[ 27 ] = {
        0, 3, 6, 9, 12, 15, 18, 21, 24, 0, 3, 6, 9, 12, 15, 18, 21, 24,
        0, 3, 6, 9, 12, 15, 18, 21, 24
    };
    opus_int         i, j, p, n, q, r, nblk, flip, off = bias[ signalType >> 1 ][ quantOffsetType ];
    opus_int         lbrr = orec_sfr & OREC_SF_LBRR, h = 0;
    opus_int16       pad[ MAX_FRAME_LENGTH ], *x = pad;
    opus_int32       rand_seed = seed;
    opus_uint8       icdf[ 2 ];
    const opus_uint8 *icdf_ptr;

    icdf[ 1 ] = 0;
    i = silk_SMULBB( 7, silk_ADD_LSHIFT( quantOffsetType, signalType, 1 ) );
    icdf_ptr = &silk_sign_iCDF[ i ];
    if( !lbrr )
        x = om_sk_open( ( orec_sfr & OREC_SF_CH ) != 0, lag, 2 * signalType + quantOffsetType );
    nblk = silk_RSHIFT( length + SHELL_CODEC_FRAME_LENGTH/2, LOG2_SHELL_CODEC_FRAME_LENGTH );
    for( i = 0; i < nblk; i++ ) {
        p = sum_pulses[ i ];
        icdf[ 0 ] = icdf_ptr[ silk_min( p & 0x1F, 6 ) ];
        for( j = 0; j < SHELL_CODEC_FRAME_LENGTH; j++ ) {
            n = i * SHELL_CODEC_FRAME_LENGTH + j;
            q = pulses[ n ];
            if( n >= length ) {
                if( q > 0 ) {
                    p = ec_dec_icdf( psRangeDec, icdf, 8 , OREC_S_SILK_SIGN);
                    pulses[ n ] = q * silk_dec_map( p );
                }
                exc[ n ] = pulses[ n ];
                continue;
            }
            rand_seed = silk_RAND( rand_seed );
            flip = rand_seed < 0;
            if( q == 0 ) {
                exc[ n ] = 0;
                x[ n ] = flip ? -off : off;
                h = next[ h ];
                continue;
            }
            orec_spos = i << 4 | j;
            if( ref ) {
                opus_int es;
                r = ref[ n ];  es = r > 0 ? 1 : r < 0 ? 2 : 0;
                orec_sctx = OREC_SC_PRED + flip + 2 * ( es + 3 * silk_min( silk_abs( r ), 3 ) );
                p = ec_dec_icdf( psRangeDec, icdf, 8 , OREC_S_SILK_SIGN);
            } else if( lbrr ) {
                orec_sctx = OREC_SC_PREV + flip + 2 * h;
                p = ec_dec_icdf( psRangeDec, icdf, 8 , OREC_S_SILK_SIGN);
            } else p = ec_dec_sign( psRangeDec, icdf, n, sum_pulses[ i ], flip + 2 * h, q );
            if( !p ) q = -q;
            pulses[ n ] = q;
            rand_seed = (opus_int32)( (opus_uint32)rand_seed + (opus_uint32)q );
            r = silk_LIMIT( 64 * q + ( p ? off - 5 : off + 5 ), -16383, 16383 );
            x[ n ] = flip ? -r : r;
            exc[ n ] = flip ? -q : q;
            h = next[ h ] + ( p != flip ? 1 : 2 );
        }
    }
    if( !lbrr ) om_sk_close( length );
}

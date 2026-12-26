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

static OPUS_INLINE void decode_split(
    opus_int16                  *p_child1,
    opus_int16                  *p_child2,
    ec_dec                      *psRangeDec,
    const opus_int              p,
    const opus_uint8            *shell_table,
    const opus_int              tab,
    const opus_int              node,
    const opus_int16            *ref
)
{
    static const unsigned char half[ 15 ][ 3 ] = {
        { 0, 8, 16 }, { 0, 4, 8 }, { 0, 2, 4 }, { 0, 1, 2 }, { 2, 3, 4 }, { 4, 6, 8 }, { 4, 5, 6 }, { 6, 7, 8 },
        { 8, 12, 16 }, { 8, 10, 12 }, { 8, 9, 10 }, { 10, 11, 12 }, { 12, 14, 16 }, { 12, 13, 14 }, { 14, 15, 16 }
    };
    if( p > 0 ) {
        orec_spos = ( orec_spos & ~15 ) | node;
        if( ref ) {
            opus_int i, a = 0, b = 0;
            for( i = half[ node ][ 0 ]; i < half[ node ][ 1 ]; i++ ) a += silk_abs( ref[ i ] );
            for( ; i < half[ node ][ 2 ]; i++ ) b += silk_abs( ref[ i ] );
            orec_sctx = OREC_SC_PRED + silk_shape( a, b );
        }
        if( ref || ( orec_sfr & OREC_SF_LBRR ) )
            p_child1[ 0 ] = ec_dec_icdf( psRangeDec, &shell_table[ silk_shell_code_table_offsets[ p ] ], 8 , OREC_S_SILK_SHELL);
        else
            p_child1[ 0 ] = ec_dec_shell( psRangeDec, &shell_table[ silk_shell_code_table_offsets[ p ] ], tab, p );
        p_child2[ 0 ] = p - p_child1[ 0 ];
    } else {
        p_child1[ 0 ] = 0;
        p_child2[ 0 ] = 0;
    }
}

void silk_shell_decoder(
    opus_int16                  *pulses0,
    ec_dec                      *psRangeDec,
    const opus_int              pulses4,
    const opus_int16            *ref
)
{
    opus_int16 pulses3[ 2 ], pulses2[ 4 ], pulses1[ 8 ];

    silk_assert( SHELL_CODEC_FRAME_LENGTH == 16 );

    decode_split( &pulses3[  0 ], &pulses3[  1 ], psRangeDec, pulses4,      silk_shell_code_table3, 3, 0, ref );

    decode_split( &pulses2[  0 ], &pulses2[  1 ], psRangeDec, pulses3[ 0 ], silk_shell_code_table2, 2, 1, ref );

    decode_split( &pulses1[  0 ], &pulses1[  1 ], psRangeDec, pulses2[ 0 ], silk_shell_code_table1, 1, 2, ref );
    decode_split( &pulses0[  0 ], &pulses0[  1 ], psRangeDec, pulses1[ 0 ], silk_shell_code_table0, 0, 3, ref );
    decode_split( &pulses0[  2 ], &pulses0[  3 ], psRangeDec, pulses1[ 1 ], silk_shell_code_table0, 0, 4, ref );

    decode_split( &pulses1[  2 ], &pulses1[  3 ], psRangeDec, pulses2[ 1 ], silk_shell_code_table1, 1, 5, ref );
    decode_split( &pulses0[  4 ], &pulses0[  5 ], psRangeDec, pulses1[ 2 ], silk_shell_code_table0, 0, 6, ref );
    decode_split( &pulses0[  6 ], &pulses0[  7 ], psRangeDec, pulses1[ 3 ], silk_shell_code_table0, 0, 7, ref );

    decode_split( &pulses2[  2 ], &pulses2[  3 ], psRangeDec, pulses3[ 1 ], silk_shell_code_table2, 2, 8, ref );

    decode_split( &pulses1[  4 ], &pulses1[  5 ], psRangeDec, pulses2[ 2 ], silk_shell_code_table1, 1, 9, ref );
    decode_split( &pulses0[  8 ], &pulses0[  9 ], psRangeDec, pulses1[ 4 ], silk_shell_code_table0, 0, 10, ref );
    decode_split( &pulses0[ 10 ], &pulses0[ 11 ], psRangeDec, pulses1[ 5 ], silk_shell_code_table0, 0, 11, ref );

    decode_split( &pulses1[  6 ], &pulses1[  7 ], psRangeDec, pulses2[ 3 ], silk_shell_code_table1, 1, 12, ref );
    decode_split( &pulses0[ 12 ], &pulses0[ 13 ], psRangeDec, pulses1[ 6 ], silk_shell_code_table0, 0, 13, ref );
    decode_split( &pulses0[ 14 ], &pulses0[ 15 ], psRangeDec, pulses1[ 7 ], silk_shell_code_table0, 0, 14, ref );
}

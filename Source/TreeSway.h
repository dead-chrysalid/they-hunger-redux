// Copyright (c) 2026 They Hunger Redux. MIT License.
#pragma once

#include <cmath>

namespace RTGL1
{

// Tree crowns sway as a whole: a tilt around the tree's base, towards the wind. The same math
// is in the shaders (treeSwayMatrix in VertexData.inl), which rebuild the crown's transform
// for the hit position and the motion vectors.
struct TreeSway
{
    float angle = 0; // radians, amplitude
    float time  = 0;
    float dirX = 1, dirY = 0;
    float speed = 1;

    // 3x3 rotation, row-major, and the translation that keeps 'pivot' in place
    void Matrix( const float pivot[ 3 ], float r[ 3 ][ 3 ], float t[ 3 ] ) const
    {
        const float phase = ( pivot[ 0 ] * dirX + pivot[ 1 ] * dirY ) * 0.004f;
        const float s     = 0.7f * std::sin( time * speed * 0.9f - phase ) +
                        0.3f * std::sin( time * speed * 2.1f - phase * 1.7f + 1.3f );
        const float a = angle * ( 0.4f + 0.6f * s );
        // axis = up x dir: tilts up towards the wind direction
        const float ax = -dirY, ay = dirX, az = 0;
        const float c = std::cos( a ), sn = std::sin( a ), k = 1 - c;
        r[ 0 ][ 0 ] = c + ax * ax * k;
        r[ 0 ][ 1 ] = ax * ay * k - az * sn;
        r[ 0 ][ 2 ] = ax * az * k + ay * sn;
        r[ 1 ][ 0 ] = ay * ax * k + az * sn;
        r[ 1 ][ 1 ] = c + ay * ay * k;
        r[ 1 ][ 2 ] = ay * az * k - ax * sn;
        r[ 2 ][ 0 ] = az * ax * k - ay * sn;
        r[ 2 ][ 1 ] = az * ay * k + ax * sn;
        r[ 2 ][ 2 ] = c + az * az * k;
        for( int i = 0; i < 3; i++ )
        {
            t[ i ] = pivot[ i ] - ( r[ i ][ 0 ] * pivot[ 0 ] + r[ i ][ 1 ] * pivot[ 1 ] + r[ i ][ 2 ] * pivot[ 2 ] );
        }
    }

    // applies the sway to a row-major 3x4 transform (VkTransformMatrixKHR)
    void Apply( float m[ 3 ][ 4 ] ) const
    {
        if( angle == 0 )
        {
            return;
        }
        const float pivot[ 3 ] = { m[ 0 ][ 3 ], m[ 1 ][ 3 ], m[ 2 ][ 3 ] };
        float       r[ 3 ][ 3 ], t[ 3 ];
        Matrix( pivot, r, t );
        float o[ 3 ][ 4 ];
        for( int i = 0; i < 3; i++ )
        {
            for( int j = 0; j < 4; j++ )
            {
                o[ i ][ j ] = r[ i ][ 0 ] * m[ 0 ][ j ] + r[ i ][ 1 ] * m[ 1 ][ j ] + r[ i ][ 2 ] * m[ 2 ][ j ] +
                              ( j == 3 ? t[ i ] : 0.0f );
            }
        }
        for( int i = 0; i < 3; i++ )
        {
            for( int j = 0; j < 4; j++ )
            {
                m[ i ][ j ] = o[ i ][ j ];
            }
        }
    }
};

}

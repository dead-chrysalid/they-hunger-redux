// Weather in the world (rt/data/weather.json): where rain lands, what is wet, which air is
// outdoors. Needs globalUniform.
//
// The renderer gets, per map, the height where rain lands for each 32-unit column (a roof, the
// ground or water) and keeps two windows of it around the camera: 64x64 cells of 32 units, and
// 32x32 cells of 128 units farther out. Heights are even; odd marks water; 32767: no open sky.

#ifndef WEATHER_COMMON_H_
#define WEATHER_COMMON_H_

int weather_rawFine( const ivec2 c )
{
    const int  k    = c.y * 64 + c.x;
    const int  slot = k >> 1;
    const uint v    = globalUniform.rainCeiling[ slot >> 2 ][ slot & 3 ];
    const uint h16  = ( k & 1 ) != 0 ? ( v >> 16 ) : ( v & 0xFFFFu );
    return int( h16 << 16 ) >> 16;
}

int weather_rawCoarse( const ivec2 c )
{
    const int  k    = c.y * 32 + c.x;
    const int  slot = k >> 1;
    const uint v    = globalUniform.rainCeilingCoarse[ slot >> 2 ][ slot & 3 ];
    const uint h16  = ( k & 1 ) != 0 ? ( v >> 16 ) : ( v & 0xFFFFu );
    return int( h16 << 16 ) >> 16;
}

// x: where rain lands (1e9: never), y: 1 on water, z: 1 if the map's grid knows this spot
vec3 weather_landing( const vec2 xy )
{
    int raw = 0x7fffffff;
    if( globalUniform.rainGridValid != 0 )
    {
        const ivec2 c = ivec2( floor( ( xy - vec2( globalUniform.rainGridOriginX, globalUniform.rainGridOriginY ) ) /
                                      globalUniform.rainGridCell ) );
        if( all( greaterThanEqual( c, ivec2( 0 ) ) ) && all( lessThan( c, ivec2( 64 ) ) ) )
        {
            raw = weather_rawFine( c );
        }
    }
    if( raw == 0x7fffffff && globalUniform.rainCoarseValid != 0 )
    {
        const ivec2 c = ivec2( floor( ( xy - vec2( globalUniform.rainCoarseOriginX, globalUniform.rainCoarseOriginY ) ) /
                                      globalUniform.rainCoarseCell ) );
        if( all( greaterThanEqual( c, ivec2( 0 ) ) ) && all( lessThan( c, ivec2( 32 ) ) ) )
        {
            raw = weather_rawCoarse( c );
        }
    }
    if( raw == 0x7fffffff )
    {
        return vec3( 1e9, 0.0, 0.0 );
    }
    if( raw >= 32767 )
    {
        return vec3( 1e9, 0.0, 1.0 );
    }
    return vec3( float( raw & ~1 ), float( raw & 1 ), 1.0 );
}

// A cell knows only its highest point: how far below that open ground facing n can lie in the same cell
float weather_cellSlack( const vec2 xy, const vec3 n )
{
    if( n.z < 0.35 )
    {
        return 6.0;
    }
    float cell = globalUniform.rainCoarseCell;
    if( globalUniform.rainGridValid != 0 )
    {
        const vec2 g = ( xy - vec2( globalUniform.rainGridOriginX, globalUniform.rainGridOriginY ) ) / globalUniform.rainGridCell;
        if( all( greaterThanEqual( g, vec2( 0.0 ) ) ) && all( lessThan( g, vec2( 64.0 ) ) ) )
        {
            cell = globalUniform.rainGridCell;
        }
    }
    return 6.0 + cell * ( abs( n.x ) + abs( n.y ) ) / n.z;
}

// 0..1: the air at p is under the open sky
float weather_openAirAt( const vec3 p )
{
    const vec3 l = weather_landing( p.xy );
    if( l.z < 0.5 )
    {
        // beyond the grid: as the camera is
        return globalUniform.weatherFog[ 2 ].w;
    }
    return l.x > 1e8 ? 0.0 : smoothstep( l.x - 20.0, l.x + 4.0, p.z );
}

// the same, blended between columns: no blocky edges in the fog
float weather_openAir( const vec3 p )
{
    if( globalUniform.rainGridValid == 0 && globalUniform.rainCoarseValid == 0 )
    {
        return globalUniform.weatherFog[ 2 ].w;
    }
    const float cell = globalUniform.rainGridCell > 0.0 ? globalUniform.rainGridCell : 32.0;
    const vec2  g    = p.xy / cell - 0.5;
    const vec2  f    = fract( g );
    const vec2  b    = ( floor( g ) + 0.5 ) * cell;
    const float a00  = weather_openAirAt( vec3( b, p.z ) );
    const float a10  = weather_openAirAt( vec3( b + vec2( cell, 0 ), p.z ) );
    const float a01  = weather_openAirAt( vec3( b + vec2( 0, cell ), p.z ) );
    const float a11  = weather_openAirAt( vec3( b + vec2( cell, cell ), p.z ) );
    return mix( mix( a00, a10, f.x ), mix( a01, a11, f.x ), f.y );
}

// how high p is above the open ground it stands on (negative / huge: not outdoors)
float weather_aboveGround( const vec3 p )
{
    const vec3 l = weather_landing( p.xy );
    return l.z < 0.5 || l.x > 1e8 ? 1e9 : p.z - l.x;
}

// 0..1: how wet the rain makes a surface at p facing n
float weather_wetness( const vec3 p, const vec3 n )
{
    const float wet = globalUniform.weatherRain.x;
    if( wet <= 0.0 )
    {
        return 0.0;
    }
    // walls: whether the air just off them is rained on (not under an overhang)
    const vec3  q = p + n * mix( 2.0, 18.0, 1.0 - clamp( n.z, 0.0, 1.0 ) );
    const vec3  l = weather_landing( q.xy );
    if( l.z < 0.5 || l.x > 1e8 || q.z < l.x - weather_cellSlack( q.xy, n ) )
    {
        return 0.0;
    }
    // faces turned up soak most; walls streak; ceilings stay dry
    const float up = smoothstep( -0.3, 0.6, n.z );
    return wet * up;
}

// rings on water where drops land: the surface's slope in world xy
vec2 weather_rippleSlope( const vec2 xy, const float time, const float amount )
{
    vec2 slope = vec2( 0.0 );
    // heavy rain: big, dense rings; soft rain: fewer, smaller; drizzle: sparse, tiny
    const int   kind   = int( globalUniform.weatherRain.y + 0.5 );
    const float kScale = kind == 0 ? 1.0 : ( kind == 1 ? 0.8 : 0.55 );
    const float kRate  = kind == 0 ? 1.0 : ( kind == 1 ? 0.6 : 0.25 );
    const float kAmp   = kind == 0 ? 1.0 : ( kind == 1 ? 0.7 : 0.45 );
    for( int layer = 0; layer < ( kind == 2 ? 2 : 3 ); layer++ )
    {
        const float S    = ( layer == 0 ? 5.0 : ( layer == 1 ? 6.5 : 8.0 ) ) * kScale;
        const float rate = mix( 1.2, 2.2, min( amount, 1.0 ) ) * ( 1.0 - 0.15 * float( layer ) ) * kRate;
        const vec2  g    = xy / S + float( layer ) * 0.37;
        const vec2  base = floor( g - 0.5 );
        for( int j = 0; j < 2; j++ )
        {
            for( int i = 0; i < 2; i++ )
            {
                const vec2  c  = base + vec2( i, j );
                const vec3  h  = fract( sin( vec3( dot( c, vec2( 127.1, 311.7 ) ),
                                                   dot( c, vec2( 269.5, 183.3 ) ),
                                                   dot( c, vec2( 419.2, 371.9 ) ) ) + float( layer ) * 17.0 ) *
                                       43758.5453 );
                const float ph = fract( time * rate + h.z );
                const vec2  ce = ( c + 0.2 + 0.6 * h.xy ) * S;
                const vec2  dv = ( xy + float( layer ) * 0.37 * S ) - ce;
                const float r  = length( dv );
                const float R  = ph * S * 0.6;
                const float d  = r - R;
                const float k  = 6.2831853 / 0.9;
                const float w  = 0.45;
                const float a  = ( 1.0 - ph ) * ( 1.0 - ph ) * step( 0.0, 1.0 - r / ( S * 0.8 ) );
                // d/dr of a * exp(-(d/w)^2) * sin(k d)
                const float e  = exp( -( d * d ) / ( w * w ) );
                const float dh = a * e * ( k * cos( k * d ) - 2.0 * d / ( w * w ) * sin( k * d ) );
                slope += dh * dv / max( r, 1e-3 );
            }
        }
    }
    return slope * 0.05 * amount * kAmp;
}

#endif // WEATHER_COMMON_H_

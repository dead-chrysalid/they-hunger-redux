// Copyright (c) 2026 They Hunger Redux contributors
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.
#include "Vegetation.h"

#include "Common.h"
#include "DebugPrint.h"
#include "Generated/ShaderCommonC.h"

#include <algorithm>
#include <bit>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <numbers>

namespace
{
struct V3
{
    float x, y, z;
};
V3    operator+( V3 a, V3 b ) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
V3    operator-( V3 a, V3 b ) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
V3    operator*( V3 a, float s ) { return { a.x * s, a.y * s, a.z * s }; }
float Dot( V3 a, V3 b ) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3    Cross( V3 a, V3 b ) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
float Length( V3 a ) { return std::sqrt( Dot( a, a ) ); }
V3    Normalize( V3 a )
{
    const float l = Length( a );
    return l > 1e-12f ? a * ( 1.0f / l ) : V3{ 0, 0, 1 };
}

V3 TransformPoint( const RgTransform& t, const float p[ 3 ] )
{
    const auto& m = t.matrix;
    return {
        m[ 0 ][ 0 ] * p[ 0 ] + m[ 0 ][ 1 ] * p[ 1 ] + m[ 0 ][ 2 ] * p[ 2 ] + m[ 0 ][ 3 ],
        m[ 1 ][ 0 ] * p[ 0 ] + m[ 1 ][ 1 ] * p[ 1 ] + m[ 1 ][ 2 ] * p[ 2 ] + m[ 1 ][ 3 ],
        m[ 2 ][ 0 ] * p[ 0 ] + m[ 2 ][ 1 ] * p[ 1 ] + m[ 2 ][ 2 ] * p[ 2 ] + m[ 2 ][ 3 ],
    };
}

// deterministic per-position random numbers
struct Rng
{
    uint32_t s;
    explicit Rng( uint32_t seed ) : s( seed * 747796405u + 2891336453u ) {}
    float Next()
    {
        s          = s * 747796405u + 2891336453u;
        uint32_t w = ( ( s >> ( ( s >> 28u ) + 4u ) ) ^ s ) * 277803737u;
        w          = ( w >> 22u ) ^ w;
        return float( w >> 8 ) * ( 1.0f / 16777216.0f );
    }
};

uint32_t HashU( uint32_t x )
{
    x ^= x >> 16;
    x *= 0x7feb352dU;
    x ^= x >> 15;
    x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}

float Hash2( int x, int y )
{
    return float( HashU( uint32_t( x ) * 1973u + HashU( uint32_t( y ) * 9277u ) ) >> 8 ) * ( 1.0f / 16777216.0f );
}

float ValueNoise( float x, float y )
{
    const int   ix = int( std::floor( x ) ), iy = int( std::floor( y ) );
    float       fx = x - float( ix ), fy = y - float( iy );
    fx = fx * fx * ( 3 - 2 * fx );
    fy = fy * fy * ( 3 - 2 * fy );
    const float a = Hash2( ix, iy ), b = Hash2( ix + 1, iy ), c = Hash2( ix, iy + 1 ), d = Hash2( ix + 1, iy + 1 );
    return ( a + ( b - a ) * fx ) + ( ( c + ( d - c ) * fx ) - ( a + ( b - a ) * fx ) ) * fy;
}

float Fbm( float x, float y )
{
    float v = 0, a = 0.5f;
    for( int i = 0; i < 4; i++ )
    {
        v += a * ValueNoise( x, y );
        x = x * 2.03f + 17.1f;
        y = y * 2.03f + 9.3f;
        a *= 0.5f;
    }
    return v / 0.9375f;
}

float Smoothstep( float e0, float e1, float x )
{
    const float t = std::clamp( ( x - e0 ) / ( e1 - e0 ), 0.0f, 1.0f );
    return t * t * ( 3 - 2 * t );
}

RgColor4DPacked32 Pack( float r, float g, float b )
{
    auto q = []( float f ) { return uint32_t( std::clamp( f, 0.0f, 1.0f ) * 255.0f + 0.5f ); };
    return q( r ) | ( q( g ) << 8 ) | ( q( b ) << 16 ) | ( 255u << 24 );
}

RgPrimitiveVertex MakeVertex( V3 p, V3 n, V3 t, float u, float v )
{
    RgPrimitiveVertex r = {};
    r.position[ 0 ]     = p.x;
    r.position[ 1 ]     = p.y;
    r.position[ 2 ]     = p.z;
    r.normal[ 0 ]       = n.x;
    r.normal[ 1 ]       = n.y;
    r.normal[ 2 ]       = n.z;
    r.tangent[ 0 ]      = t.x;
    r.tangent[ 1 ]      = t.y;
    r.tangent[ 2 ]      = t.z;
    r.tangent[ 3 ]      = 1.0f;
    r.texCoord[ 0 ]     = u;
    r.texCoord[ 1 ]     = v;
    r.color             = 0xFFFFFFFF;
    return r;
}

constexpr uint32_t MaxVerticesPerPrimitive = 96 * 1024;

// accumulates triangles into primitives, split by key and size
struct Placing
{
    float                  c, s;
    std::array< float, 3 > by;

    Placing( float yaw, const std::array< float, 3 >& _by )
        : c( std::cos( yaw * std::numbers::pi_v< float > / 180.0f ) )
        , s( std::sin( yaw * std::numbers::pi_v< float > / 180.0f ) )
        , by( _by )
    {
    }
    void Turn( float* v ) const
    {
        const float x = v[ 0 ] * c - v[ 1 ] * s;
        v[ 1 ]        = v[ 0 ] * s + v[ 1 ] * c;
        v[ 0 ]        = x;
    }
    void Move( std::array< float, 3 >& p ) const
    {
        Turn( p.data() );
        for( int i = 0; i < 3; i++ )
        {
            p[ i ] += by[ i ];
        }
    }
};

struct Output
{
    std::map< std::string, std::vector< RTGL1::VegetationPrimitive > > byKey;

    std::vector< RTGL1::VegetationModelMesh >     models;
    std::map< std::string, uint32_t >             modelIndex;
    std::vector< RTGL1::VegetationModelInstance > instances;
    std::vector< RTGL1::VegetationTreeModel >     treeModels;
    std::vector< RTGL1::TreePlacement >           placements;

    std::map< std::string, RTGL1::GrassPatch > patches;

    // what is generated now is part of this mover (-1: the still world)
    int mover = -1;

    RTGL1::VegetationPrimitive& Get( const std::string&  keyIn,
                                      const std::string&  texture,
                                      RgColor4DPacked32   color,
                                      uint32_t            addVertices )
    {
        const std::string key  = mover >= 0 ? "mv" + std::to_string( mover ) + "_" + keyIn : keyIn;
        auto&             list = byKey[ key ];
        if( list.empty() || list.back().vertices.size() + addVertices > MaxVerticesPerPrimitive )
        {
            list.push_back( RTGL1::VegetationPrimitive{
                .meshName    = "rt_veg_" + key + "_" + std::to_string( list.size() ),
                .textureName = texture,
                .color       = color,
                .mover       = mover,
            } );
        }
        return list.back();
    }
};

const RTGL1::VegetationMapSettings* FindMap( const RTGL1::VegetationConfig& c, std::string_view map )
{
    for( const auto& m : c.maps )
    {
        if( m.map == map )
        {
            return &m;
        }
    }
    return nullptr;
}

void GenerateGrass( const RTGL1::VegetationConfig&             config,
                    const RTGL1::VegetationMapSettings*        mapSettings,
                    std::span< const RTGL1::VegetationSource > sources,
                    V3                                         up,
                    Output&                                    out,
                    uint32_t&                                  outBlades,
                    const RTGL1::GroundGrid*                   ground,
                    const RTGL1::VegetationSeeds*              seeds,
                    bool                                       mayStream )
{
    // brush entity tops: no grass under them (within a blade's height); bucketed by 256 units
    struct CoverTri
    {
        V3 a, b, c;
    };
    std::map< std::pair< int, int >, std::vector< CoverTri > > covers;
    if( seeds )
    {
        for( const auto& f : seeds->covers )
        {
            for( size_t k = 1; k + 1 < f.p.size(); k++ )
            {
                const CoverTri t{ { f.p[ 0 ][ 0 ], f.p[ 0 ][ 1 ], f.p[ 0 ][ 2 ] },
                                  { f.p[ k ][ 0 ], f.p[ k ][ 1 ], f.p[ k ][ 2 ] },
                                  { f.p[ k + 1 ][ 0 ], f.p[ k + 1 ][ 1 ], f.p[ k + 1 ][ 2 ] } };
                const int x0 = int( std::floor( std::min( { t.a.x, t.b.x, t.c.x } ) / 256.0f ) );
                const int x1 = int( std::floor( std::max( { t.a.x, t.b.x, t.c.x } ) / 256.0f ) );
                const int y0 = int( std::floor( std::min( { t.a.y, t.b.y, t.c.y } ) / 256.0f ) );
                const int y1 = int( std::floor( std::max( { t.a.y, t.b.y, t.c.y } ) / 256.0f ) );
                for( int x = x0; x <= x1; x++ )
                {
                    for( int y = y0; y <= y1; y++ )
                    {
                        covers[ { x, y } ].push_back( t );
                    }
                }
            }
        }
    }
    auto covered = [ & ]( const V3& p ) {
        const auto it = covers.find( { int( std::floor( p.x / 256.0f ) ), int( std::floor( p.y / 256.0f ) ) } );
        if( it == covers.end() )
        {
            return false;
        }
        for( const CoverTri& t : it->second )
        {
            const float d = ( t.b.y - t.c.y ) * ( t.a.x - t.c.x ) + ( t.c.x - t.b.x ) * ( t.a.y - t.c.y );
            if( std::abs( d ) < 1e-6f )
            {
                continue;
            }
            const float w0 = ( ( t.b.y - t.c.y ) * ( p.x - t.c.x ) + ( t.c.x - t.b.x ) * ( p.y - t.c.y ) ) / d;
            const float w1 = ( ( t.c.y - t.a.y ) * ( p.x - t.c.x ) + ( t.a.x - t.c.x ) * ( p.y - t.c.y ) ) / d;
            const float w2 = 1.0f - w0 - w1;
            if( w0 < 0 || w1 < 0 || w2 < 0 )
            {
                continue;
            }
            const float z = w0 * t.a.z + w1 * t.b.z + w2 * t.c.z;
            if( z > p.z - 1.0f && z < p.z + 48.0f )
            {
                return true;
            }
        }
        return false;
    };

    const float density  = config.grassDensity * ( mapSettings && mapSettings->grassDensity ? *mapSettings->grassDensity : 1.0f );
    const float height   = config.grassHeight * ( mapSettings && mapSettings->grassHeight ? *mapSettings->grassHeight : 1.0f );
    const float coverage = std::clamp( mapSettings && mapSettings->grassCoverage ? *mapSettings->grassCoverage : config.grassCoverage, 0.0f, 1.0f );

    const V3 t0 = Normalize( std::abs( up.z ) < 0.9f ? Cross( up, V3{ 0, 0, 1 } ) : Cross( up, V3{ 1, 0, 0 } ) );
    const V3 t1 = Cross( up, t0 );

    auto findMaterial = [ & ]( const std::string& tex ) -> const RTGL1::VegetationGrassMaterial* {
        const std::string base = RTGL1::VegetationTextureBaseName( tex );
        for( const auto& m : config.grassMaterials )
        {
            if( m.texture == base )
            {
                return &m;
            }
        }
        return nullptr;
    };

    struct Tri
    {
        V3                                    p[ 3 ];
        float                                 uv[ 3 ][ 2 ];
        float                                 area;
        const RTGL1::VegetationGrassMaterial* mat;
        const std::string*                    texture;
        int                                   mover;
    };
    std::vector< Tri > tris;
    double             expectedBlades = 0.0;

    for( const auto& src : sources )
    {
        const auto* mat = findMaterial( src.textureName );
        if( !mat || mat->density <= 0.0f )
        {
            continue;
        }
        const auto& vs = *src.vertices;
        const auto& is = *src.indices;
        for( size_t i = 0; i + 2 < is.size(); i += 3 )
        {
            Tri t;
            for( int k = 0; k < 3; k++ )
            {
                const auto& v = vs[ is[ i + k ] ];
                t.p[ k ]      = TransformPoint( src.transform, v.position );
                t.uv[ k ][ 0 ] = v.texCoord[ 0 ];
                t.uv[ k ][ 1 ] = v.texCoord[ 1 ];
            }
            const V3    c  = Cross( t.p[ 1 ] - t.p[ 0 ], t.p[ 2 ] - t.p[ 0 ] );
            const float cl = Length( c );
            if( cl < 1e-6f )
            {
                continue;
            }
            // ground only: either winding
            if( std::abs( Dot( c * ( 1.0f / cl ), up ) ) < 0.6f )
            {
                continue;
            }
            t.area    = 0.5f * cl;
            t.mat     = mat;
            t.texture = &src.textureName;
            t.mover   = src.mover;
            tris.push_back( t );
            // ~coverage of the area gets clumps, ~3.5 blades each
            expectedBlades += double( t.area ) / 1000.0 * density * mat->density * ( 0.15 + coverage ) * 3.5;
        }
    }

    // too much for the graphics card: thinner, or only around the camera
    const bool     stream = mayStream && config.grassWind && expectedBlades > config.grassMaxBlades;
    const double   most   = stream ? 6'000'000.0 : double( config.grassMaxBlades );
    const float    scale  = expectedBlades > most ? float( most / expectedBlades ) : 1.0f;
    constexpr float PatchSize = 256.0f;

    const RgColor4DPacked32 variants[] = {
        Pack( 0.80f, 0.86f, 0.76f ),
        Pack( 0.92f, 0.97f, 0.86f ),
        Pack( 1.00f, 1.00f, 0.92f ),
        Pack( 0.97f, 0.90f, 0.72f ),
    };

    uint32_t blades = 0;
    for( size_t ti = 0; ti < tris.size(); ti++ )
    {
        const Tri& t = tris[ ti ];
        Rng        rng( HashU( uint32_t( ti ) * 7919u + 17u ) ^
                 HashU( uint32_t( std::lround( t.p[ 0 ].x * 7.0f ) ) ^ uint32_t( std::lround( t.p[ 0 ].y * 13.0f ) ) ) );

        // texture coordinates per world unit of this triangle
        const float uvArea = 0.5f * std::abs( ( t.uv[ 1 ][ 0 ] - t.uv[ 0 ][ 0 ] ) * ( t.uv[ 2 ][ 1 ] - t.uv[ 0 ][ 1 ] ) -
                                              ( t.uv[ 2 ][ 0 ] - t.uv[ 0 ][ 0 ] ) * ( t.uv[ 1 ][ 1 ] - t.uv[ 0 ][ 1 ] ) );
        const float uvPerUnit = std::sqrt( uvArea / std::max( t.area, 1e-6f ) );

        const float expected = t.area / 1000.0f * density * t.mat->density * scale;
        uint32_t    clumps   = uint32_t( expected );
        if( rng.Next() < expected - float( clumps ) )
        {
            clumps++;
        }

        for( uint32_t c = 0; c < clumps; c++ )
        {
            float a = rng.Next(), b = rng.Next();
            if( a + b > 1.0f )
            {
                a = 1.0f - a;
                b = 1.0f - b;
            }
            const V3    P  = t.p[ 0 ] + ( t.p[ 1 ] - t.p[ 0 ] ) * a + ( t.p[ 2 ] - t.p[ 0 ] ) * b;
            const float U  = t.uv[ 0 ][ 0 ] + ( t.uv[ 1 ][ 0 ] - t.uv[ 0 ][ 0 ] ) * a + ( t.uv[ 2 ][ 0 ] - t.uv[ 0 ][ 0 ] ) * b;
            const float Vv = t.uv[ 0 ][ 1 ] + ( t.uv[ 1 ][ 1 ] - t.uv[ 0 ][ 1 ] ) * a + ( t.uv[ 2 ][ 1 ] - t.uv[ 0 ][ 1 ] ) * b;

            // patches: uneven placement instead of a carpet
            const float px = Dot( P, t0 ), py = Dot( P, t1 );
            const float n  = Fbm( px * config.grassNoiseScale, py * config.grassNoiseScale );
            const float keep = std::max( Smoothstep( 1.0f - coverage - 0.12f, 1.0f - coverage + 0.12f, n ), 0.05f );
            if( rng.Next() > keep )
            {
                continue;
            }
            // taller in the middle of patches
            const float hPatch = 0.55f + 0.75f * Smoothstep( 1.0f - coverage - 0.1f, 1.0f, n ) *
                                             ( 0.7f + 0.6f * Fbm( px * config.grassNoiseScale * 3.1f + 41.0f, py * config.grassNoiseScale * 3.1f ) );

            if( covered( P ) )
            {
                continue;
            }
            // ground material transitions: no grass where the neighbouring ground (a texture
            // without grass) reaches in
            if( ground )
            {
                if( const std::string* g = ground->Lookup( P.x, P.y, P.z, 24.0f ); g && *g != *t.texture && !findMaterial( *g ) )
                {
                    continue;
                }
            }

            // fake occlusion (in the vertex colors): dense patch centers darker
            const float clumpAo = 1.0f - 0.35f * Smoothstep( 1.0f - coverage, 1.0f, n );

            const uint32_t variant = std::min( uint32_t( rng.Next() * 4.0f ), 3u );
            const uint32_t count   = 3 + ( rng.Next() < 0.5f ? 1 : 0 );

            // wind: chunks, so only the grass near the camera is animated and refit
            std::string chunk;
            out.mover = t.mover;
            if( config.grassWind && config.grassWindChunk > 0 && t.mover < 0 )
            {
                chunk = "_c" + std::to_string( int( std::floor( P.x / config.grassWindChunk ) ) ) + "_" +
                        std::to_string( int( std::floor( P.y / config.grassWindChunk ) ) );
            }
            RTGL1::GrassPatch* patch = nullptr;
            if( stream && t.mover < 0 )
            {
                patch = &out.patches[ std::format( "{} {} {}", *t.texture, int( std::floor( P.x / PatchSize ) ), int( std::floor( P.y / PatchSize ) ) ) ];
                if( patch->blades.empty() )
                {
                    patch->texture = *t.texture;
                    for( int k = 0; k < 3; k++ )
                    {
                        patch->lo[ k ] = FLT_MAX;
                        patch->hi[ k ] = -FLT_MAX;
                    }
                }
            }
            auto* target = patch ? nullptr
                                 : &out.Get( RTGL1::VegetationTextureBaseName( *t.texture ) + "_" + std::to_string( variant ) + chunk,
                                             *t.texture,
                                             variants[ variant ],
                                             count * 3 );

            for( uint32_t k = 0; k < count; k++ )
            {
                const float r   = 3.5f * std::sqrt( rng.Next() );
                const float phi = rng.Next() * 2.0f * std::numbers::pi_v< float >;
                const V3    o   = t0 * ( r * std::cos( phi ) ) + t1 * ( r * std::sin( phi ) );

                const float yaw  = rng.Next() * 2.0f * std::numbers::pi_v< float >;
                const V3    side = t0 * std::cos( yaw ) + t1 * std::sin( yaw );
                const V3    face = Cross( up, side );

                const float h = height * t.mat->height * hPatch * ( 0.6f + 0.7f * rng.Next() );
                const float w = 2.6f + 2.2f * rng.Next();

                const V3 lean = face * ( ( rng.Next() - 0.5f ) * 0.9f ) + side * ( ( rng.Next() - 0.5f ) * 0.4f );
                const V3 base = P + o - up * 0.75f;
                const V3 bl   = base - side * ( 0.5f * w );
                const V3 br   = base + side * ( 0.5f * w );
                const V3 tip  = base + up * h + lean * ( h * 0.4f );

                // lit with the ground's normal: a field reads as one soft surface, not as cards
                const V3 nb = up;
                const V3 nt = up;
                // occlusion: dark roots, open tips
                const RgColor4DPacked32 aoRoot = Pack( 0.32f * clumpAo, 0.32f * clumpAo, 0.32f * clumpAo );
                const float             tipAo  = 0.75f + 0.25f * clumpAo;
                const RgColor4DPacked32 aoTip  = Pack( tipAo, tipAo, tipAo );

                const float du = 0.5f * w * uvPerUnit;
                const float dv = 0.35f * h * uvPerUnit;

                if( patch )
                {
                    auto tinted = [ & ]( RgColor4DPacked32 c ) {
                        auto part = [ & ]( int shift ) { return float( c >> shift & 255 ) * float( variants[ variant ] >> shift & 255 ) / 65025.0f; };
                        return Pack( part( 0 ), part( 8 ), part( 16 ) );
                    };
                    patch->blades.push_back( RTGL1::GrassBlade{
                        .left  = { bl.x, bl.y, bl.z },
                        .right = { br.x, br.y, br.z },
                        .tip   = { tip.x, tip.y, tip.z },
                        .u     = U,
                        .v     = Vv,
                        .du    = du,
                        .dv    = dv,
                        .root  = tinted( aoRoot ),
                        .top   = tinted( aoTip ),
                    } );
                    for( const V3& c : { bl, br, tip } )
                    {
                        const float xyz[] = { c.x, c.y, c.z };
                        for( int k2 = 0; k2 < 3; k2++ )
                        {
                            patch->lo[ k2 ] = std::min( patch->lo[ k2 ], xyz[ k2 ] );
                            patch->hi[ k2 ] = std::max( patch->hi[ k2 ], xyz[ k2 ] );
                        }
                    }
                    blades++;
                    continue;
                }
                auto&          prim  = *target;
                const uint32_t first = uint32_t( prim.vertices.size() );
                prim.vertices.push_back( MakeVertex( bl, nb, side, U - du, Vv ) );
                prim.vertices.push_back( MakeVertex( br, nb, side, U + du, Vv ) );
                prim.vertices.push_back( MakeVertex( tip, nt, side, U, Vv - dv ) );
                prim.vertices[ first ].color     = aoRoot;
                prim.vertices[ first + 1 ].color = aoRoot;
                prim.vertices[ first + 2 ].color = aoTip;
                prim.grass = true;
                if( config.grassWind && t.mover < 0 )
                {
                    // wind: the first vertex keeps the tip's rest position in its tangent
                    // (grass has no normal map), the wind pass moves the tip from there
                    auto& rest        = prim.vertices[ first ].tangent;
                    rest[ 0 ]         = tip.x;
                    rest[ 1 ]         = tip.y;
                    rest[ 2 ]         = tip.z;
                    rest[ 3 ]         = 1.0f;
                    // the tip's tangent: its previous position, for motion vectors
                    auto& prev        = prim.vertices[ first + 2 ].tangent;
                    prev[ 0 ]         = tip.x;
                    prev[ 1 ]         = tip.y;
                    prev[ 2 ]         = tip.z;
                    prim.wind         = true;
                }
                prim.indices.insert( prim.indices.end(), { first, first + 1, first + 2 } );
                blades++;
            }
        }
    }
    out.mover = -1;

    outBlades = blades;
}

const std::string* FindTexture( std::span< const RTGL1::VegetationSource > sources,
                                const std::vector< std::string >&          candidates )
{
    for( const auto& want : candidates )
    {
        for( const auto& s : sources )
        {
            if( RTGL1::VegetationTextureBaseName( s.textureName ) == want )
            {
                return &s.textureName;
            }
        }
    }
    return nullptr;
}

// ---- model trees: converted studio models (tools: mdl2veg.py) ----

struct VegModelPart
{
    std::string             texture;
    uint32_t                flags = 0;
    std::vector< float >    v; // pos3, normal3, uv2
    std::vector< uint32_t > i;
};

struct VegModel
{
    std::string                 key; // "<model>.<variant>"
    V3                          lo{}, hi{};
    std::vector< VegModelPart > parts;
    uint32_t                    vertexCount = 0;
    uint32_t                    indexCount  = 0;

    float Height() const { return std::max( hi.z - lo.z, 1.0f ); }
    float RadiusXY() const
    {
        return std::max( { std::abs( lo.x ), std::abs( hi.x ), std::abs( lo.y ), std::abs( hi.y ), 1.0f } );
    }
};

constexpr uint32_t VEGM_FLAG_ALPHA   = 1;
constexpr uint32_t VEGM_FLAG_FOLIAGE = 2;

std::optional< VegModel > LoadVegModel( const std::filesystem::path& path )
{
    std::ifstream f( path, std::ios::binary );
    if( !f )
    {
        return std::nullopt;
    }
    char     magic[ 4 ];
    uint32_t version = 0, count = 0;
    float    box[ 6 ];
    f.read( magic, 4 );
    f.read( reinterpret_cast< char* >( &version ), 4 );
    f.read( reinterpret_cast< char* >( &count ), 4 );
    f.read( reinterpret_cast< char* >( box ), sizeof( box ) );
    if( !f || std::memcmp( magic, "VEGM", 4 ) != 0 || version != 1 || count > 1024 )
    {
        return std::nullopt;
    }
    VegModel m;
    m.lo = { box[ 0 ], box[ 1 ], box[ 2 ] };
    m.hi = { box[ 3 ], box[ 4 ], box[ 5 ] };
    for( uint32_t k = 0; k < count; k++ )
    {
        char     name[ 64 ];
        uint32_t hdr[ 3 ];
        f.read( name, 64 );
        f.read( reinterpret_cast< char* >( hdr ), sizeof( hdr ) );
        if( !f || hdr[ 1 ] > 4'000'000 || hdr[ 2 ] > 12'000'000 )
        {
            return std::nullopt;
        }
        name[ 63 ] = '\0';
        VegModelPart p;
        p.texture = name;
        p.flags   = hdr[ 0 ];
        p.v.resize( size_t( hdr[ 1 ] ) * 8 );
        p.i.resize( hdr[ 2 ] );
        f.read( reinterpret_cast< char* >( p.v.data() ), std::streamsize( p.v.size() * sizeof( float ) ) );
        f.read( reinterpret_cast< char* >( p.i.data() ), std::streamsize( p.i.size() * sizeof( uint32_t ) ) );
        if( !f )
        {
            return std::nullopt;
        }
        for( uint32_t idx : p.i )
        {
            if( idx >= hdr[ 1 ] )
            {
                return std::nullopt;
            }
        }
        m.vertexCount += hdr[ 1 ];
        m.indexCount += hdr[ 2 ];
        m.parts.push_back( std::move( p ) );
    }
    return m;
}

struct ModelLibrary
{
    std::filesystem::path                              dataDir;
    std::map< std::string, std::optional< VegModel > > cache;

    const VegModel* Get( const std::string& model, const std::string& variant )
    {
        const std::string key = model + "." + variant;
        auto              it  = cache.find( key );
        if( it == cache.end() )
        {
            auto path = dataDir / "vegetation" / "models" / ( key + ".vegm" );
            auto m    = LoadVegModel( path );
            if( !m )
            {
                RTGL1::debug::Warning( "Vegetation: can't load tree model {}", path.string() );
            }
            else
            {
                m->key = key;
            }
            it = cache.emplace( key, std::move( m ) ).first;
        }
        return it->second ? &*it->second : nullptr;
    }

    std::filesystem::path TexturePath( std::string_view texture ) const
    {
        // "veg/<model>_<texture>" -> vegetation/textures/<model>_<texture>.png
        if( texture.starts_with( "veg/" ) )
        {
            texture.remove_prefix( 4 );
        }
        return dataDir / "vegetation" / "textures" / ( std::string( texture ) + ".png" );
    }
};

const RTGL1::VegetationModelSet* FindSet( const RTGL1::VegetationConfig& c, std::string_view name )
{
    if( name.empty() )
    {
        return nullptr;
    }
    for( const auto& s : c.modelSets )
    {
        if( s.name == name && !s.models.empty() )
        {
            return &s;
        }
    }
    RTGL1::debug::Warning( "Vegetation: unknown or empty model set \"{}\"", name );
    return nullptr;
}

const RTGL1::VegetationModelRef& PickModel( const RTGL1::VegetationModelSet& set, Rng& rng )
{
    float total = 0;
    for( const auto& m : set.models )
    {
        total += std::max( m.weight, 0.0f );
    }
    float x = rng.Next() * total;
    for( const auto& m : set.models )
    {
        x -= std::max( m.weight, 0.0f );
        if( x <= 0 )
        {
            return m;
        }
    }
    return set.models.back();
}

// world-space static triangles, for dropping trees onto the ground and keeping them off walls
struct SceneTris
{
    struct T
    {
        V3    a, b, c;
        float nz;
        float xmin, xmax, ymin, ymax, zmin, zmax;
    };
    std::vector< T > tris;

    explicit SceneTris( std::span< const RTGL1::VegetationSource > sources )
    {
        for( const auto& s : sources )
        {
            const auto& vs = *s.vertices;
            const auto& is = *s.indices;
            for( size_t k = 0; k + 2 < is.size(); k += 3 )
            {
                if( is[ k ] >= vs.size() || is[ k + 1 ] >= vs.size() || is[ k + 2 ] >= vs.size() )
                {
                    continue;
                }
                T t;
                t.a     = TransformPoint( s.transform, vs[ is[ k ] ].position );
                t.b     = TransformPoint( s.transform, vs[ is[ k + 1 ] ].position );
                t.c     = TransformPoint( s.transform, vs[ is[ k + 2 ] ].position );
                V3 n    = Cross( t.b - t.a, t.c - t.a );
                float l = Length( n );
                if( l < 1e-6f )
                {
                    continue;
                }
                t.nz   = n.z / l;
                t.xmin = std::min( { t.a.x, t.b.x, t.c.x } );
                t.xmax = std::max( { t.a.x, t.b.x, t.c.x } );
                t.ymin = std::min( { t.a.y, t.b.y, t.c.y } );
                t.ymax = std::max( { t.a.y, t.b.y, t.c.y } );
                t.zmin = std::min( { t.a.z, t.b.z, t.c.z } );
                t.zmax = std::max( { t.a.z, t.b.z, t.c.z } );
                tris.push_back( t );
            }
        }
    }

    // highest ground surface below (x, y) between zBottom and zTop
    std::optional< float > GroundZ( float x, float y, float zTop, float zBottom ) const
    {
        std::optional< float > best;
        for( const T& t : tris )
        {
            if( std::abs( t.nz ) < 0.3f || x < t.xmin || x > t.xmax || y < t.ymin || y > t.ymax ||
                t.zmin > zTop || t.zmax < zBottom )
            {
                continue;
            }
            const float d = ( t.b.y - t.c.y ) * ( t.a.x - t.c.x ) + ( t.c.x - t.b.x ) * ( t.a.y - t.c.y );
            if( std::abs( d ) < 1e-6f )
            {
                continue;
            }
            const float w0 = ( ( t.b.y - t.c.y ) * ( x - t.c.x ) + ( t.c.x - t.b.x ) * ( y - t.c.y ) ) / d;
            const float w1 = ( ( t.c.y - t.a.y ) * ( x - t.c.x ) + ( t.a.x - t.c.x ) * ( y - t.c.y ) ) / d;
            const float w2 = 1.0f - w0 - w1;
            if( w0 < -1e-4f || w1 < -1e-4f || w2 < -1e-4f )
            {
                continue;
            }
            const float z = w0 * t.a.z + w1 * t.b.z + w2 * t.c.z;
            if( z <= zTop && z >= zBottom && ( !best || z > *best ) )
            {
                best = z;
            }
        }
        return best;
    }

    // horizontal distance from a vertical axis at (x, y) to the nearest steep triangle
    // overlapping [zLow, zHigh], capped at maxDist
    float WallClearance( float x, float y, float zLow, float zHigh, float maxDist ) const
    {
        auto segDist = []( float px, float py, V3 a, V3 b ) {
            const float ex = b.x - a.x, ey = b.y - a.y;
            const float l2 = ex * ex + ey * ey;
            float       t  = l2 > 1e-8f ? std::clamp( ( ( px - a.x ) * ex + ( py - a.y ) * ey ) / l2, 0.0f, 1.0f ) : 0.0f;
            const float dx = a.x + ex * t - px, dy = a.y + ey * t - py;
            return std::sqrt( dx * dx + dy * dy );
        };
        float best = maxDist;
        for( const T& t : tris )
        {
            if( std::abs( t.nz ) > 0.7f || t.zmax < zLow || t.zmin > zHigh || t.xmin > x + best ||
                t.xmax < x - best || t.ymin > y + best || t.ymax < y - best )
            {
                continue;
            }
            best = std::min( { best, segDist( x, y, t.a, t.b ), segDist( x, y, t.b, t.c ), segDist( x, y, t.c, t.a ) } );
        }
        return best;
    }
};

// what's left of the renderer's static vertex / index buffers for model trees
struct Budget
{
    uint64_t vertices = 0;
    uint64_t indices  = 0;
};

// the crown of a model: its leaf vertices' box
struct Crown
{
    V3   center{}, half{ 1, 1, 1 };
    float zmin = 0, zmax = 1;
    bool  valid = false;
};

Crown CrownOf( const VegModel& m )
{
    V3 lo{ 1e30f, 1e30f, 1e30f }, hi{ -1e30f, -1e30f, -1e30f };
    for( const VegModelPart& part : m.parts )
    {
        if( !( part.flags & VEGM_FLAG_FOLIAGE ) )
        {
            continue;
        }
        for( size_t k = 0; k + 7 < part.v.size(); k += 8 )
        {
            lo = { std::min( lo.x, part.v[ k ] ), std::min( lo.y, part.v[ k + 1 ] ), std::min( lo.z, part.v[ k + 2 ] ) };
            hi = { std::max( hi.x, part.v[ k ] ), std::max( hi.y, part.v[ k + 1 ] ), std::max( hi.z, part.v[ k + 2 ] ) };
        }
    }
    Crown c;
    if( hi.x < lo.x )
    {
        return c;
    }
    c.center = ( lo + hi ) * 0.5f;
    c.half   = { std::max( ( hi.x - lo.x ) * 0.5f, 1.0f ),
                 std::max( ( hi.y - lo.y ) * 0.5f, 1.0f ),
                 std::max( ( hi.z - lo.z ) * 0.5f, 1.0f ) };
    c.zmin   = lo.z;
    c.zmax   = hi.z;
    c.valid  = true;
    return c;
}

// appends the parts of a model to a mesh; leaves become a crown (camera only, faked lighting)
// or, with 'proxy', a shadow stand-in
void AppendParts( RTGL1::VegetationModelMesh& mesh,
                  const ModelLibrary&         lib,
                  const VegModel&             m,
                  bool                        crownShading,
                  bool                        proxy )
{
    const Crown crown = CrownOf( m );
    for( const VegModelPart& part : m.parts )
    {
        const bool alpha   = part.flags & VEGM_FLAG_ALPHA;
        const bool foliage = ( part.flags & VEGM_FLAG_FOLIAGE ) && crown.valid;
        if( proxy && !foliage )
        {
            continue;
        }
        const bool crownPart = crownShading && foliage && !alpha && !proxy;
        const auto nv        = uint32_t( part.v.size() / 8 );

        RgMeshPrimitiveFlags flags = alpha ? RG_MESH_PRIMITIVE_ALPHA_TESTED : 0;
        if( proxy )
        {
            flags = RG_MESH_PRIMITIVE_SHADOW_PROXY;
        }
        else if( crownPart )
        {
            flags |= RG_MESH_PRIMITIVE_CANOPY;
        }

        RTGL1::VegetationPrimitive prim{
            .meshName    = "rt_vegm_" + m.key + ( proxy ? "_proxy_" : "_" ) + std::to_string( mesh.parts.size() ),
            .textureName = part.texture,
            .color       = Pack( 1, 1, 1 ),
            .flags       = flags,
            .texturePath = lib.TexturePath( part.texture ),
        };
        prim.vertices.reserve( nv );
        for( uint32_t k = 0; k < nv; k++ )
        {
            const float* f = &part.v[ size_t( k ) * 8 ];
            const V3     p = { f[ 0 ], f[ 1 ], f[ 2 ] };
            V3           n = Normalize( V3{ f[ 3 ], f[ 4 ], f[ 5 ] } );
            float        ao = 1.0f;
            if( crownPart )
            {
                // the crown shades as one soft volume: normals away from its center (a bit of
                // the leaf's own kept), darker deep inside and at the bottom
                const V3    q   = { ( p.x - crown.center.x ) / crown.half.x,
                                    ( p.y - crown.center.y ) / crown.half.y,
                                    ( p.z - crown.center.z ) / crown.half.z };
                const float d   = Length( q );
                const V3    out = d > 1e-3f ? Normalize( V3{ q.x / crown.half.x, q.y / crown.half.y, q.z / crown.half.z } )
                                            : V3{ 0, 0, 1 };
                n               = Normalize( out * 0.8f + n * 0.2f );
                const float h   = std::clamp( ( p.z - crown.zmin ) / std::max( crown.zmax - crown.zmin, 1.0f ), 0.0f, 1.0f );
                ao              = ( 0.3f + 0.7f * Smoothstep( 0.2f, 1.0f, d ) ) * ( 0.6f + 0.4f * std::min( h * 1.6f, 1.0f ) );
            }
            V3 t = Cross( V3{ 0, 0, 1 }, n );
            t    = Length( t ) > 1e-3f ? Normalize( t ) : V3{ 1, 0, 0 };
            auto v = MakeVertex( p, n, t, f[ 6 ], f[ 7 ] );
            v.color = Pack( ao, ao, ao );
            prim.vertices.push_back( v );
        }
        prim.indices = part.i;
        mesh.parts.push_back( std::move( prim ) );
    }
}

// a crown's shadow stand-in: a few low-poly blobs where the leaves are dense, with gaps
// between them (soft, dappled shadows; a few hundred triangles per tree)
void AppendBlobProxy( RTGL1::VegetationModelMesh& mesh, const VegModel& m, float blobScale )
{
    const Crown crown = CrownOf( m );
    if( !crown.valid )
    {
        return;
    }
    const std::string* texture = nullptr;
    // occupancy of a coarse grid over the crown (leaf vertices)
    constexpr int N = 5;
    struct Cell
    {
        V3       sum{};
        uint32_t count = 0;
    };
    std::vector< Cell > cells( N * N * N );
    const V3            lo   = crown.center - crown.half;
    const V3            size = crown.half * 2.0f;
    uint32_t            total = 0;
    for( const VegModelPart& part : m.parts )
    {
        if( !( part.flags & VEGM_FLAG_FOLIAGE ) )
        {
            continue;
        }
        texture = &part.texture;
        for( size_t k = 0; k + 7 < part.v.size(); k += 8 )
        {
            const V3  p  = { part.v[ k ], part.v[ k + 1 ], part.v[ k + 2 ] };
            const int cx = std::clamp( int( ( p.x - lo.x ) / size.x * N ), 0, N - 1 );
            const int cy = std::clamp( int( ( p.y - lo.y ) / size.y * N ), 0, N - 1 );
            const int cz = std::clamp( int( ( p.z - lo.z ) / size.z * N ), 0, N - 1 );
            Cell&     c  = cells[ ( cz * N + cy ) * N + cx ];
            c.sum        = c.sum + p;
            c.count++;
            total++;
        }
    }
    if( total == 0 || !texture )
    {
        return;
    }

    // a unit octahedron subdivided once: 32 triangles
    std::vector< V3 >       sv = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };
    std::vector< uint32_t > si = { 0, 2, 4, 2, 1, 4, 1, 3, 4, 3, 0, 4, 2, 0, 5, 1, 2, 5, 3, 1, 5, 0, 3, 5 };
    {
        std::vector< uint32_t > next;
        std::map< std::pair< uint32_t, uint32_t >, uint32_t > mid;
        auto midpoint = [ & ]( uint32_t a, uint32_t b ) {
            const auto key = std::minmax( a, b );
            auto       it  = mid.find( key );
            if( it != mid.end() )
            {
                return it->second;
            }
            sv.push_back( Normalize( ( sv[ a ] + sv[ b ] ) * 0.5f ) );
            return mid[ key ] = uint32_t( sv.size() - 1 );
        };
        for( size_t t = 0; t + 2 < si.size(); t += 3 )
        {
            const uint32_t a = si[ t ], b = si[ t + 1 ], c = si[ t + 2 ];
            const uint32_t ab = midpoint( a, b ), bc = midpoint( b, c ), ca = midpoint( c, a );
            next.insert( next.end(), { a, ab, ca, ab, b, bc, ca, bc, c, ab, bc, ca } );
        }
        si = std::move( next );
    }

    RTGL1::VegetationPrimitive prim{
        .meshName    = "rt_vegm_" + m.key + "_blobs",
        .textureName = *texture,
        .color       = Pack( 1, 1, 1 ),
        .flags       = RG_MESH_PRIMITIVE_SHADOW_PROXY,
    };
    const V3   cellHalf = size * ( 0.5f / N );
    const auto avg      = float( total ) / float( N * N * N );
    uint32_t   seed     = 0;
    for( const Cell& c : cells )
    {
        seed++;
        // only dense cells; the blob grows with the density, never fills its cell completely
        const float density = float( c.count ) / std::max( avg, 1.0f );
        if( c.count < 8 || density < 0.35f )
        {
            continue;
        }
        const V3    center = c.sum * ( 1.0f / float( c.count ) );
        const float r      = std::clamp( 0.45f + 0.25f * density, 0.45f, 0.95f ) * blobScale;
        Rng         rng( HashU( seed * 2654435761u + uint32_t( total ) ) );
        const auto  first = uint32_t( prim.vertices.size() );
        for( const V3& d : sv )
        {
            const float j = 0.8f + 0.4f * rng.Next(); // lumpy
            const V3    p = { center.x + d.x * cellHalf.x * r * j,
                              center.y + d.y * cellHalf.y * r * j,
                              center.z + d.z * cellHalf.z * r * j };
            prim.vertices.push_back( MakeVertex( p, d, Normalize( Cross( V3{ 0, 0, 1 }, d ) + V3{ 1e-3f, 0, 0 } ),
                                                 p.x * 0.01f, p.z * 0.01f ) );
        }
        for( uint32_t i : si )
        {
            prim.indices.push_back( first + i );
        }
    }
    if( !prim.indices.empty() )
    {
        mesh.parts.push_back( std::move( prim ) );
    }
}

// appends one instance of a model: lowest point at base, rotated around Z, uniformly scaled.
// 'shadowProxy': a low-detail variant whose leaves cast the shadows of the crown (null: the
// model's own leaves stay ordinary geometry)
// the model's geometry, stored once (model space); its index in out.models
std::optional< uint32_t > RegisterModel( Output&             out,
                                         const ModelLibrary& lib,
                                         const VegModel&     m,
                                         const VegModel*     shadowProxy,
                                         bool                blobProxy,
                                         Budget&             budget )
{
    const std::string key = m.key + ( shadowProxy ? "+" + shadowProxy->key : blobProxy ? "+blobs" : "" );
    auto              it  = out.modelIndex.find( key );
    if( it == out.modelIndex.end() )
    {
        const uint32_t nv = m.vertexCount + ( shadowProxy ? shadowProxy->vertexCount : 0 ) + ( blobProxy ? 4000 : 0 );
        const uint32_t ni = m.indexCount + ( shadowProxy ? shadowProxy->indexCount : 0 ) + ( blobProxy ? 16000 : 0 );
        if( nv > budget.vertices || ni > budget.indices )
        {
            return std::nullopt;
        }
        budget.vertices -= nv;
        budget.indices -= ni;

        RTGL1::VegetationModelMesh mesh{ .name = key };
        AppendParts( mesh, lib, m, shadowProxy != nullptr || blobProxy, false );
        if( shadowProxy )
        {
            AppendParts( mesh, lib, *shadowProxy, false, true );
        }
        else if( blobProxy )
        {
            AppendBlobProxy( mesh, m, 1.0f );
        }
        it = out.modelIndex.emplace( key, uint32_t( out.models.size() ) ).first;
        out.models.push_back( std::move( mesh ) );
    }
    return it->second;
}

bool EmitModel( Output&             out,
                const ModelLibrary& lib,
                const VegModel&     m,
                const VegModel*     shadowProxy,
                bool                blobProxy,
                V3                  base,
                float               yaw,
                float               scale,
                Budget&             budget )
{
    // the model's geometry is stored once (model space); each placement is an instance
    const auto index = RegisterModel( out, lib, m, shadowProxy, blobProxy, budget );
    if( !index )
    {
        return false;
    }
    const auto it = out.modelIndex.find( m.key + ( shadowProxy ? "+" + shadowProxy->key : blobProxy ? "+blobs" : "" ) );

    if( out.instances.size() >= MAX_INSTANCED_TLAS_INSTANCES / 4 )
    {
        return false;
    }

    // rotate around Z, scale uniformly, lowest point at base
    const float c = std::cos( yaw ) * scale, s = std::sin( yaw ) * scale;
    out.instances.push_back( RTGL1::VegetationModelInstance{
        .model     = it->second,
        .transform = RgTransform{ {
            { c, -s, 0, base.x },
            { s, c, 0, base.y },
            { 0, 0, scale, base.z - m.lo.z * scale },
        } },
    } );
    return true;
}

const RTGL1::VegetationTreeModel& CatalogEntry( Output& out, uint32_t index, const std::string& name, const VegModel& m )
{
    for( const auto& c : out.treeModels )
    {
        if( c.model == index )
        {
            return c;
        }
    }
    // the trunk: non-foliage vertices in the lowest fifth of the model
    float trunk = 0;
    for( const auto& p : m.parts )
    {
        if( p.flags & VEGM_FLAG_FOLIAGE )
        {
            continue;
        }
        for( size_t v = 0; v + 7 < p.v.size(); v += 8 )
        {
            if( p.v[ v + 2 ] < m.lo.z + m.Height() * 0.2f )
            {
                trunk = std::max( trunk, std::sqrt( p.v[ v ] * p.v[ v ] + p.v[ v + 1 ] * p.v[ v + 1 ] ) );
            }
        }
    }
    out.treeModels.push_back( RTGL1::VegetationTreeModel{
        .name        = name,
        .model       = index,
        .loZ         = m.lo.z,
        .radius      = m.RadiusXY(),
        .height      = m.Height(),
        .trunkRadius = std::clamp( trunk, 4.0f, std::max( 4.0f, m.RadiusXY() * 0.5f ) ),
    } );
    return out.treeModels.back();
}

// a tree at a placement: the model's geometry (once), its instance, the placement with its collider
bool PlaceTree( Output& out, ModelLibrary& lib, const RTGL1::VegetationConfig& config, RTGL1::TreePlacement t, Budget& budget )
{
    const VegModel* m = lib.Get( t.model, config.treeVariant );
    if( !m )
    {
        return false;
    }
    const bool      blobs = config.treeShadowVariant == "blobs";
    const VegModel* proxy = config.treeShadowVariant.empty() || blobs ? nullptr : lib.Get( t.model, config.treeShadowVariant );
    const auto      index = RegisterModel( out, lib, *m, proxy, blobs, budget );
    if( !index || out.instances.size() >= MAX_INSTANCED_TLAS_INSTANCES / 4 )
    {
        return false;
    }
    const RTGL1::VegetationTreeModel& tm = CatalogEntry( out, *index, t.model, *m );
    RTGL1::TreePlacementCollider( tm, t );
    out.instances.push_back( RTGL1::VegetationModelInstance{
        .model     = *index,
        .transform = RTGL1::TreePlacementTransform( tm, t ),
        .tree      = true,
    } );
    out.placements.push_back( std::move( t ) );
    return true;
}

// an editor catalog model: uploaded, not placed
void AddToCatalog( Output& out, ModelLibrary& lib, const RTGL1::VegetationConfig& config, const std::string& name, Budget& budget )
{
    const VegModel* m = lib.Get( name, config.treeVariant );
    if( !m )
    {
        return;
    }
    const bool      blobs = config.treeShadowVariant == "blobs";
    const VegModel* proxy = config.treeShadowVariant.empty() || blobs ? nullptr : lib.Get( name, config.treeShadowVariant );
    if( const auto index = RegisterModel( out, lib, *m, proxy, blobs, budget ) )
    {
        CatalogEntry( out, *index, name, *m );
    }
}

uint32_t TreeSeed( const RTGL1::VegetationTreeSeed& t )
{
    const auto& p = t.home ? *t.home : t.origin;
    return HashU( uint32_t( std::lround( p[ 0 ] ) ) * 73u ^ uint32_t( std::lround( p[ 1 ] ) ) * 19349663u );
}

struct ModelTreeStats
{
    uint32_t placed = 0, duplicates = 0, blocked = 0, budget = 0, shrunk = 0;
};

void GenerateModelTrees( const RTGL1::VegetationConfig&             config,
                         const RTGL1::VegetationModelSet&           set,
                         const RTGL1::VegetationSeeds&              seeds,
                         std::span< const RTGL1::VegetationSource > sources,
                         ModelLibrary&                              lib,
                         Output&                                    out,
                         Budget&                                    budget,
                         ModelTreeStats&                            st )
{
    std::optional< SceneTris > scene;
    if( config.treeSnap )
    {
        scene.emplace( sources );
    }

    // candidates for a tight spot, slimmest first
    std::vector< const RTGL1::VegetationModelRef* > bySize;
    for( const auto& r : set.models )
    {
        if( lib.Get( r.model, config.treeVariant ) )
        {
            bySize.push_back( &r );
        }
    }
    std::ranges::sort( bySize, [ & ]( auto* a, auto* b ) {
        return lib.Get( a->model, config.treeVariant )->RadiusXY() < lib.Get( b->model, config.treeVariant )->RadiusXY();
    } );
    if( bySize.empty() )
    {
        return;
    }

    std::vector< V3 > kept;
    for( const auto& sd : seeds.trees )
    {
        V3             base{ sd.origin[ 0 ], sd.origin[ 1 ], sd.origin[ 2 ] };
        const uint32_t seed = TreeSeed( sd );
        Rng            rng( seed );

        if( scene )
        {
            // the lowest ground under the trunk (centre and around it): on a slope the downhill
            // side must touch too, or the tree hangs in the air there
            std::optional< float > low;
            const float            ring = 10.0f * std::clamp( sd.scale, 0.5f, 3.0f );
            const float            offs[ 5 ][ 2 ] = { { 0, 0 }, { ring, 0 }, { -ring, 0 }, { 0, ring }, { 0, -ring } };
            std::optional< float > centre;
            for( int k = 0; k < 5; k++ )
            {
                auto g = scene->GroundZ( base.x + offs[ k ][ 0 ], base.y + offs[ k ][ 1 ], base.z + 48.0f, base.z - 600.0f );
                if( k == 0 )
                {
                    centre = g;
                }
                if( g && ( !low || *g < *low ) && ( !centre || *centre - *g < 48.0f ) )
                {
                    low = g;
                }
            }
            if( low )
            {
                base.z = *low;
            }
            else
            {
                RTGL1::debug::Info( "Vegetation: no ground under the tree at ({:.0f} {:.0f} {:.0f})", base.x, base.y, base.z );
            }
        }

        const bool dup = std::ranges::any_of( kept, [ & ]( const V3& k ) {
            const float dx = k.x - base.x, dy = k.y - base.y;
            return dx * dx + dy * dy < config.treeMinSpacing * config.treeMinSpacing && std::abs( k.z - base.z ) < 64.0f;
        } );
        if( dup )
        {
            st.duplicates++;
            continue;
        }

        const RTGL1::VegetationModelRef& first = PickModel( set, rng );
        // the small tree entity (cycler_tree, 28 units wide) gets a smaller tree
        const float scale0 = std::clamp( sd.scale, 0.25f, 4.0f ) * ( sd.kind == "cycler_tree" ? 0.75f : 1.0f ) *
                             ( first.scaleMin + ( first.scaleMax - first.scaleMin ) * rng.Next() );
        const float yaw = rng.Next() * 2.0f * std::numbers::pi_v< float >;

        // the picked model at its size, then smaller, then slimmer models
        std::vector< std::pair< const RTGL1::VegetationModelRef*, float > > tries;
        for( float f : { 1.0f, 0.8f, 0.65f } )
        {
            tries.emplace_back( &first, scale0 * f );
        }
        for( auto* r : bySize )
        {
            if( r != &first )
            {
                for( float f : { 1.0f, 0.75f } )
                {
                    tries.emplace_back( r, scale0 * f );
                }
            }
        }

        // the first try that clears the walls; if none does, the smallest (the entity's collision
        // is there either way: a tree that doesn't quite fit beats an invisible obstacle)
        size_t pick = SIZE_MAX, last = SIZE_MAX;
        for( size_t k = 0; k < tries.size(); k++ )
        {
            const VegModel* m = lib.Get( tries[ k ].first->model, config.treeVariant );
            if( !m )
            {
                continue;
            }
            last           = k;
            const float sc = tries[ k ].second;
            if( scene )
            {
                const float r   = m->RadiusXY() * sc;
                const float clr = scene->WallClearance( base.x, base.y, base.z + 48.0f, base.z + m->Height() * sc, r );
                if( clr < r * 0.7f )
                {
                    continue;
                }
            }
            pick = k;
            break;
        }
        if( pick == SIZE_MAX )
        {
            pick = last;
            st.blocked += pick != SIZE_MAX ? 1 : 0;
        }
        if( pick == SIZE_MAX )
        {
            continue;
        }
        const RTGL1::TreePlacement t = {
            .model = tries[ pick ].first->model,
            .p     = { base.x, base.y, base.z },
            .yaw   = yaw * 180.0f / std::numbers::pi_v< float >,
            .scale = tries[ pick ].second,
        };
        if( !PlaceTree( out, lib, config, t, budget ) )
        {
            st.budget++;
            continue;
        }
        st.placed++;
        st.shrunk += pick > 0 ? 1 : 0;
        kept.push_back( base );
    }
}

// Faceted low-poly conifer: a prism trunk and stacked jagged cones
void AddConifer( Output&            out,
                 V3                 base,
                 float              H,
                 uint32_t           seed,
                 const std::string* foliageTex,
                 const std::string* barkTex,
                 float              foliageStart = 0.16f,
                 const char*        group        = "" )
{
    Rng rng( seed );

    const RgColor4DPacked32 foliageTints[] = {
        Pack( 0.42f, 0.55f, 0.40f ),
        Pack( 0.36f, 0.50f, 0.38f ),
        Pack( 0.47f, 0.56f, 0.38f ),
    };
    const uint32_t tint = std::min( uint32_t( rng.Next() * 3.0f ), 2u );

    const float uvPerUnit = 1.0f / 128.0f;

    auto tri = [ & ]( RTGL1::VegetationPrimitive& p, V3 a, V3 b, V3 c, float ua, float va, float ub, float vb, float uc, float vc ) {
        const V3       n     = Normalize( Cross( b - a, c - a ) );
        const V3       t     = Normalize( b - a );
        const uint32_t first = uint32_t( p.vertices.size() );
        p.vertices.push_back( MakeVertex( a, n, t, ua, va ) );
        p.vertices.push_back( MakeVertex( b, n, t, ub, vb ) );
        p.vertices.push_back( MakeVertex( c, n, t, uc, vc ) );
        p.indices.insert( p.indices.end(), { first, first + 1, first + 2 } );
    };

    // trunk
    {
        const float rt   = H * ( 0.018f + 0.008f * rng.Next() );
        const float top  = H * 0.55f;
        const int   K    = 5;
        auto&       prim = out.Get( std::string( group ) + "bark", barkTex ? *barkTex : std::string{}, Pack( 0.55f, 0.45f, 0.38f ), K * 6 );
        const float a0   = rng.Next() * 6.283f;
        for( int k = 0; k < K; k++ )
        {
            const float a = a0 + 6.283f * float( k ) / K, b = a0 + 6.283f * float( k + 1 ) / K;
            const V3    pa{ std::cos( a ) * rt, std::sin( a ) * rt, 0 }, pb{ std::cos( b ) * rt, std::sin( b ) * rt, 0 };
            const V3    lo{ 0, 0, -24.0f }, hi{ 0, 0, top };
            const float u0 = float( k ) / K, u1 = float( k + 1 ) / K;
            const float v1 = ( top + 24.0f ) * uvPerUnit;
            tri( prim, base + pa + lo, base + pb + lo, base + pb + hi, u0, v1, u1, v1, u1, 0 );
            tri( prim, base + pa + lo, base + pb + hi, base + pa + hi, u0, v1, u1, 0, u0, 0 );
        }
    }

    // foliage tiers
    const int tiers = 5 + int( rng.Next() * 2.5f );
    auto&     prim  = out.Get( std::string( group ) + "needles_" + std::to_string( tint ),
                          foliageTex ? *foliageTex : std::string{},
                          foliageTints[ tint ],
                          uint32_t( tiers ) * 7 * 6 );
    // the part of each cone hidden under the next tier: darker, as baked-in occlusion
    const RgColor4DPacked32 shadeTints[] = {
        Pack( 0.21f, 0.28f, 0.20f ),
        Pack( 0.18f, 0.25f, 0.19f ),
        Pack( 0.24f, 0.28f, 0.19f ),
    };
    auto& shade_prim = out.Get( std::string( group ) + "needles_shade_" + std::to_string( tint ),
                                foliageTex ? *foliageTex : std::string{},
                                shadeTints[ tint ],
                                uint32_t( tiers ) * 7 * 3 );
    // undersides: dark, in place of the self-occlusion the backdrop band doesn't trace
    auto& under_prim = out.Get( std::string( group ) + "needles_under",
                                foliageTex ? *foliageTex : std::string{},
                                Pack( 0.16f, 0.22f, 0.17f ),
                                uint32_t( tiers ) * 7 * 3 );
    for( int i = 0; i < tiers; i++ )
    {
        const float f      = float( i ) / float( tiers );
        const float hb     = H * ( foliageStart + ( 0.9f - foliageStart ) * f );
        const float apex   = std::min( hb + H * ( 0.30f - 0.08f * f ), H );
        const float R      = H * ( 0.27f - 0.21f * f ) * ( 0.85f + 0.3f * rng.Next() );
        const int   K      = 7;
        const float a0     = rng.Next() * 6.283f;
        const V3    lean{ ( rng.Next() - 0.5f ) * R * 0.15f, ( rng.Next() - 0.5f ) * R * 0.15f, 0 };

        V3    rim[ K ];
        float rimU[ K ];
        for( int k = 0; k < K; k++ )
        {
            const float a  = a0 + 6.283f * ( float( k ) + ( rng.Next() - 0.5f ) * 0.35f ) / K;
            const float rr = R * ( ( k & 1 ) ? 0.78f : 1.0f ) * ( 0.9f + 0.2f * rng.Next() );
            const float dz = -H * ( 0.03f + 0.04f * rng.Next() ) * ( ( k & 1 ) ? 0.5f : 1.0f );
            rim[ k ]       = base + lean + V3{ std::cos( a ) * rr, std::sin( a ) * rr, hb + dz };
            rimU[ k ]      = float( k ) * R * 0.9f * uvPerUnit;
        }
        const V3    top    = base + V3{ 0, 0, apex };
        const V3    under  = base + lean * 0.5f + V3{ 0, 0, hb + H * 0.05f };
        const float slopeV = Length( top - rim[ 0 ] ) * uvPerUnit;
        for( int k = 0; k < K; k++ )
        {
            const int   k1 = ( k + 1 ) % K;
            const float u1 = rimU[ k ] + R * 0.9f * uvPerUnit;
            const bool  last = i == tiers - 1;
            const float m    = 0.45f;
            const V3    mk = rim[ k ] + ( top - rim[ k ] ) * m, mk1 = rim[ k1 ] + ( top - rim[ k1 ] ) * m;
            const float vm = slopeV * ( 1.0f - m );
            tri( prim, rim[ k ], rim[ k1 ], mk1, rimU[ k ], slopeV, u1, slopeV, u1, vm );
            tri( prim, rim[ k ], mk1, mk, rimU[ k ], slopeV, u1, vm, rimU[ k ], vm );
            tri( last ? prim : shade_prim, mk, mk1, top, rimU[ k ], vm, u1, vm, 0.5f * ( rimU[ k ] + u1 ), 0 );
            tri( under_prim, rim[ k1 ], rim[ k ], under, u1, slopeV, rimU[ k ], slopeV, 0.5f * ( rimU[ k ] + u1 ), slopeV * 0.6f );
        }
    }
}

// Faceted low-poly broadleaf tree: a trunk with two limbs and a crown of lumpy blobs
void AddBroadleaf( Output&            out,
                   V3                 base,
                   float              H,
                   uint32_t           seed,
                   const std::string* foliageTex,
                   const std::string* barkTex )
{
    Rng rng( seed );

    const RgColor4DPacked32 tints[] = {
        Pack( 0.50f, 0.60f, 0.36f ),
        Pack( 0.58f, 0.62f, 0.34f ),
        Pack( 0.44f, 0.56f, 0.36f ),
    };
    const uint32_t tint      = std::min( uint32_t( rng.Next() * 3.0f ), 2u );
    const float    uvPerUnit = 1.0f / 128.0f;

    auto tri = [ & ]( RTGL1::VegetationPrimitive& p, V3 a, V3 b, V3 c, float ua, float va, float ub, float vb, float uc, float vc ) {
        const V3       n     = Normalize( Cross( b - a, c - a ) );
        const V3       t     = Normalize( b - a );
        const uint32_t first = uint32_t( p.vertices.size() );
        p.vertices.push_back( MakeVertex( a, n, t, ua, va ) );
        p.vertices.push_back( MakeVertex( b, n, t, ub, vb ) );
        p.vertices.push_back( MakeVertex( c, n, t, uc, vc ) );
        p.indices.insert( p.indices.end(), { first, first + 1, first + 2 } );
    };

    auto& bark = out.Get( "bark", barkTex ? *barkTex : std::string{}, Pack( 0.55f, 0.45f, 0.38f ), 6 * 5 * 3 );
    auto limb  = [ & ]( V3 a, V3 b, float ra, float rb ) {
        const V3  ax = Normalize( b - a );
        const V3  s0 = Normalize( std::abs( ax.z ) < 0.9f ? Cross( ax, V3{ 0, 0, 1 } ) : Cross( ax, V3{ 1, 0, 0 } ) );
        const V3  s1 = Cross( ax, s0 );
        const int K  = 5;
        for( int k = 0; k < K; k++ )
        {
            const float p0 = 6.283f * float( k ) / K, p1 = 6.283f * float( k + 1 ) / K;
            const V3    d0 = s0 * std::cos( p0 ) + s1 * std::sin( p0 ), d1 = s0 * std::cos( p1 ) + s1 * std::sin( p1 );
            const float u0 = float( k ) / K, u1 = float( k + 1 ) / K, v = Length( b - a ) * uvPerUnit;
            tri( bark, a + d0 * ra, a + d1 * ra, b + d1 * rb, u0, v, u1, v, u1, 0 );
            tri( bark, a + d0 * ra, b + d1 * rb, b + d0 * rb, u0, v, u1, 0, u0, 0 );
        }
    };

    const float rt     = H * ( 0.028f + 0.01f * rng.Next() );
    const V3    trunkT = base + V3{ ( rng.Next() - 0.5f ) * H * 0.06f, ( rng.Next() - 0.5f ) * H * 0.06f, H * 0.55f };
    limb( base - V3{ 0, 0, 24 }, trunkT, rt, rt * 0.6f );
    for( int i = 0; i < 2; i++ )
    {
        const float a = rng.Next() * 6.283f;
        const V3    s = base + ( trunkT - base ) * ( 0.55f + 0.2f * rng.Next() );
        const V3    e = s + V3{ std::cos( a ) * H * 0.18f, std::sin( a ) * H * 0.18f, H * 0.16f };
        limb( s, e, rt * 0.45f, rt * 0.25f );
    }

    // icosahedron
    const float t = 1.618034f;
    const V3    ico[ 12 ] = { { -1, t, 0 }, { 1, t, 0 }, { -1, -t, 0 }, { 1, -t, 0 }, { 0, -1, t }, { 0, 1, t },
                              { 0, -1, -t }, { 0, 1, -t }, { t, 0, -1 }, { t, 0, 1 }, { -t, 0, -1 }, { -t, 0, 1 } };
    const int   faces[ 20 ][ 3 ] = { { 0, 11, 5 }, { 0, 5, 1 }, { 0, 1, 7 }, { 0, 7, 10 }, { 0, 10, 11 },
                                     { 1, 5, 9 }, { 5, 11, 4 }, { 11, 10, 2 }, { 10, 7, 6 }, { 7, 1, 8 },
                                     { 3, 9, 4 }, { 3, 4, 2 }, { 3, 2, 6 }, { 3, 6, 8 }, { 3, 8, 9 },
                                     { 4, 9, 5 }, { 2, 4, 11 }, { 6, 2, 10 }, { 8, 6, 7 }, { 9, 8, 1 } };

    const int blobs = 4 + int( rng.Next() * 3.0f );
    auto&     leaves =
        out.Get( "leaves_" + std::to_string( tint ), foliageTex ? *foliageTex : std::string{}, tints[ tint ], uint32_t( blobs ) * 60 );
    for( int b = 0; b < blobs; b++ )
    {
        const float a = rng.Next() * 6.283f;
        const float r = b == 0 ? 0.0f : H * ( 0.10f + 0.10f * rng.Next() );
        const V3    c = trunkT + V3{ std::cos( a ) * r, std::sin( a ) * r, H * ( ( b == 0 ? 0.12f : 0.0f ) + 0.1f * ( rng.Next() - 0.3f ) ) };
        const float R = H * ( b == 0 ? 0.24f : 0.15f + 0.07f * rng.Next() );
        V3          v[ 12 ];
        for( int k = 0; k < 12; k++ )
        {
            const V3 d = Normalize( ico[ k ] );
            v[ k ]     = c + V3{ d.x * R * ( 0.8f + 0.4f * rng.Next() ), d.y * R * ( 0.8f + 0.4f * rng.Next() ), d.z * R * 0.75f * ( 0.8f + 0.4f * rng.Next() ) };
        }
        for( const auto& f : faces )
        {
            const float uvs = R * uvPerUnit;
            tri( leaves, v[ f[ 0 ] ], v[ f[ 1 ] ], v[ f[ 2 ] ], 0, 0, uvs, 0, 0.5f * uvs, uvs );
        }
    }
}

void GenerateTrees( const RTGL1::VegetationConfig&             config,
                    const RTGL1::VegetationMapSettings*        ms,
                    const RTGL1::VegetationSeeds&              seeds,
                    std::span< const RTGL1::VegetationSource > sources,
                    Output&                                    out,
                    uint32_t&                                  outTrees,
                    ModelLibrary&                              lib,
                    Budget&                                    budget,
                    ModelTreeStats&                            st )
{
    if( const auto* set = FindSet( config, ms && ms->treeSet ? *ms->treeSet : config.treeSet ) )
    {
        GenerateModelTrees( config, *set, seeds, sources, lib, out, budget, st );
        outTrees = st.placed;
        return;
    }

    const std::string* foliage = FindTexture( sources, config.forestFoliageTextures );
    const std::string* bark    = FindTexture( sources, config.forestBarkTextures );
    const std::string  style   = ms && ms->treeStyle ? *ms->treeStyle : config.treeStyle;

    uint32_t i = 0;
    for( const auto& s : seeds.trees )
    {
        i++;
        const V3       base{ s.origin[ 0 ], s.origin[ 1 ], s.origin[ 2 ] };
        const uint32_t seed = TreeSeed( s );
        Rng            rng( seed );
        const float    H = config.treeHeight * std::clamp( s.scale, 0.25f, 4.0f ) * ( 0.85f + 0.3f * rng.Next() );
        const bool     conifer =
            style == "conifer" || ( style != "broadleaf" && rng.Next() < 0.6f );
        if( conifer )
        {
            // first branches above the player's head
            AddConifer( out, base, H, seed, foliage, bark, std::max( 0.16f, 96.0f / H ) );
        }
        else
        {
            AddBroadleaf( out, base, H * 0.8f, seed, foliage, bark );
        }
        outTrees++;
    }
}

// leafy bulges sticking out of a flat tree-card wall (toward -n, the playable side):
// squashed, jittered half-ellipsoids that give the card some depth and a broken silhouette
void AddWallClumps( Output&                       out,
                    V3                            n,
                    V3                            side,
                    float                         plane,
                    float                         amin,
                    float                         amax,
                    float                         zmin,
                    float                         wallH,
                    const RTGL1::VegetationConfig& config,
                    const std::string&            foliageTex,
                    uint32_t                      wallIndex )
{
    const RgColor4DPacked32 tints[] = {
        Pack( 0.30f, 0.40f, 0.29f ),
        Pack( 0.26f, 0.36f, 0.27f ),
        Pack( 0.34f, 0.40f, 0.27f ),
    };
    Rng         rng( HashU( wallIndex * 4421u + 17u ) );
    const float len   = amax - amin;
    const auto  count = uint32_t( std::max( 0.0f, len / 100.0f * config.forestClumps ) + rng.Next() );
    const float S     = std::max( config.forestClumpSize, 0.1f );
    const int   LON = 8, LAT = 4;

    for( uint32_t c = 0; c < count; c++ )
    {
        const float rx = ( 20.0f + 30.0f * rng.Next() ) * S;          // along the wall
        const float ry = ( 10.0f + 16.0f * rng.Next() ) * S;          // toward the player
        const float rz = ( 16.0f + 22.0f * rng.Next() ) * S;          // up
        const float a  = amin + rx * 0.5f + ( len - rx ) * rng.Next();
        const float z  = zmin + wallH * ( 0.25f + 0.6f * rng.Next() );
        if( len < rx || z - rz < zmin + 40.0f )
        {
            continue;
        }
        // center slightly behind the card: 50..90% of the bulge shows
        const V3 center = side * a + n * ( plane + ry * ( 0.1f + 0.4f * rng.Next() ) ) + V3{ 0, 0, z };

        auto& prim = out.Get( "band_clump_" + std::to_string( c % 3 ), foliageTex, tints[ c % 3 ], LON * LAT * 6 );
        const uint32_t first = uint32_t( prim.vertices.size() );
        // jitter per vertex, shared between the ring and its wrap-around copy
        float jit[ LAT + 1 ][ LON ];
        for( auto& row : jit )
        {
            for( float& j : row )
            {
                j = 0.75f + 0.45f * rng.Next();
            }
        }
        for( int i = 0; i <= LAT; i++ )
        {
            // only the half facing the player: theta from -90 (down) to +90 (up) on the -n hemisphere
            const float th = -1.5708f + 3.1416f * float( i ) / LAT;
            for( int k = 0; k <= LON; k++ )
            {
                const float ph = 3.1416f * float( k ) / LON;     // 0..pi: from +side through -n to -side
                const float j  = ( i == 0 || i == LAT ) ? 1.0f : jit[ i ][ k % LON ];
                const V3    e{ std::cos( ph ) * std::cos( th ), std::sin( ph ) * std::cos( th ), std::sin( th ) };
                const V3    off = side * ( e.x * rx * j ) - n * ( e.y * ry * j ) + V3{ 0, 0, e.z * rz * j };
                const V3    p   = center + off;
                const V3    nrm = Normalize( side * ( e.x / rx ) - n * ( e.y / ry ) + V3{ 0, 0, e.z / rz } );
                V3          t   = Cross( V3{ 0, 0, 1 }, nrm );
                t               = Length( t ) > 1e-3f ? Normalize( t ) : side;
                prim.vertices.push_back( MakeVertex( p, nrm, t, Dot( p, side ) / 128.0f, -p.z / 128.0f ) );
            }
        }
        for( int i = 0; i < LAT; i++ )
        {
            for( int k = 0; k < LON; k++ )
            {
                const uint32_t v00 = first + uint32_t( i * ( LON + 1 ) + k ), v01 = v00 + 1;
                const uint32_t v10 = v00 + uint32_t( LON + 1 ), v11 = v10 + 1;
                // facing -n (outward): same winding convention as the conifers' outer faces
                // both windings: the bulge is seen from the playable side only, but cheap enough not to care which way it faces
                prim.indices.insert( prim.indices.end(), { v00, v11, v10, v00, v01, v11, v00, v10, v11, v00, v11, v01 } );
            }
        }
    }
}

void GenerateForest( const RTGL1::VegetationConfig&             config,
                     const RTGL1::VegetationMapSettings*        ms,
                     const RTGL1::VegetationSeeds&              seeds,
                     std::span< const RTGL1::VegetationSource > sources,
                     Output&                                    out,
                     uint32_t&                                  outTrees,
                     ModelLibrary&                              lib,
                     Budget&                                    budget,
                     ModelTreeStats&                            st,
                     const RTGL1::TreesFile*                    treesFile,
                     std::vector< RTGL1::BandTree >&            band,
                     uint32_t&                                  erased )
{
    const auto* set = FindSet( config, ms && ms->forestSet ? *ms->forestSet : config.forestSet );

    const std::string* foliage = FindTexture( sources, config.forestFoliageTextures );
    const std::string* bark    = FindTexture( sources, config.forestBarkTextures );

    uint32_t trees = 0;
    uint32_t wi    = 0;
    for( const auto& w : seeds.forestWalls )
    {
        wi++;
        if( w.p.size() < 3 || ( w.noBand && !w.ghost ) )
        {
            continue;
        }
        out.mover = w.mover;

        V3    n, side;
        float amin, amax, zmin, zmax, plane;
        auto  measure = [ & ]( const std::vector< std::array< float, 3 > >& polygon, const std::array< float, 3 >& normal ) {
            n    = Normalize( { normal[ 0 ], normal[ 1 ], 0 } );
            side = { n.y, -n.x, 0 };
            amin = FLT_MAX, amax = -FLT_MAX, zmin = FLT_MAX, zmax = -FLT_MAX, plane = 0;
            for( const auto& p : polygon )
            {
                const V3 v{ p[ 0 ], p[ 1 ], p[ 2 ] };
                amin = std::min( amin, Dot( v, side ) );
                amax = std::max( amax, Dot( v, side ) );
                zmin = std::min( zmin, v.z );
                zmax = std::max( zmax, v.z );
                plane += Dot( v, n ) / float( polygon.size() );
            }
        };
        const bool    isMoved = !w.homeP.empty();
        const Placing to( w.turned, w.moved );
        measure( isMoved ? w.homeP : w.p, isMoved ? w.homeN : w.n );
        const float wallH = zmax - zmin;
        if( amax - amin < 16.0f || wallH < 64.0f )
        {
            continue;
        }

        Rng         rng( HashU( wi * 7177u + uint32_t( std::lround( amin ) ) * 31u ) );
        const float spacing = std::max( ms && ms->forestSpacing ? *ms->forestSpacing : config.forestSpacing, 16.0f );
        uint32_t row = 0;
        for( float d = 24.0f; d < config.forestDepth; d += spacing * 0.75f, row++ )
        {
            for( float a = amin + spacing * 0.3f * rng.Next(); a < amax; a += spacing * ( 0.7f + 0.6f * rng.Next() ) )
            {
                float dd = d + ( rng.Next() - 0.5f ) * spacing * 0.6f;
                // back rows taller, so the forest steps up behind the wall
                const float H = wallH * w.heightScale * config.forestHeight * ( 0.8f + 0.45f * rng.Next() ) *
                                ( 1.0f + 0.35f * ( dd / std::max( config.forestDepth, 1.0f ) ) );
                // crowns (up to ~0.31 H wide) stay behind the card
                dd            = std::max( dd, config.forestOffset + 0.32f * H );
                V3 base       = side * a + n * ( plane + dd ) + V3{ 0, 0, zmin - 4.0f };
                if( isMoved )
                {
                    std::array< float, 3 > at{ base.x, base.y, base.z };
                    to.Move( at );
                    base = { at[ 0 ], at[ 1 ], at[ 2 ] };
                }
                if( w.ghost )
                {
                    trees++;
                    continue;
                }
                // removed in the editor (the random sequence still runs, so the rest stay put)
                if( treesFile )
                {
                    bool gone = false;
                    for( const auto& e : treesFile->forestErase )
                    {
                        const float dx = base.x - e[ 0 ], dy = base.y - e[ 1 ];
                        if( dx * dx + dy * dy <= e[ 2 ] * e[ 2 ] )
                        {
                            gone = true;
                            break;
                        }
                    }
                    if( gone )
                    {
                        erased++;
                        trees++;
                        continue;
                    }
                }
                band.push_back( RTGL1::BandTree{ .p = { base.x, base.y, base.z }, .h = H, .r = 0.31f * H, .seed = HashU( wi * 977u + trees * 131u ), .mover = w.mover } );
                bool modelPlaced = false;
                if( set && row < config.forestModelRows && w.mover < 0 )
                {
                    Rng         mr( HashU( wi * 977u + trees * 131u ) );
                    const auto& ref = PickModel( *set, mr );
                    if( const VegModel* m = lib.Get( ref.model, config.forestVariant ) )
                    {
                        const float sc = std::clamp( H / m->Height(), 0.3f, 3.0f );
                        modelPlaced =
                            EmitModel( out, lib, *m, nullptr, false, base, mr.Next() * 2.0f * std::numbers::pi_v< float >, sc, budget );
                        st.budget += modelPlaced ? 0 : 1;
                    }
                }
                if( !modelPlaced )
                {
                    // procedural conifers are cheap: they fill in when the model budget is spent
                    AddConifer( out, base, H, HashU( wi * 977u + trees * 131u ), foliage, bark, 0.16f, "band_" );
                }
                trees++;
            }
        }

        if( config.forestClumps > 0 && foliage && !w.ghost )
        {
            measure( w.p, w.n );
            AddWallClumps( out, n, side, plane, amin, amax, zmin, wallH, config, *foliage, wi );
        }
    }
    out.mover = -1;
    outTrees += trees;
}
}

std::string RTGL1::VegetationTextureBaseName( std::string_view name )
{
    const size_t slash = name.find_last_of( "/\\" );
    if( slash != std::string_view::npos )
    {
        name = name.substr( slash + 1 );
    }
    const size_t dot = name.find( '.' );
    if( dot != std::string_view::npos )
    {
        name = name.substr( 0, dot );
    }
    // the label of a part of a joined map, see UnlabeledTextureName
    if( const size_t at = name.rfind( '@' ); at != std::string_view::npos && at > 0 )
    {
        name = name.substr( 0, at );
    }
    std::string r( name );
    std::ranges::transform( r, r.begin(), []( unsigned char ch ) { return char( std::tolower( ch ) ); } );
    return r;
}

RTGL1::VegetationResult RTGL1::GenerateVegetation( const VegetationConfig&             config,
                                                                     std::string_view                    mapName,
                                                                     std::span< const VegetationSource > sources,
                                                                     const VegetationSeeds*              seeds,
                                                                     std::span< const VegetationRegion > regions,
                                                                     const RgFloat3D&                    worldUp,
                                                                     const std::filesystem::path&        dataDir,
                                                                     std::span< const std::optional< TreesFile > > treesFiles,
                                                                     const GroundGrid*                   ground,
                                                                     std::span< const PlacedTree >       placed )
{
    using clock      = std::chrono::steady_clock;
    const auto start = clock::now();

    const VegetationMapSettings* ms = FindMap( config, mapName );
    const V3 up = Normalize( { worldUp.data[ 0 ], worldUp.data[ 1 ], worldUp.data[ 2 ] } );

    Output   out;
    uint32_t grassBlades = 0;
    if( config.grass && !( ms && ms->grass && !*ms->grass ) )
    {
        GenerateGrass( config, ms, sources, up, out, grassBlades, ground, seeds, regions.size() > 1 );
    }

    // the room that the grass around the camera takes (ASManager::SetGrass)
    uint64_t streamed = 0;
    for( const auto& [ key, p ] : out.patches )
    {
        streamed += p.blades.size();
    }
    streamed = std::min< uint64_t >( streamed, config.grassMaxBlades ) * 3;

    ModelLibrary lib{ .dataDir = dataDir };

    // model trees may use what the map and the grass leave of the static buffers (with a margin),
    // and no more than modelVertexBudget vertices: overflowing them aborts the map load
    Budget budget;
    {
        uint64_t usedV = streamed, usedI = streamed;
        for( const auto& s : sources )
        {
            usedV += s.vertices->size();
            usedI += s.indices->size();
        }
        for( const auto& [ key, list ] : out.byKey )
        {
            for( const auto& p : list )
            {
                usedV += p.vertices.size();
                usedI += p.indices.size();
            }
        }
        const uint64_t maxV = uint64_t( MAX_STATIC_VERTEX_COUNT ) * 9 / 10;
        const uint64_t maxI = uint64_t( MAX_INDEXED_PRIMITIVE_COUNT ) * 3 * 9 / 10;
        budget.vertices     = std::min< uint64_t >( config.modelVertexBudget, maxV > usedV ? maxV - usedV : 0 );
        budget.indices      = maxI > usedI ? maxI - usedI : 0;
    }
    ModelTreeStats treeStats, forestStats;

    // placed trees first: they get the model budget before the background bands. The trees
    // file if there is one, else generated at the BSP's tree entities
    uint32_t entityTrees = 0;
    auto treesOf = [ & ]( size_t r ) { return r < treesFiles.size() && treesFiles[ r ] ? &*treesFiles[ r ] : nullptr; };
    bool anyTreesFile = false;
    std::vector< size_t > treesUntil, bandUntil; // the number of trees after each region, for the list below
    for( size_t r = 0; r < regions.size(); r++ )
    {
        const VegetationMapSettings* rs = FindMap( config, regions[ r ].map );
        if( r > 0 )
        {
            treesUntil.push_back( out.placements.size() );
        }
        if( regions[ r ].grassOnly )
        {
            continue;
        }
        if( const TreesFile* treesFile = treesOf( r ) )
        {
            anyTreesFile = true;
            for( const TreePlacement& t : treesFile->trees )
            {
                if( PlaceTree( out, lib, config, t, budget ) )
                {
                    entityTrees++;
                }
                else
                {
                    treeStats.budget++;
                }
            }
        }
        else if( regions[ r ].seeds && config.trees && !( rs && rs->trees && !*rs->trees ) )
        {
            GenerateTrees( config, rs, *regions[ r ].seeds, sources, out, entityTrees, lib, budget, treeStats );
        }
    }
    treesUntil.push_back( out.placements.size() );
    uint32_t                       forestTrees = 0, bandErased = 0;
    std::vector< RTGL1::BandTree > bandTrees;
    if( !placed.empty() )
    {
        const std::string* foliage = FindTexture( sources, config.forestFoliageTextures );
        const std::string* bark    = FindTexture( sources, config.forestBarkTextures );
        for( const PlacedTree& t : placed )
        {
            const V3 base{ t.p[ 0 ], t.p[ 1 ], t.p[ 2 ] };
            if( t.kind == "conifer" )
            {
                AddConifer( out, base, t.tall, t.seed, foliage, bark, 0.16f, "band_" );
                forestTrees++;
            }
            else if( t.kind == "broadleaf" )
            {
                AddBroadleaf( out, base, t.tall, t.seed, foliage, bark );
                forestTrees++;
            }
            else if( PlaceTree( out, lib, config, TreePlacement{ .model = t.kind, .p = t.p, .yaw = t.yaw, .scale = t.scale }, budget ) )
            {
                entityTrees++;
            }
            else
            {
                treeStats.budget++;
            }
        }
    }
    for( size_t r = 0; r < regions.size(); r++ )
    {
        const VegetationMapSettings* rs = FindMap( config, regions[ r ].map );
        if( regions[ r ].seeds && !regions[ r ].grassOnly && config.forest && !( rs && rs->forest && !*rs->forest ) )
        {
            GenerateForest( config, rs, *regions[ r ].seeds, sources, out, forestTrees, lib, budget, forestStats, treesOf( r ), bandTrees, bandErased );
        }
        bandUntil.push_back( bandTrees.size() );
    }

    // for tools/trees.py, which makes objects of them
    if( const char* path = std::getenv( "RTGL1_TREES_DUMP" ) )
    {
        if( FILE* f = std::fopen( path, "w" ) )
        {
            // the first number of a list that is larger than k
            auto regionOf = [ & ]( const std::vector< size_t >& until, size_t k ) {
                const size_t r = size_t( std::ranges::upper_bound( until, k ) - until.begin() );
                return r < regions.size() ? regions[ r ].map.c_str() : "?";
            };
            for( const auto& t : bandTrees )
            {
                std::fprintf( f, "%s conifer %.3f %.3f %.3f 0 1 %.3f %u %d 0 0\n", regionOf( bandUntil, size_t( &t - bandTrees.data() ) ), t.p[ 0 ], t.p[ 1 ], t.p[ 2 ], t.h, t.seed, t.mover );
            }
            for( const auto& t : out.placements )
            {
                float tall = 0;
                for( const auto& m : out.treeModels )
                {
                    tall = m.name == t.model ? m.height * t.scale : tall;
                }
                std::fprintf( f, "%s %s %.3f %.3f %.3f %.3f %.5f %.3f 0 -1 %.2f %.2f\n", regionOf( treesUntil, size_t( &t - out.placements.data() ) ), t.model.c_str(), t.p[ 0 ], t.p[ 1 ], t.p[ 2 ], t.yaw, t.scale, tall, t.r, t.h );
            }
            std::fclose( f );
        }
    }

    // the editor's catalog: the map's sets, then the configured ones, while the budget lasts. After the forest,
    // whose trees without a model are plain geometry and need room, too
    {
        uint64_t usedV = streamed, usedI = streamed;
        for( const auto& s : sources )
        {
            usedV += s.vertices->size();
            usedI += s.indices->size();
        }
        for( const auto& [ key, list ] : out.byKey )
        {
            for( const auto& p : list )
            {
                usedV += p.vertices.size();
                usedI += p.indices.size();
            }
        }
        for( const auto& m : out.models )
        {
            for( const auto& p : m.parts )
            {
                usedV += p.vertices.size();
                usedI += p.indices.size();
            }
        }
        const uint64_t maxV = uint64_t( MAX_STATIC_VERTEX_COUNT ) * 9 / 10;
        const uint64_t maxI = uint64_t( MAX_INDEXED_PRIMITIVE_COUNT ) * 3 * 9 / 10;
        budget.vertices     = std::min< uint64_t >( budget.vertices, maxV > usedV ? maxV - usedV : 0 );
        budget.indices      = std::min< uint64_t >( budget.indices, maxI > usedI ? maxI - usedI : 0 );
        std::vector< std::string > sets;
        for( const auto& r : regions )
        {
            const VegetationMapSettings* rs = FindMap( config, r.map );
            sets.push_back( rs && rs->treeSet ? *rs->treeSet : config.treeSet );
        }
        sets.insert( sets.end(), config.editorSets.begin(), config.editorSets.end() );
        for( const std::string& name : sets )
        {
            for( const auto& s : config.modelSets )
            {
                if( s.name == name )
                {
                    for( const auto& r : s.models )
                    {
                        AddToCatalog( out, lib, config, r.model, budget );
                    }
                }
            }
        }
    }

    if( treeStats.duplicates + treeStats.blocked + treeStats.budget + treeStats.shrunk + forestStats.budget > 0 )
    {
        debug::Info( "{}: Vegetation trees: {} near-duplicates skipped, {} blocked by walls, {} shrunk or swapped "
                     "to fit, {} + {} over the vertex/index budget (band: procedural instead)",
                     mapName,
                     treeStats.duplicates,
                     treeStats.blocked,
                     treeStats.shrunk,
                     treeStats.budget,
                     forestStats.budget );
    }

    // what takes the most room, for maps that are close to the limit
    {
        std::vector< std::pair< size_t, std::string > > sizes;
        size_t                                          all = 0;
        for( const auto& [ key, list ] : out.byKey )
        {
            size_t n = 0;
            for( const auto& p : list )
            {
                n += p.vertices.size();
            }
            sizes.emplace_back( n, key );
            all += n;
        }
        if( all > MAX_STATIC_VERTEX_COUNT / 2 )
        {
            std::ranges::sort( sizes, std::greater{} );
            std::string text;
            for( size_t i = 0; i < std::min< size_t >( sizes.size(), 12 ); i++ )
            {
                text += std::format( " {} {},", sizes[ i ].second, sizes[ i ].first );
            }
            debug::Info( "{}: many plants:{} {} kinds", mapName, text, sizes.size() );
        }
    }

    VegetationResult result;
    size_t           vertices = 0;
    for( auto& [ key, list ] : out.byKey )
    {
        for( auto& p : list )
        {
            if( !p.vertices.empty() )
            {
                vertices += p.vertices.size();
                result.primitives.push_back( std::move( p ) );
            }
        }
    }
    result.grassMaxBlades = config.grassMaxBlades;
    for( auto& [ key, p ] : out.patches )
    {
        Rng rng( HashU( uint32_t( p.blades.size() ) ) );
        for( size_t i = p.blades.size(); i > 1; i-- )
        {
            std::swap( p.blades[ i - 1 ], p.blades[ std::min( size_t( rng.Next() * float( i ) ), i - 1 ) ] );
        }
        result.grass.push_back( std::move( p ) );
    }
    size_t modelVertices = 0;
    for( const auto& m : out.models )
    {
        for( const auto& p : m.parts )
        {
            modelVertices += p.vertices.size();
        }
    }
    result.models         = std::move( out.models );
    result.instances      = std::move( out.instances );
    result.treeModels     = std::move( out.treeModels );
    result.treePlacements = std::move( out.placements );
    result.treesFromFile  = anyTreesFile;
    result.bandTrees      = std::move( bandTrees );
    result.bandErased     = bandErased;
    if( bandErased > 0 )
    {
        debug::Info( "{}: forest band: {} trees removed in the editor", mapName, bandErased );
    }

    if( !result.primitives.empty() || !result.instances.empty() )
    {
        debug::Info( "{}: Vegetation: {} grass blades, {} forest trees, {} trees, {} primitives, {} vertices; "
                     "{} instanced models ({} vertices), {} instances, {:.2f} s",
                     mapName,
                     grassBlades,
                     forestTrees,
                     entityTrees,
                     result.primitives.size(),
                     vertices,
                     result.models.size(),
                     modelVertices,
                     result.instances.size(),
                     std::chrono::duration< double >( clock::now() - start ).count() );
    }
    return result;
}

void RTGL1::MoveVegetation( VegetationSeeds& seeds, float yaw, const std::array< float, 3 >& by )
{
    if( yaw == 0.0f && by == std::array< float, 3 >{} )
    {
        return;
    }
    const Placing to( yaw, by );
    for( auto& m : seeds.movers )
    {
        to.Move( m.origin );
    }
    for( auto& t : seeds.trees )
    {
        t.home = t.origin;
        to.Move( t.origin );
    }
    for( auto* faces : { &seeds.covers, &seeds.ground } )
    {
        for( auto& f : *faces )
        {
            for( auto& p : f.p )
            {
                to.Move( p );
            }
        }
    }
    for( auto& w : seeds.forestWalls )
    {
        w.homeP  = w.p;
        w.homeN  = w.n;
        w.moved  = by;
        w.turned = yaw;
        for( auto& p : w.p )
        {
            to.Move( p );
        }
        to.Turn( w.n.data() );
        for( size_t k = 0; k + 3 < w.st.size(); k += 4 )
        {
            to.Turn( &w.st[ k ] );
            w.st[ k + 3 ] -= w.st[ k ] * by[ 0 ] + w.st[ k + 1 ] * by[ 1 ] + w.st[ k + 2 ] * by[ 2 ];
        }
    }
}

void RTGL1::MoveTrees( TreesFile& file, float yaw, const std::array< float, 3 >& by )
{
    const Placing to( yaw, by );
    for( auto& t : file.trees )
    {
        to.Move( t.p );
        t.yaw += yaw;
    }
    for( auto& e : file.forestErase )
    {
        to.Turn( e.data() );
        e[ 0 ] += by[ 0 ];
        e[ 1 ] += by[ 1 ];
    }
}

RgTransform RTGL1::TreePlacementTransform( const VegetationTreeModel& m, const TreePlacement& t )
{
    const float a  = t.yaw * std::numbers::pi_v< float > / 180.0f;
    const float sc = std::clamp( t.scale, 0.05f, 20.0f );
    const float c = std::cos( a ) * sc, s = std::sin( a ) * sc;
    // sunk a little into the ground, lowest point at the placement
    return RgTransform{ {
        { c, -s, 0, t.p[ 0 ] },
        { s, c, 0, t.p[ 1 ] },
        { 0, 0, sc, t.p[ 2 ] - 4.0f * sc - m.loZ * sc },
    } };
}

void RTGL1::TreePlacementCollider( const VegetationTreeModel& m, TreePlacement& t )
{
    const float sc = std::clamp( t.scale, 0.05f, 20.0f );
    t.r            = std::round( std::max( 4.0f, m.trunkRadius * sc ) * 10.0f ) / 10.0f;
    t.h            = std::round( std::clamp( m.height * sc, 32.0f, 400.0f ) );
}

RTGL1::GroundGrid RTGL1::BuildGroundGrid( std::span< const VegetationSource >                    sources,
                                          const std::function< uint32_t( const std::string& ) >& albedoIndex,
                                          float                                                  cell )
{
    struct Tri
    {
        V3                 a, b, c;
        uint32_t           tex;
        const std::string* name;
    };
    std::vector< Tri > tris;
    float              x0 = FLT_MAX, y0 = FLT_MAX, x1 = -FLT_MAX, y1 = -FLT_MAX;
    std::map< std::string, uint32_t > texCache;
    for( const auto& s : sources )
    {
        auto it = texCache.find( s.textureName );
        if( it == texCache.end() )
        {
            it = texCache.emplace( s.textureName, s.textureName.empty() ? UINT32_MAX : albedoIndex( s.textureName ) ).first;
        }
        if( it->second == UINT32_MAX )
        {
            continue;
        }
        const auto& vs = *s.vertices;
        const auto& is = *s.indices;
        for( size_t k = 0; k + 2 < is.size(); k += 3 )
        {
            if( is[ k ] >= vs.size() || is[ k + 1 ] >= vs.size() || is[ k + 2 ] >= vs.size() )
            {
                continue;
            }
            Tri t{ TransformPoint( s.transform, vs[ is[ k ] ].position ),
                   TransformPoint( s.transform, vs[ is[ k + 1 ] ].position ),
                   TransformPoint( s.transform, vs[ is[ k + 2 ] ].position ),
                   it->second,
                   &s.textureName };
            const V3    n = Cross( t.b - t.a, t.c - t.a );
            const float l = Length( n );
            if( l < 1e-6f || std::abs( n.z / l ) < 0.7f )
            {
                continue;
            }
            x0 = std::min( { x0, t.a.x, t.b.x, t.c.x } );
            y0 = std::min( { y0, t.a.y, t.b.y, t.c.y } );
            x1 = std::max( { x1, t.a.x, t.b.x, t.c.x } );
            y1 = std::max( { y1, t.a.y, t.b.y, t.c.y } );
            tris.push_back( t );
        }
    }
    GroundGrid g;
    if( tris.empty() )
    {
        return g;
    }
    // at most 2048 x 2048 cells
    cell     = std::max( { cell, ( x1 - x0 ) / 2048.0f, ( y1 - y0 ) / 2048.0f } );
    g.cell   = cell;
    g.originX = x0;
    g.originY = y0;
    g.w       = uint32_t( std::ceil( ( x1 - x0 ) / cell ) ) + 1;
    g.h       = uint32_t( std::ceil( ( y1 - y0 ) / cell ) ) + 1;
    g.cells.assign( size_t( g.w ) * g.h * 2, 0 );
    for( size_t i = 0; i < size_t( g.w ) * g.h; i++ )
    {
        g.cells[ i * 2 ]     = UINT32_MAX;
        g.cells[ i * 2 + 1 ] = std::bit_cast< uint32_t >( -FLT_MAX );
    }
    for( const Tri& t : tris )
    {
        const float d = ( t.b.y - t.c.y ) * ( t.a.x - t.c.x ) + ( t.c.x - t.b.x ) * ( t.a.y - t.c.y );
        if( std::abs( d ) < 1e-6f )
        {
            continue;
        }
        const int cx0 = std::max( 0, int( ( std::min( { t.a.x, t.b.x, t.c.x } ) - x0 ) / cell ) );
        const int cy0 = std::max( 0, int( ( std::min( { t.a.y, t.b.y, t.c.y } ) - y0 ) / cell ) );
        const int cx1 = std::min( int( g.w ) - 1, int( ( std::max( { t.a.x, t.b.x, t.c.x } ) - x0 ) / cell ) );
        const int cy1 = std::min( int( g.h ) - 1, int( ( std::max( { t.a.y, t.b.y, t.c.y } ) - y0 ) / cell ) );
        for( int cy = cy0; cy <= cy1; cy++ )
        {
            for( int cx = cx0; cx <= cx1; cx++ )
            {
                const float x  = x0 + ( float( cx ) + 0.5f ) * cell;
                const float y  = y0 + ( float( cy ) + 0.5f ) * cell;
                const float w0 = ( ( t.b.y - t.c.y ) * ( x - t.c.x ) + ( t.c.x - t.b.x ) * ( y - t.c.y ) ) / d;
                const float w1 = ( ( t.c.y - t.a.y ) * ( x - t.c.x ) + ( t.a.x - t.c.x ) * ( y - t.c.y ) ) / d;
                const float w2 = 1.0f - w0 - w1;
                if( w0 < -1e-3f || w1 < -1e-3f || w2 < -1e-3f )
                {
                    continue;
                }
                const float  z   = w0 * t.a.z + w1 * t.b.z + w2 * t.c.z;
                const size_t idx = ( size_t( cy ) * g.w + cx ) * 2;
                if( z > std::bit_cast< float >( g.cells[ idx + 1 ] ) )
                {
                    g.cells[ idx ]     = t.tex;
                    g.names.emplace( t.tex, *t.name );
                    g.cells[ idx + 1 ] = std::bit_cast< uint32_t >( z );
                }
            }
        }
    }
    return g;
}

namespace
{
// must match groundHash / groundNoise in ShaderCommonGLSLFunc.h
float GroundHash( float x, float y )
{
    const float v = std::sin( x * 127.1f + y * 311.7f ) * 43758.5453f;
    return v - std::floor( v );
}
float GroundNoise( float x, float y )
{
    const float ix = std::floor( x ), iy = std::floor( y );
    float       fx = x - ix, fy = y - iy;
    fx             = fx * fx * ( 3.0f - 2.0f * fx );
    fy             = fy * fy * ( 3.0f - 2.0f * fy );
    const float a = GroundHash( ix, iy ), b = GroundHash( ix + 1, iy );
    const float c = GroundHash( ix, iy + 1 ), d = GroundHash( ix + 1, iy + 1 );
    return ( a + ( b - a ) * fx ) + ( ( c + ( d - c ) * fx ) - ( a + ( b - a ) * fx ) ) * fy;
}
} // namespace

const std::string* RTGL1::GroundGrid::Lookup( float x, float y, float z, float blendWidth ) const
{
    if( w == 0 || cells.empty() )
    {
        return nullptr;
    }
    const float qx = x / std::max( blendWidth * 2.5f, 1.0f ), qy = y / std::max( blendWidth * 2.5f, 1.0f );
    float       ox = GroundNoise( qx, qy ) * 2.0f - 1.0f;
    float       oy = GroundNoise( qx + 37.2f, qy + 11.7f ) * 2.0f - 1.0f;
    ox += ( GroundNoise( qx * 3.1f + 5.3f, qy * 3.1f + 5.3f ) * 2.0f - 1.0f ) * 0.4f;
    oy += ( GroundNoise( qx * 3.1f + 19.1f, qy * 3.1f + 19.1f ) * 2.0f - 1.0f ) * 0.4f;
    const int cx = int( std::floor( ( x + ox * blendWidth - originX ) / cell ) );
    const int cy = int( std::floor( ( y + oy * blendWidth - originY ) / cell ) );
    if( cx < 0 || cy < 0 || cx >= int( w ) || cy >= int( h ) )
    {
        return nullptr;
    }
    const size_t idx = ( size_t( cy ) * w + cx ) * 2;
    if( cells[ idx ] == UINT32_MAX || std::abs( std::bit_cast< float >( cells[ idx + 1 ] ) - z ) > 16.0f )
    {
        return nullptr;
    }
    auto it = names.find( cells[ idx ] );
    return it != names.end() ? &it->second : nullptr;
}

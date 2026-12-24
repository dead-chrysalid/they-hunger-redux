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

#include "LightmapUnwrap.h"

#include "Common.h"
#include "DebugPrint.h"
#include "xatlas/xatlas.h"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace
{

struct Vec3
{
    float x, y, z;
};

Vec3 TransformPoint( const RgTransform& t, const float p[ 3 ] )
{
    const auto& m = t.matrix;
    return {
        m[ 0 ][ 0 ] * p[ 0 ] + m[ 0 ][ 1 ] * p[ 1 ] + m[ 0 ][ 2 ] * p[ 2 ] + m[ 0 ][ 3 ],
        m[ 1 ][ 0 ] * p[ 0 ] + m[ 1 ][ 1 ] * p[ 1 ] + m[ 1 ][ 2 ] * p[ 2 ] + m[ 1 ][ 3 ],
        m[ 2 ][ 0 ] * p[ 0 ] + m[ 2 ][ 1 ] * p[ 1 ] + m[ 2 ][ 2 ] * p[ 2 ] + m[ 2 ][ 3 ],
    };
}

Vec3 TransformDirection( const RgTransform& t, const float d[ 3 ] )
{
    const auto& m = t.matrix;
    Vec3        r = {
        m[ 0 ][ 0 ] * d[ 0 ] + m[ 0 ][ 1 ] * d[ 1 ] + m[ 0 ][ 2 ] * d[ 2 ],
        m[ 1 ][ 0 ] * d[ 0 ] + m[ 1 ][ 1 ] * d[ 1 ] + m[ 1 ][ 2 ] * d[ 2 ],
        m[ 2 ][ 0 ] * d[ 0 ] + m[ 2 ][ 1 ] * d[ 1 ] + m[ 2 ][ 2 ] * d[ 2 ],
    };
    const float len = std::sqrt( r.x * r.x + r.y * r.y + r.z * r.z );
    if( len > 0.0f )
    {
        r = { r.x / len, r.y / len, r.z / len };
    }
    return r;
}

// octahedral, 16 bits per component; 0 is reserved for "no texel"
uint32_t PackNormal( Vec3 n )
{
    const float l1 = std::abs( n.x ) + std::abs( n.y ) + std::abs( n.z );
    if( l1 <= 0.0f )
    {
        n  = { 0, 0, 1 };
    }
    else
    {
        n = { n.x / l1, n.y / l1, n.z / l1 };
    }
    float u = n.x, v = n.y;
    if( n.z < 0.0f )
    {
        u = ( 1.0f - std::abs( n.y ) ) * ( n.x >= 0.0f ? 1.0f : -1.0f );
        v = ( 1.0f - std::abs( n.x ) ) * ( n.y >= 0.0f ? 1.0f : -1.0f );
    }
    const auto q = []( float f ) {
        return uint32_t( std::clamp( std::lround( ( f * 0.5f + 0.5f ) * 65534.0f ), 0l, 65534l ) ) + 1;
    };
    return q( u ) | ( q( v ) << 16 );
}

void HashBytes( uint64_t& h, const void* data, size_t size )
{
    auto p = static_cast< const uint8_t* >( data );
    for( size_t i = 0; i < size; i++ )
    {
        h ^= p[ i ];
        h *= 1099511628211ull;
    }
}

struct RasterVertex
{
    float u, v; // texel space
    Vec3  pos;
    Vec3  nrm;
};

void RasterizeTriangle( const RasterVertex     ( &t )[ 3 ],
                        RTGL1::LightmapLayout& layout,
                        std::vector< float >&  coverage )
{
    const float area = ( t[ 1 ].u - t[ 0 ].u ) * ( t[ 2 ].v - t[ 0 ].v ) -
                       ( t[ 2 ].u - t[ 0 ].u ) * ( t[ 1 ].v - t[ 0 ].v );
    if( std::abs( area ) < 1e-12f )
    {
        return;
    }

    const int x0 = std::max( 0, int( std::floor( std::min( { t[ 0 ].u, t[ 1 ].u, t[ 2 ].u } ) - 1 ) ) );
    const int y0 = std::max( 0, int( std::floor( std::min( { t[ 0 ].v, t[ 1 ].v, t[ 2 ].v } ) - 1 ) ) );
    const int x1 = std::min( int( layout.width ) - 1,
                             int( std::ceil( std::max( { t[ 0 ].u, t[ 1 ].u, t[ 2 ].u } ) + 1 ) ) );
    const int y1 = std::min( int( layout.height ) - 1,
                             int( std::ceil( std::max( { t[ 0 ].v, t[ 1 ].v, t[ 2 ].v } ) + 1 ) ) );

    for( int y = y0; y <= y1; y++ )
    {
        for( int x = x0; x <= x1; x++ )
        {
            const float px = float( x ) + 0.5f;
            const float py = float( y ) + 0.5f;

            float b[ 3 ];
            b[ 0 ] = ( ( t[ 1 ].u - px ) * ( t[ 2 ].v - py ) - ( t[ 2 ].u - px ) * ( t[ 1 ].v - py ) ) / area;
            b[ 1 ] = ( ( t[ 2 ].u - px ) * ( t[ 0 ].v - py ) - ( t[ 0 ].u - px ) * ( t[ 2 ].v - py ) ) / area;
            b[ 2 ] = 1.0f - b[ 0 ] - b[ 1 ];

            // how far outside the triangle, roughly in texels: the center inside wins, but
            // texels the triangle only touches (bilinear footprint of the chart's border)
            // are filled too, from the closest point
            float outside = 0.0f;
            for( int i = 0; i < 3; i++ )
            {
                outside = std::max( outside, -b[ i ] );
            }
            // convert barycentric overshoot into an approximate texel distance
            const float edgeLen =
                std::max( { std::hypot( t[ 1 ].u - t[ 0 ].u, t[ 1 ].v - t[ 0 ].v ),
                            std::hypot( t[ 2 ].u - t[ 1 ].u, t[ 2 ].v - t[ 1 ].v ),
                            std::hypot( t[ 0 ].u - t[ 2 ].u, t[ 0 ].v - t[ 2 ].v ) } );
            const float dist = outside * std::abs( area ) / std::max( edgeLen, 1e-6f );
            if( dist > 1.5f )
            {
                continue;
            }

            const size_t idx = size_t( y ) * layout.width + size_t( x );
            // lower is better; centers inside the triangle are 0
            if( dist >= coverage[ idx ] )
            {
                continue;
            }
            coverage[ idx ] = dist;

            float bc[ 3 ];
            float sum = 0.0f;
            for( int i = 0; i < 3; i++ )
            {
                bc[ i ] = std::max( b[ i ], 0.0f );
                sum += bc[ i ];
            }
            for( float& f : bc )
            {
                f /= sum;
            }

            Vec3 p = { 0, 0, 0 }, n = { 0, 0, 0 };
            for( int i = 0; i < 3; i++ )
            {
                p = { p.x + t[ i ].pos.x * bc[ i ], p.y + t[ i ].pos.y * bc[ i ], p.z + t[ i ].pos.z * bc[ i ] };
                n = { n.x + t[ i ].nrm.x * bc[ i ], n.y + t[ i ].nrm.y * bc[ i ], n.z + t[ i ].nrm.z * bc[ i ] };
            }

            RTGL1::LightmapTexel& dst = layout.texels[ idx ];
            dst.position[ 0 ]         = p.x;
            dst.position[ 1 ]         = p.y;
            dst.position[ 2 ]         = p.z;
            dst.packedNormal          = PackNormal( n );
        }
    }
}

}

bool RTGL1::UnwrapLightmap( std::span< LightmapPrimitive > primitives,
                            uint32_t                       maxResolution,
                            std::string_view               debugName,
                            LightmapLayout&                outLayout,
                            bool                           mayDouble )
{
    using clock      = std::chrono::steady_clock;
    const auto start = clock::now();

    outLayout = {};

    xatlas::Atlas* atlas = xatlas::Create();

    std::vector< std::vector< float > > worldPositions( primitives.size() );
    std::vector< std::vector< float > > worldNormals( primitives.size() );

    uint64_t hash = 14695981039346656037ull;

    float boundsMin[ 3 ] = { FLT_MAX, FLT_MAX, FLT_MAX };
    float boundsMax[ 3 ] = { -FLT_MAX, -FLT_MAX, -FLT_MAX };

    uint32_t added = 0;
    for( size_t m = 0; m < primitives.size(); m++ )
    {
        const LightmapPrimitive& prim = primitives[ m ];

        auto& wp = worldPositions[ m ];
        auto& wn = worldNormals[ m ];
        wp.reserve( prim.vertices.size() * 3 );
        wn.reserve( prim.vertices.size() * 3 );
        for( const RgPrimitiveVertex& v : prim.vertices )
        {
            const Vec3 p = TransformPoint( prim.transform, v.position );
            const Vec3 n = TransformDirection( prim.transform, v.normal );
            wp.insert( wp.end(), { p.x, p.y, p.z } );
            wn.insert( wn.end(), { n.x, n.y, n.z } );

            const float pp[] = { p.x, p.y, p.z };
            for( int a = 0; a < 3; a++ )
            {
                boundsMin[ a ] = std::min( boundsMin[ a ], pp[ a ] );
                boundsMax[ a ] = std::max( boundsMax[ a ], pp[ a ] );
            }
        }

        HashBytes( hash, wp.data(), wp.size() * sizeof( float ) );
        HashBytes( hash, prim.indices.data(), prim.indices.size() * sizeof( uint32_t ) );

        xatlas::MeshDecl decl = {};
        decl.vertexPositionData   = wp.data();
        decl.vertexPositionStride = sizeof( float ) * 3;
        decl.vertexNormalData     = wn.data();
        decl.vertexNormalStride   = sizeof( float ) * 3;
        decl.vertexCount          = uint32_t( prim.vertices.size() );
        decl.indexData            = prim.indices.data();
        decl.indexCount           = uint32_t( prim.indices.size() );
        decl.indexFormat          = xatlas::IndexFormat::UInt32;

        const xatlas::AddMeshError err = xatlas::AddMesh( atlas, decl, uint32_t( primitives.size() ) );
        if( err != xatlas::AddMeshError::Success )
        {
            debug::Warning( "{}: Lightmap unwrap failed on primitive {} ({})",
                            debugName,
                            m,
                            xatlas::StringForEnum( err ) );
            xatlas::Destroy( atlas );
            return false;
        }
        added++;
    }

    if( added == 0 )
    {
        xatlas::Destroy( atlas );
        return false;
    }

    xatlas::ChartOptions chartOptions = {};
    xatlas::ComputeCharts( atlas, chartOptions );

    xatlas::PackOptions packOptions = {};
    packOptions.padding             = 2;
    packOptions.resolution          = maxResolution;
    packOptions.bilinear            = true;
    packOptions.blockAlign          = true;
    xatlas::PackCharts( atlas, packOptions );

    // a single atlas: shrink the density until everything fits
    const auto fit = [ & ] {
        for( int attempt = 0; attempt < 8 && atlas->atlasCount > 1; attempt++ )
        {
            packOptions.texelsPerUnit = atlas->texelsPerUnit * 0.85f;
            xatlas::PackCharts( atlas, packOptions );
        }
    };
    fit();
    // several maps joined to one: the usual size would make their light coarse
    if( mayDouble && atlas->texelsPerUnit < 0.4f )
    {
        packOptions.resolution    = maxResolution * 2;
        packOptions.texelsPerUnit = 0.0f;
        xatlas::PackCharts( atlas, packOptions );
        fit();
    }

    if( atlas->atlasCount != 1 || atlas->width == 0 || atlas->height == 0 ||
        atlas->meshCount != primitives.size() )
    {
        debug::Warning( "{}: Lightmap unwrap failed: {} atlases of {}x{}",
                        debugName,
                        atlas->atlasCount,
                        atlas->width,
                        atlas->height );
        xatlas::Destroy( atlas );
        return false;
    }

    outLayout.width  = atlas->width;
    outLayout.height = atlas->height;
    outLayout.texels.resize( size_t( atlas->width ) * atlas->height, LightmapTexel{} );

    HashBytes( hash, &outLayout.width, sizeof( outLayout.width ) );
    HashBytes( hash, &outLayout.height, sizeof( outLayout.height ) );
    outLayout.hash          = hash;
    outLayout.texelsPerUnit = atlas->texelsPerUnit;

    std::vector< float > coverage( outLayout.texels.size(), 1e9f );

    for( size_t m = 0; m < primitives.size(); m++ )
    {
        LightmapPrimitive&  prim = primitives[ m ];
        const xatlas::Mesh& out  = atlas->meshes[ m ];

        std::vector< RgPrimitiveVertex > newVertices( out.vertexCount );
        std::vector< RgFloat2D >         newUV( out.vertexCount );
        for( uint32_t v = 0; v < out.vertexCount; v++ )
        {
            const xatlas::Vertex& xv = out.vertexArray[ v ];
            newVertices[ v ]         = prim.vertices[ xv.xref ];
            newUV[ v ]               = { xv.uv[ 0 ] / float( atlas->width ),
                                         xv.uv[ 1 ] / float( atlas->height ) };
        }

        const auto& wp = worldPositions[ m ];
        const auto& wn = worldNormals[ m ];
        for( uint32_t i = 0; i + 2 < out.indexCount; i += 3 )
        {
            RasterVertex tri[ 3 ];
            for( int k = 0; k < 3; k++ )
            {
                const xatlas::Vertex& xv = out.vertexArray[ out.indexArray[ i + k ] ];
                tri[ k ]                 = {
                                    .u   = xv.uv[ 0 ],
                                    .v   = xv.uv[ 1 ],
                                    .pos = { wp[ xv.xref * 3 + 0 ], wp[ xv.xref * 3 + 1 ], wp[ xv.xref * 3 + 2 ] },
                                    .nrm = { wn[ xv.xref * 3 + 0 ], wn[ xv.xref * 3 + 1 ], wn[ xv.xref * 3 + 2 ] },
                };
            }
            RasterizeTriangle( tri, outLayout, coverage );
        }

        prim.vertices   = std::move( newVertices );
        prim.indices    = std::vector< uint32_t >( out.indexArray, out.indexArray + out.indexCount );
        prim.lightmapUV = std::move( newUV );
    }

    // probe grid: ~48 units apart (a bit over a meter), at most 96^3 probes in total
    {
        constexpr float    TargetSpacing = 48.0f;
        constexpr uint64_t MaxProbes     = 96ull * 96ull * 96ull;

        float extent[ 3 ];
        for( int a = 0; a < 3; a++ )
        {
            extent[ a ] = std::max( boundsMax[ a ] - boundsMin[ a ], 1.0f );
        }
        float spacing = TargetSpacing;
        for( ;; )
        {
            uint64_t count = 1;
            for( int a = 0; a < 3; a++ )
            {
                count *= uint64_t( std::ceil( extent[ a ] / spacing ) ) + 1;
            }
            if( count <= MaxProbes )
            {
                break;
            }
            spacing *= 1.25f;
        }
        for( int a = 0; a < 3; a++ )
        {
            outLayout.probeDims[ a ]   = uint32_t( std::ceil( extent[ a ] / spacing ) ) + 1;
            outLayout.probeOrigin[ a ] = boundsMin[ a ];
        }
        outLayout.probeSpacing = spacing;
        HashBytes( hash, outLayout.probeDims, sizeof( outLayout.probeDims ) );
        outLayout.hash = hash;
    }

    size_t covered = 0;
    for( const LightmapTexel& t : outLayout.texels )
    {
        covered += t.packedNormal != 0 ? 1 : 0;
    }

    debug::Info( "{}: Lightmap unwrap: {} primitives, {}x{} atlas, {:.3f} texels per unit, "
                 "{:.0f}% covered, {}x{}x{} probes {:.0f} apart, {:.2f} s",
                 debugName,
                 primitives.size(),
                 outLayout.width,
                 outLayout.height,
                 atlas->texelsPerUnit,
                 100.0 * double( covered ) / double( outLayout.texels.size() ),
                 outLayout.probeDims[ 0 ],
                 outLayout.probeDims[ 1 ],
                 outLayout.probeDims[ 2 ],
                 outLayout.probeSpacing,
                 std::chrono::duration< double >( clock::now() - start ).count() );

    xatlas::Destroy( atlas );
    return true;
}

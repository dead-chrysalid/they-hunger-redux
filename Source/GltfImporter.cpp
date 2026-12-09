// Copyright (c) 2022 Sultim Tsyrendashiev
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

#include "GltfImporter.h"

#include <array>
#include <unordered_map>
#include <algorithm>
#include <cstring>

#include "Const.h"
#include "LiveEditorLogic.h"
#include "Matrix.h"
#include "Scene.h"
#include "Utils.h"

#include "Generated/ShaderCommonC.h"

#include "cgltf/cgltf.h"
#include <cfloat>

#include <format>

namespace RTGL1
{
namespace
{
    RgTransform ColumnsToRows( const float arr[ 16 ] )
    {
#define MAT( i, j ) arr[ ( i )*4 + ( j ) ]

        assert( std::abs( MAT( 0, 3 ) ) < FLT_EPSILON );
        assert( std::abs( MAT( 1, 3 ) ) < FLT_EPSILON );
        assert( std::abs( MAT( 2, 3 ) ) < FLT_EPSILON );
        assert( std::abs( MAT( 3, 3 ) - 1.0f ) < FLT_EPSILON );

        return RgTransform{ {
            { MAT( 0, 0 ), MAT( 1, 0 ), MAT( 2, 0 ), MAT( 3, 0 ) },
            { MAT( 0, 1 ), MAT( 1, 1 ), MAT( 2, 1 ), MAT( 3, 1 ) },
            { MAT( 0, 2 ), MAT( 1, 2 ), MAT( 2, 2 ), MAT( 3, 2 ) },
        } };

#undef MAT
    }

    RgTransform MakeRgTransformFromGltfNode( const cgltf_node& node )
    {
        float mat[ 16 ];
        cgltf_node_transform_local( &node, mat );

        return ColumnsToRows( mat );
    }

    void ApplyInverseWorldTransform( cgltf_node& mainNode, const RgTransform& worldTransform )
    {
        mainNode.has_translation = false;
        mainNode.has_rotation    = false;
        mainNode.has_scale       = false;
        memset( mainNode.translation, 0, sizeof( mainNode.translation ) );
        memset( mainNode.rotation, 0, sizeof( mainNode.rotation ) );
        memset( mainNode.scale, 0, sizeof( mainNode.scale ) );

        mainNode.has_matrix = true;

        // columns
        const float gltfMatrixWorld[] = RG_TRANSFORM_TO_GLTF_MATRIX( worldTransform );

        float inv[ 16 ];
        RTGL1::Matrix::Inverse( inv, gltfMatrixWorld );

        float original[ 16 ];
        cgltf_node_transform_local( &mainNode, original );

        RTGL1::Matrix::Multiply( mainNode.matrix, inv, original );
    }

    cgltf_node* FindMainRootNode( cgltf_data* data )
    {
        if( !data || !data->scene )
        {
            return nullptr;
        }

        std::span ns( data->scene->nodes, data->scene->nodes_count );

        for( cgltf_node* n : ns )
        {
            if( RTGL1::Utils::IsCstrEmpty( n->name ) )
            {
                continue;
            }

            if( std::strcmp( n->name, RTGL1_MAIN_ROOT_NODE ) == 0 )
            {
                return n;
            }
        }

        return nullptr;
    }

    const char* NodeName( const cgltf_node& node )
    {
        return node.name ? node.name : "";
    }

    const char* NodeName( const cgltf_node* node )
    {
        return NodeName( *node );
    }

    const char* CgltfErrorName( cgltf_result r )
    {
#define RTGL1_CGLTF_RESULT_NAME( x ) \
    case( x ): return "(" #x ")"; break

        switch( r )
        {
            RTGL1_CGLTF_RESULT_NAME( cgltf_result_success );
            RTGL1_CGLTF_RESULT_NAME( cgltf_result_data_too_short );
            RTGL1_CGLTF_RESULT_NAME( cgltf_result_unknown_format );
            RTGL1_CGLTF_RESULT_NAME( cgltf_result_invalid_json );
            RTGL1_CGLTF_RESULT_NAME( cgltf_result_invalid_gltf );
            RTGL1_CGLTF_RESULT_NAME( cgltf_result_invalid_options );
            RTGL1_CGLTF_RESULT_NAME( cgltf_result_file_not_found );
            RTGL1_CGLTF_RESULT_NAME( cgltf_result_io_error );
            RTGL1_CGLTF_RESULT_NAME( cgltf_result_out_of_memory );
            RTGL1_CGLTF_RESULT_NAME( cgltf_result_legacy_gltf );
            RTGL1_CGLTF_RESULT_NAME( cgltf_result_max_enum );
            default: assert( 0 ); return "";
        }

#undef RTGL1_CGLTF_RESULT_NAME
    }

    template< size_t N >
    cgltf_bool cgltf_accessor_read_float_h( const cgltf_accessor* accessor,
                                            cgltf_size            index,
                                            float ( &out )[ N ] )
    {
        return cgltf_accessor_read_float( accessor, index, out, N );
    }

    std::vector< RgPrimitiveVertex > GatherVertices( const cgltf_primitive& prim,
                                                     const cgltf_node&      node,
                                                     std::string_view       gltfPath )
    {
        std::span attrSpan( prim.attributes, prim.attributes_count );

        auto debugprintAttr = [ &node, &gltfPath ]( const cgltf_attribute& attr,
                                                    std::string_view       msg ) {
            debug::Warning( "{}: Ignoring primitive of ...->{}->{}: Attribute {}: {}",
                            gltfPath,
                            NodeName( node.parent ),
                            NodeName( node ),
                            Utils::SafeCstr( attr.name ),
                            msg );
        };

        // check if compatible and find common attribute count
        std::optional< size_t > vertexCount;
        {
            // required
            bool position{}, normal{}, tangent{}, texcoord{};

            for( const cgltf_attribute& attr : attrSpan )
            {
                if( attr.data->is_sparse )
                {
                    debugprintAttr( attr, "Sparse accessors are not supported" );
                    return {};
                }

                bool color = false;

                switch( attr.type )
                {
                    case cgltf_attribute_type_position:
                        position = true;
                        if( cgltf_num_components( attr.data->type ) != 3 )
                        {
                            debugprintAttr( attr, "Expected VEC3" );
                            return {};
                        }
                        static_assert( std::size( RgPrimitiveVertex{}.position ) == 3 );
                        break;

                    case cgltf_attribute_type_normal:
                        normal = true;
                        if( cgltf_num_components( attr.data->type ) != 3 )
                        {
                            debugprintAttr( attr, "Expected VEC3" );
                            return {};
                        }
                        static_assert( std::size( RgPrimitiveVertex{}.normal ) == 3 );
                        break;

                    case cgltf_attribute_type_tangent:
                        tangent = true;
                        if( cgltf_num_components( attr.data->type ) != 4 )
                        {
                            debugprintAttr( attr, "Expected VEC4" );
                            return {};
                        }
                        static_assert( std::size( RgPrimitiveVertex{}.tangent ) == 4 );
                        break;

                    case cgltf_attribute_type_texcoord:
                        texcoord = true;
                        if( cgltf_num_components( attr.data->type ) != 2 )
                        {
                            debugprintAttr( attr, "Expected VEC2" );
                            return {};
                        }
                        static_assert( std::size( RgPrimitiveVertex{}.texCoord ) == 2 );
                        break;


                    case cgltf_attribute_type_color:
                        color = true;
                        if( cgltf_num_components( attr.data->type ) != 4 )
                        {
                            debugprintAttr( attr, "Expected VEC4" );
                            return {};
                        }
                        static_assert( std::is_same_v< decltype( RgPrimitiveVertex{}.color ),
                                                       RgColor4DPacked32 > );
                        break;

                    default: break;
                }

                if( position || normal || tangent || texcoord || color )
                {
                    if( vertexCount )
                    {
                        if( vertexCount.value() != attr.data->count )
                        {
                            debugprintAttr(
                                attr,
                                std::format(
                                    "Mismatch on attributes count (expected {}, but got {})",
                                    *vertexCount,
                                    attr.data->count ) );
                            return {};
                        }
                    }
                    else
                    {
                        vertexCount = attr.data->count;
                    }
                }
            }

            if( !position || !normal || !tangent || !texcoord )
            {
                debug::Warning( "{}: Ignoring primitive of ...->{}->{}: Not all required "
                                "attributes are present. "
                                "POSITION - {}. "
                                "NORMAL - {}. "
                                "TANGENT - {}. "
                                "TEXCOORD_0 - {}",
                                gltfPath,
                                NodeName( node.parent ),
                                NodeName( node ),
                                position,
                                normal,
                                tangent,
                                texcoord );
                return {};
            }
        }

        if( !vertexCount )
        {
            debug::Warning(
                "{}: Ignoring ...->{}->{}: ", gltfPath, NodeName( node.parent ), NodeName( node ) );
            return {};
        }


        auto primVertices = std::vector< RgPrimitiveVertex >( *vertexCount );
        auto defaultColor = std::optional( rgUtilPackColorByte4D( 255, 255, 255, 255 ) );

        for( const cgltf_attribute& attr : attrSpan )
        {
            cgltf_bool ok = true;

            switch( attr.type )
            {
                case cgltf_attribute_type_position:
                    for( size_t i = 0; i < primVertices.size(); i++ )
                    {
                        ok &=
                            cgltf_accessor_read_float_h( attr.data, i, primVertices[ i ].position );
                    }
                    break;

                case cgltf_attribute_type_normal:
                    for( size_t i = 0; i < primVertices.size(); i++ )
                    {
                        ok &= cgltf_accessor_read_float_h( attr.data, i, primVertices[ i ].normal );
                    }
                    break;

                case cgltf_attribute_type_tangent:
                    for( size_t i = 0; i < primVertices.size(); i++ )
                    {
                        ok &=
                            cgltf_accessor_read_float_h( attr.data, i, primVertices[ i ].tangent );
                    }
                    break;

                case cgltf_attribute_type_texcoord: {
                    int texcoordIndex = attr.index;
                    for( size_t i = 0; i < primVertices.size(); i++ )
                    {
                        ok &=
                            cgltf_accessor_read_float_h( attr.data, i, primVertices[ i ].texCoord );
                    }
                    break;
                }

                case cgltf_attribute_type_color:
                    defaultColor = std::nullopt;
                    for( size_t i = 0; i < primVertices.size(); i++ )
                    {
                        float c[ 4 ] = { 1, 1, 1, 1 };
                        ok &= cgltf_accessor_read_float_h( attr.data, i, c );
                        primVertices[ i ].color =
                            Utils::PackColorFromFloat( c[ 0 ], c[ 1 ], c[ 2 ], c[ 3 ] );
                    }
                    break;

                default: break;
            }

            if( !ok )
            {
                debugprintAttr( attr, "cgltf_accessor_read_float fail" );
                return {};
            }
        }

        if( defaultColor )
        {
            for( auto& v : primVertices )
            {
                v.color = *defaultColor;
            }
        }

        return primVertices;
    }

    // ---- edge bevels ----
    // Per triangle corner (RgPrimitiveVertex::_padding2): the edge opposite to that corner is a
    // crease with another face; packed octahedral normal of that face (local space) + flags.
    // Faces are matched along shared lines, so T-junctions of BSP geometry still pair up.
    constexpr uint32_t BEVEL_VALID  = 1u << 30;
    constexpr uint32_t BEVEL_CONVEX = 1u << 31;

    uint32_t PackBevelNormal( RgFloat3D n, bool convex )
    {
        float s = std::abs( n.data[ 0 ] ) + std::abs( n.data[ 1 ] ) + std::abs( n.data[ 2 ] );
        if( s <= 0.0f )
        {
            return 0;
        }
        float x = n.data[ 0 ] / s, y = n.data[ 1 ] / s;
        if( n.data[ 2 ] < 0.0f )
        {
            const float ox = x, oy = y;
            x = ( 1.0f - std::abs( oy ) ) * ( ox >= 0.0f ? 1.0f : -1.0f );
            y = ( 1.0f - std::abs( ox ) ) * ( oy >= 0.0f ? 1.0f : -1.0f );
        }
        const auto q = []( float v ) {
            return uint32_t( std::lround( std::clamp( v * 0.5f + 0.5f, 0.0f, 1.0f ) * 32767.0f ) );
        };
        return q( x ) | ( q( y ) << 15 ) | BEVEL_VALID | ( convex ? BEVEL_CONVEX : 0u );
    }

    struct BevelTri
    {
        RgFloat3D p[ 3 ];
        RgFloat3D n;
    };

    // tris: world-space triangles of the whole scene; returns per corner packed data (world normals).
    // Edges are paired when they lie on the same line and overlap, found through a uniform grid,
    // so edges split by T-junctions still find their neighbor.
    struct Crease
    {
        RgFloat3D a, b;   // segment, world space
        RgFloat3D nA;     // face the segment bounds
        RgFloat3D nB;     // neighbor face
        bool      convex;
    };

    std::vector< Crease > FindCreases( const std::vector< BevelTri >& tris )
    {
        std::vector< Crease > creases;
        using namespace RTGL1::Utils;
        auto sub = []( const RgFloat3D& a, const RgFloat3D& b ) {
            return RgFloat3D{ a.data[ 0 ] - b.data[ 0 ], a.data[ 1 ] - b.data[ 1 ], a.data[ 2 ] - b.data[ 2 ] };
        };
        auto dot = []( const RgFloat3D& a, const RgFloat3D& b ) {
            return a.data[ 0 ] * b.data[ 0 ] + a.data[ 1 ] * b.data[ 1 ] + a.data[ 2 ] * b.data[ 2 ];
        };
        auto cross = []( const RgFloat3D& a, const RgFloat3D& b ) {
            return RgFloat3D{ a.data[ 1 ] * b.data[ 2 ] - a.data[ 2 ] * b.data[ 1 ],
                              a.data[ 2 ] * b.data[ 0 ] - a.data[ 0 ] * b.data[ 2 ],
                              a.data[ 0 ] * b.data[ 1 ] - a.data[ 1 ] * b.data[ 0 ] };
        };

        struct Edge
        {
            RgFloat3D a, dir;
            float     len;
            uint32_t  tri, corner;
        };
        std::vector< Edge > edges;
        edges.reserve( tris.size() * 3 );

        constexpr float cell = 32.0f;
        auto            key  = [ & ]( const RgFloat3D& p ) {
            uint64_t h = 0;
            for( float v : p.data )
            {
                h = h * 2654435761ull + uint64_t( int64_t( std::floor( v / cell ) ) & 0x1FFFFF );
            }
            return h;
        };
        std::unordered_map< uint64_t, std::vector< uint32_t > > grid;

        for( uint32_t t = 0; t < tris.size(); t++ )
        {
            // degenerate triangles (T-junction fillers) have no plane: never a neighbor
            if( dot( tris[ t ].n, tris[ t ].n ) < 0.5f )
            {
                continue;
            }
            for( uint32_t k = 0; k < 3; k++ )
            {
                const RgFloat3D& a   = tris[ t ].p[ ( k + 1 ) % 3 ];
                const RgFloat3D& b   = tris[ t ].p[ ( k + 2 ) % 3 ];
                RgFloat3D        dir = sub( b, a );
                const float      len = std::sqrt( dot( dir, dir ) );
                if( len < 0.01f )
                {
                    continue;
                }
                for( float& v : dir.data )
                {
                    v /= len;
                }
                const uint32_t id = uint32_t( edges.size() );
                edges.push_back( Edge{ a, dir, len, t, k } );

                uint64_t last  = ~0ull;
                const int steps = int( std::ceil( len / ( cell * 0.5f ) ) );
                for( int i = 0; i <= steps; i++ )
                {
                    const float     f = std::min( len, float( i ) * cell * 0.5f );
                    const RgFloat3D p = { a.data[ 0 ] + dir.data[ 0 ] * f,
                                          a.data[ 1 ] + dir.data[ 1 ] * f,
                                          a.data[ 2 ] + dir.data[ 2 ] * f };
                    const uint64_t  h = key( p );
                    if( h != last )
                    {
                        auto& list = grid[ h ];
                        if( list.empty() || list.back() != id )
                        {
                            list.push_back( id );
                        }
                        last = h;
                    }
                }
            }
        }

        std::vector< uint32_t > stamp( edges.size(), UINT32_MAX );
        const float             cosCrease = std::cos( DegToRad( 30.0f ) );

        for( uint32_t ei = 0; ei < edges.size(); ei++ )
        {
            const Edge&     e            = edges[ ei ];
            const BevelTri& te           = tris[ e.tri ];
            float           bestCrease   = 0.0f;
            float           bestCoplanar = 0.0f;
            int64_t         creaseTri    = -1;

            auto test = [ & ]( uint32_t oi ) {
                if( stamp[ oi ] == ei )
                {
                    return;
                }
                stamp[ oi ] = ei;
                const Edge& o = edges[ oi ];
                if( o.tri == e.tri || std::abs( dot( e.dir, o.dir ) ) < 0.9995f )
                {
                    return;
                }
                // both endpoints of 'o' on the line of 'e'
                const RgFloat3D ob = { o.a.data[ 0 ] + o.dir.data[ 0 ] * o.len,
                                       o.a.data[ 1 ] + o.dir.data[ 1 ] * o.len,
                                       o.a.data[ 2 ] + o.dir.data[ 2 ] * o.len };
                const RgFloat3D d0 = cross( sub( o.a, e.a ), e.dir );
                const RgFloat3D d1 = cross( sub( ob, e.a ), e.dir );
                if( dot( d0, d0 ) > 0.01f || dot( d1, d1 ) > 0.01f )
                {
                    return;
                }
                const float t0 = dot( sub( o.a, e.a ), e.dir );
                const float t1 = dot( sub( ob, e.a ), e.dir );
                const float overlap = std::min( e.len, std::max( t0, t1 ) ) - std::max( 0.0f, std::min( t0, t1 ) );
                if( overlap < 0.25f )
                {
                    return;
                }
                const float c = dot( te.n, tris[ o.tri ].n );
                if( c > cosCrease )
                {
                    bestCoplanar = std::max( bestCoplanar, overlap );
                }
                else if( c > -0.95f && overlap > bestCrease )
                {
                    bestCrease = overlap;
                    creaseTri  = o.tri;
                }
            };

            uint64_t   last  = ~0ull;
            const int  steps = int( std::ceil( e.len / ( cell * 0.5f ) ) );
            for( int i = 0; i <= steps; i++ )
            {
                const float     f = std::min( e.len, float( i ) * cell * 0.5f );
                const RgFloat3D p = { e.a.data[ 0 ] + e.dir.data[ 0 ] * f,
                                      e.a.data[ 1 ] + e.dir.data[ 1 ] * f,
                                      e.a.data[ 2 ] + e.dir.data[ 2 ] * f };
                const uint64_t  h = key( p );
                if( h == last )
                {
                    continue;
                }
                last = h;
                if( auto it = grid.find( h ); it != grid.end() )
                {
                    for( uint32_t oi : it->second )
                    {
                        test( oi );
                    }
                }
            }

            if( creaseTri >= 0 && bestCrease >= bestCoplanar )
            {
                const BevelTri& to     = tris[ creaseTri ];
                const RgFloat3D center = {
                    ( to.p[ 0 ].data[ 0 ] + to.p[ 1 ].data[ 0 ] + to.p[ 2 ].data[ 0 ] ) / 3.0f,
                    ( to.p[ 0 ].data[ 1 ] + to.p[ 1 ].data[ 1 ] + to.p[ 2 ].data[ 1 ] ) / 3.0f,
                    ( to.p[ 0 ].data[ 2 ] + to.p[ 1 ].data[ 2 ] + to.p[ 2 ].data[ 2 ] ) / 3.0f,
                };
                // the neighbor bends away from this face's front side
                const bool convex = dot( sub( center, e.a ), te.n ) < 0.0f;
                creases.push_back( Crease{ e.a,
                                           { e.a.data[ 0 ] + e.dir.data[ 0 ] * e.len,
                                             e.a.data[ 1 ] + e.dir.data[ 1 ] * e.len,
                                             e.a.data[ 2 ] + e.dir.data[ 2 ] * e.len },
                                           te.n,
                                           to.n,
                                           convex } );
            }
        }
        return creases;
    }

    uint16_t FloatToHalf( float f )
    {
        uint32_t x;
        std::memcpy( &x, &f, 4 );
        const uint32_t sign = ( x >> 16 ) & 0x8000u;
        int32_t        e    = int32_t( ( x >> 23 ) & 0xFF ) - 127 + 15;
        uint32_t       m    = x & 0x7FFFFFu;
        if( e <= 0 )
        {
            return uint16_t( sign );
        }
        if( e >= 31 )
        {
            return uint16_t( sign | 0x7BFFu );
        }
        return uint16_t( sign | ( uint32_t( e ) << 10 ) | ( ( m + 0x1000u ) >> 13 ) );
    }

    // Up to BEVEL_SLOTS crease segments per triangle: those of the triangle's own face plane that
    // come within BEVEL_MAX_RADIUS of it. Endpoints are stored in the triangle's (e1, e2) basis,
    // so they survive any affine node transform. Per slot: packed neighbor normal (world), and
    // two half2 endpoints.
    constexpr int   BEVEL_SLOTS      = 2;
    constexpr float BEVEL_MAX_RADIUS = 24.0f;

    std::vector< std::array< uint32_t, 3 * BEVEL_SLOTS > > ComputeBevelSlots( const std::vector< BevelTri >& tris )
    {
        auto sub = []( const RgFloat3D& a, const RgFloat3D& b ) {
            return RgFloat3D{ a.data[ 0 ] - b.data[ 0 ], a.data[ 1 ] - b.data[ 1 ], a.data[ 2 ] - b.data[ 2 ] };
        };
        auto dot = []( const RgFloat3D& a, const RgFloat3D& b ) {
            return a.data[ 0 ] * b.data[ 0 ] + a.data[ 1 ] * b.data[ 1 ] + a.data[ 2 ] * b.data[ 2 ];
        };
        auto lerp = []( const RgFloat3D& a, const RgFloat3D& b, float t ) {
            return RgFloat3D{ a.data[ 0 ] + ( b.data[ 0 ] - a.data[ 0 ] ) * t,
                              a.data[ 1 ] + ( b.data[ 1 ] - a.data[ 1 ] ) * t,
                              a.data[ 2 ] + ( b.data[ 2 ] - a.data[ 2 ] ) * t };
        };
        // closest distance between segments [p0,p1] and [q0,q1]
        auto segSeg = [ & ]( const RgFloat3D& p0, const RgFloat3D& p1, const RgFloat3D& q0, const RgFloat3D& q1 ) {
            const RgFloat3D d1 = sub( p1, p0 ), d2 = sub( q1, q0 ), r = sub( p0, q0 );
            const float     a = dot( d1, d1 ), e = dot( d2, d2 ), f = dot( d2, r );
            float           sc = 0, tc = 0;
            if( a < 1e-8f && e < 1e-8f )
            {
                return std::sqrt( dot( r, r ) );
            }
            if( a < 1e-8f )
            {
                tc = std::clamp( f / e, 0.0f, 1.0f );
            }
            else
            {
                const float c = dot( d1, r );
                if( e < 1e-8f )
                {
                    sc = std::clamp( -c / a, 0.0f, 1.0f );
                }
                else
                {
                    const float b     = dot( d1, d2 );
                    const float denom = a * e - b * b;
                    sc = denom > 1e-8f ? std::clamp( ( b * f - c * e ) / denom, 0.0f, 1.0f ) : 0.0f;
                    tc = ( b * sc + f ) / e;
                    if( tc < 0 )
                    {
                        tc = 0;
                        sc = std::clamp( -c / a, 0.0f, 1.0f );
                    }
                    else if( tc > 1 )
                    {
                        tc = 1;
                        sc = std::clamp( ( b - c ) / a, 0.0f, 1.0f );
                    }
                }
            }
            const RgFloat3D x = sub( lerp( p0, p1, sc ), lerp( q0, q1, tc ) );
            return std::sqrt( dot( x, x ) );
        };

        const std::vector< Crease > creases = FindCreases( tris );

        constexpr float cell = 32.0f;
        auto            key  = []( int x, int y, int z ) {
            return ( uint64_t( uint32_t( x ) & 0x1FFFFF ) << 42 ) | ( uint64_t( uint32_t( y ) & 0x1FFFFF ) << 21 ) |
                   uint64_t( uint32_t( z ) & 0x1FFFFF );
        };
        std::unordered_map< uint64_t, std::vector< uint32_t > > grid;
        for( uint32_t ci = 0; ci < creases.size(); ci++ )
        {
            const Crease& c = creases[ ci ];
            int           lo[ 3 ], hi[ 3 ];
            for( int i = 0; i < 3; i++ )
            {
                lo[ i ] = int( std::floor( std::min( c.a.data[ i ], c.b.data[ i ] ) / cell ) );
                hi[ i ] = int( std::floor( std::max( c.a.data[ i ], c.b.data[ i ] ) / cell ) );
            }
            for( int x = lo[ 0 ]; x <= hi[ 0 ]; x++ )
                for( int y = lo[ 1 ]; y <= hi[ 1 ]; y++ )
                    for( int z = lo[ 2 ]; z <= hi[ 2 ]; z++ )
                        grid[ key( x, y, z ) ].push_back( ci );
        }

        std::vector< std::array< uint32_t, 3 * BEVEL_SLOTS > > result( tris.size() );
        std::vector< uint32_t >                                stamp( creases.size(), UINT32_MAX );

        for( uint32_t t = 0; t < tris.size(); t++ )
        {
            result[ t ].fill( 0 );
            const BevelTri& T = tris[ t ];
            if( dot( T.n, T.n ) < 0.5f )
            {
                continue;
            }
            int lo[ 3 ], hi[ 3 ];
            for( int i = 0; i < 3; i++ )
            {
                const float mn = std::min( { T.p[ 0 ].data[ i ], T.p[ 1 ].data[ i ], T.p[ 2 ].data[ i ] } );
                const float mx = std::max( { T.p[ 0 ].data[ i ], T.p[ 1 ].data[ i ], T.p[ 2 ].data[ i ] } );
                lo[ i ] = int( std::floor( ( mn - BEVEL_MAX_RADIUS ) / cell ) );
                hi[ i ] = int( std::floor( ( mx + BEVEL_MAX_RADIUS ) / cell ) );
            }

            struct Cand
            {
                float    dist;
                uint32_t ci;
            };
            std::vector< Cand > cands;
            for( int x = lo[ 0 ]; x <= hi[ 0 ]; x++ )
                for( int y = lo[ 1 ]; y <= hi[ 1 ]; y++ )
                    for( int z = lo[ 2 ]; z <= hi[ 2 ]; z++ )
                    {
                        auto it = grid.find( key( x, y, z ) );
                        if( it == grid.end() )
                        {
                            continue;
                        }
                        for( uint32_t ci : it->second )
                        {
                            if( stamp[ ci ] == t )
                            {
                                continue;
                            }
                            stamp[ ci ] = t;
                            const Crease& c = creases[ ci ];
                            // a crease of this triangle's face plane
                            if( dot( c.nA, T.n ) < 0.999f || std::abs( dot( sub( c.a, T.p[ 0 ] ), T.n ) ) > 0.1f )
                            {
                                continue;
                            }
                            float d = FLT_MAX;
                            for( int k = 0; k < 3; k++ )
                            {
                                d = std::min( d, segSeg( c.a, c.b, T.p[ k ], T.p[ ( k + 1 ) % 3 ] ) );
                            }
                            if( d <= BEVEL_MAX_RADIUS )
                            {
                                cands.push_back( { d, ci } );
                            }
                        }
                    }

            std::sort( cands.begin(), cands.end(), []( const Cand& x, const Cand& y ) { return x.dist < y.dist; } );

            const RgFloat3D e1 = sub( T.p[ 1 ], T.p[ 0 ] ), e2 = sub( T.p[ 2 ], T.p[ 0 ] );
            const float     g11 = dot( e1, e1 ), g12 = dot( e1, e2 ), g22 = dot( e2, e2 );
            const float     det = g11 * g22 - g12 * g12;
            if( std::abs( det ) < 1e-10f )
            {
                continue;
            }
            auto toST = [ & ]( const RgFloat3D& p ) {
                const RgFloat3D d  = sub( p, T.p[ 0 ] );
                const float     b1 = dot( d, e1 ), b2 = dot( d, e2 );
                return std::pair{ ( b1 * g22 - b2 * g12 ) / det, ( b2 * g11 - b1 * g12 ) / det };
            };

            int slot = 0;
            for( const Cand& cd : cands )
            {
                if( slot >= BEVEL_SLOTS )
                {
                    break;
                }
                const Crease& c   = creases[ cd.ci ];
                RgFloat3D     dir = sub( c.b, c.a );
                const float   len = std::sqrt( dot( dir, dir ) );
                if( len < 0.01f )
                {
                    continue;
                }
                for( float& v : dir.data )
                {
                    v /= len;
                }
                // clip the segment to the part near the triangle, keeps the half floats precise
                float tmin = FLT_MAX, tmax = -FLT_MAX;
                for( int k = 0; k < 3; k++ )
                {
                    const float tp = dot( sub( T.p[ k ], c.a ), dir );
                    tmin = std::min( tmin, tp );
                    tmax = std::max( tmax, tp );
                }
                tmin = std::max( 0.0f, tmin - BEVEL_MAX_RADIUS );
                tmax = std::min( len, tmax + BEVEL_MAX_RADIUS );
                if( tmax <= tmin )
                {
                    continue;
                }
                const RgFloat3D a = { c.a.data[ 0 ] + dir.data[ 0 ] * tmin, c.a.data[ 1 ] + dir.data[ 1 ] * tmin, c.a.data[ 2 ] + dir.data[ 2 ] * tmin };
                const RgFloat3D b = { c.a.data[ 0 ] + dir.data[ 0 ] * tmax, c.a.data[ 1 ] + dir.data[ 1 ] * tmax, c.a.data[ 2 ] + dir.data[ 2 ] * tmax };
                const auto [ sa, ta ] = toST( a );
                const auto [ sb, tb ] = toST( b );
                if( std::max( { std::abs( sa ), std::abs( ta ), std::abs( sb ), std::abs( tb ) } ) > 60000.0f )
                {
                    continue;
                }
                result[ t ][ slot * 3 + 0 ] = PackBevelNormal( c.nB, c.convex );
                result[ t ][ slot * 3 + 1 ] = uint32_t( FloatToHalf( sa ) ) | ( uint32_t( FloatToHalf( ta ) ) << 16 );
                result[ t ][ slot * 3 + 2 ] = uint32_t( FloatToHalf( sb ) ) | ( uint32_t( FloatToHalf( tb ) ) << 16 );
                slot++;
            }
        }
        return result;
    }

    // world normal (packed) -> local normal (packed), for a node transform with rotation / uniform scale
    uint32_t BevelToLocal( uint32_t packed, const RgTransform& tr )
    {
        if( !( packed & BEVEL_VALID ) )
        {
            return 0;
        }
        const float x = ( float( packed & 32767u ) / 32767.0f ) * 2.0f - 1.0f;
        const float y = ( float( ( packed >> 15 ) & 32767u ) / 32767.0f ) * 2.0f - 1.0f;
        RgFloat3D   n = { x, y, 1.0f - std::abs( x ) - std::abs( y ) };
        if( n.data[ 2 ] < 0 )
        {
            const float ox = n.data[ 0 ], oy = n.data[ 1 ];
            n.data[ 0 ] = ( 1.0f - std::abs( oy ) ) * ( ox >= 0 ? 1.0f : -1.0f );
            n.data[ 1 ] = ( 1.0f - std::abs( ox ) ) * ( oy >= 0 ? 1.0f : -1.0f );
        }
        // the shader maps local -> world with the upper 3x3 of the transform (M * n),
        // so the local normal is M^-1 * n (nodes may have non-uniform scale)
        const auto& m   = tr.matrix;
        const float det = m[ 0 ][ 0 ] * ( m[ 1 ][ 1 ] * m[ 2 ][ 2 ] - m[ 1 ][ 2 ] * m[ 2 ][ 1 ] ) -
                          m[ 0 ][ 1 ] * ( m[ 1 ][ 0 ] * m[ 2 ][ 2 ] - m[ 1 ][ 2 ] * m[ 2 ][ 0 ] ) +
                          m[ 0 ][ 2 ] * ( m[ 1 ][ 0 ] * m[ 2 ][ 1 ] - m[ 1 ][ 1 ] * m[ 2 ][ 0 ] );
        if( std::abs( det ) < 1e-12f )
        {
            return 0;
        }
        float inv[ 3 ][ 3 ] = {
            { m[ 1 ][ 1 ] * m[ 2 ][ 2 ] - m[ 1 ][ 2 ] * m[ 2 ][ 1 ], m[ 0 ][ 2 ] * m[ 2 ][ 1 ] - m[ 0 ][ 1 ] * m[ 2 ][ 2 ], m[ 0 ][ 1 ] * m[ 1 ][ 2 ] - m[ 0 ][ 2 ] * m[ 1 ][ 1 ] },
            { m[ 1 ][ 2 ] * m[ 2 ][ 0 ] - m[ 1 ][ 0 ] * m[ 2 ][ 2 ], m[ 0 ][ 0 ] * m[ 2 ][ 2 ] - m[ 0 ][ 2 ] * m[ 2 ][ 0 ], m[ 0 ][ 2 ] * m[ 1 ][ 0 ] - m[ 0 ][ 0 ] * m[ 1 ][ 2 ] },
            { m[ 1 ][ 0 ] * m[ 2 ][ 1 ] - m[ 1 ][ 1 ] * m[ 2 ][ 0 ], m[ 0 ][ 1 ] * m[ 2 ][ 0 ] - m[ 0 ][ 0 ] * m[ 2 ][ 1 ], m[ 0 ][ 0 ] * m[ 1 ][ 1 ] - m[ 0 ][ 1 ] * m[ 1 ][ 0 ] },
        };
        RgFloat3D l;
        for( int i = 0; i < 3; i++ )
        {
            l.data[ i ] = ( inv[ i ][ 0 ] * n.data[ 0 ] + inv[ i ][ 1 ] * n.data[ 1 ] + inv[ i ][ 2 ] * n.data[ 2 ] ) / det;
        }
        return PackBevelNormal( l, ( packed & BEVEL_CONVEX ) != 0 );
    }

    RgFloat3D TransformPoint( const RgTransform& tr, const float p[ 3 ] )
    {
        RgFloat3D r;
        for( int i = 0; i < 3; i++ )
        {
            r.data[ i ] = tr.matrix[ i ][ 0 ] * p[ 0 ] + tr.matrix[ i ][ 1 ] * p[ 1 ] +
                          tr.matrix[ i ][ 2 ] * p[ 2 ] + tr.matrix[ i ][ 3 ];
        }
        return r;
    }

    // Per vertex: average the distinct face planes that meet at its position within
    // the angle of the vertex's own face. Planes are counted once, so a face split into
    // several triangles doesn't outweigh its neighbours.
    void SmoothNormals( std::vector< RgPrimitiveVertex >& vertices,
                        const std::vector< uint32_t >&    indices,
                        float                             cosThreshold )
    {
        const size_t triCount = indices.size() / 3;
        if( triCount == 0 )
        {
            return;
        }

        auto toVec = []( const float* f ) { return RgFloat3D{ f[ 0 ], f[ 1 ], f[ 2 ] }; };
        auto sub   = []( const RgFloat3D& a, const RgFloat3D& b ) {
            return RgFloat3D{ a.data[ 0 ] - b.data[ 0 ], a.data[ 1 ] - b.data[ 1 ], a.data[ 2 ] - b.data[ 2 ] };
        };
        auto dot = []( const RgFloat3D& a, const RgFloat3D& b ) {
            return a.data[ 0 ] * b.data[ 0 ] + a.data[ 1 ] * b.data[ 1 ] + a.data[ 2 ] * b.data[ 2 ];
        };

        std::vector< RgFloat3D > faceNormals( triCount );
        std::vector< bool >      faceValid( triCount );
        for( size_t t = 0; t < triCount; t++ )
        {
            const RgFloat3D p0 = toVec( vertices[ indices[ t * 3 + 0 ] ].position );
            const RgFloat3D p1 = toVec( vertices[ indices[ t * 3 + 1 ] ].position );
            const RgFloat3D p2 = toVec( vertices[ indices[ t * 3 + 2 ] ].position );
            const RgFloat3D e1 = sub( p1, p0 ), e2 = sub( p2, p0 );
            RgFloat3D       n  = {
                e1.data[ 1 ] * e2.data[ 2 ] - e1.data[ 2 ] * e2.data[ 1 ],
                e1.data[ 2 ] * e2.data[ 0 ] - e1.data[ 0 ] * e2.data[ 2 ],
                e1.data[ 0 ] * e2.data[ 1 ] - e1.data[ 1 ] * e2.data[ 0 ],
            };
            const float len = std::sqrt( dot( n, n ) );
            faceValid[ t ]  = len > 1e-8f;
            if( faceValid[ t ] )
            {
                n.data[ 0 ] /= len, n.data[ 1 ] /= len, n.data[ 2 ] /= len;
            }
            faceNormals[ t ] = n;
        }

        struct Key
        {
            int64_t x, y, z;
            bool    operator==( const Key& o ) const { return x == o.x && y == o.y && z == o.z; }
        };
        struct KeyHash
        {
            size_t operator()( const Key& k ) const
            {
                return std::hash< int64_t >{}( k.x * 73856093 ^ k.y * 19349663 ^ k.z * 83492791 );
            }
        };
        auto keyOf = []( const float* p ) {
            constexpr float q = 64.0f;
            return Key{ int64_t( std::llround( p[ 0 ] * q ) ),
                        int64_t( std::llround( p[ 1 ] * q ) ),
                        int64_t( std::llround( p[ 2 ] * q ) ) };
        };

        std::unordered_map< Key, std::vector< uint32_t >, KeyHash > trisAtPosition;
        std::vector< int64_t >                                      ownFace( vertices.size(), -1 );
        for( size_t t = 0; t < triCount; t++ )
        {
            if( !faceValid[ t ] )
            {
                continue;
            }
            for( int c = 0; c < 3; c++ )
            {
                const uint32_t vi = indices[ t * 3 + c ];
                trisAtPosition[ keyOf( vertices[ vi ].position ) ].push_back( uint32_t( t ) );
                if( ownFace[ vi ] < 0 )
                {
                    ownFace[ vi ] = int64_t( t );
                }
            }
        }

        std::vector< RgFloat3D > planes;
        for( size_t vi = 0; vi < vertices.size(); vi++ )
        {
            if( ownFace[ vi ] < 0 )
            {
                continue;
            }
            const RgFloat3D& own = faceNormals[ ownFace[ vi ] ];

            planes.clear();
            for( uint32_t t : trisAtPosition[ keyOf( vertices[ vi ].position ) ] )
            {
                const RgFloat3D& n = faceNormals[ t ];
                if( dot( n, own ) < cosThreshold )
                {
                    continue;
                }
                if( std::ranges::none_of( planes, [ & ]( const RgFloat3D& p ) { return dot( p, n ) > 0.9999f; } ) )
                {
                    planes.push_back( n );
                }
            }

            RgFloat3D sum = { 0, 0, 0 };
            for( const auto& p : planes )
            {
                sum.data[ 0 ] += p.data[ 0 ], sum.data[ 1 ] += p.data[ 1 ], sum.data[ 2 ] += p.data[ 2 ];
            }
            const float len = std::sqrt( dot( sum, sum ) );
            const RgFloat3D n = len > 1e-6f ? RgFloat3D{ sum.data[ 0 ] / len, sum.data[ 1 ] / len, sum.data[ 2 ] / len } : own;

            vertices[ vi ].normal[ 0 ] = n.data[ 0 ];
            vertices[ vi ].normal[ 1 ] = n.data[ 1 ];
            vertices[ vi ].normal[ 2 ] = n.data[ 2 ];
        }
    }

    std::vector< uint32_t > GatherIndices( const cgltf_primitive& prim,
                                           const cgltf_node&      node,
                                           std::string_view       gltfPath )
    {
        if( prim.indices->is_sparse )
        {
            debug::Warning( "{}: Ignoring primitive of ...->{}->{}: Indices: Sparse accessors are "
                            "not supported",
                            gltfPath,
                            NodeName( node.parent ),
                            NodeName( node ) );
            return {};
        }

        std::vector< uint32_t > primIndices( prim.indices->count );

        for( size_t k = 0; k < prim.indices->count; k++ )
        {
            uint32_t resolved;

            if( !cgltf_accessor_read_uint( prim.indices, k, &resolved, 1 ) )
            {
                debug::Warning(
                    "{}: Ignoring primitive of ...->{}->{}: Indices: cgltf_accessor_read_uint fail",
                    gltfPath,
                    NodeName( node.parent ),
                    NodeName( node ) );
                return {};
            }

            primIndices[ k ] = resolved;
        }

        return primIndices;
    }

    std::string MakePTextureName( const cgltf_material&              mat,
                                  std::span< std::filesystem::path > fallbacks )
    {
        const cgltf_texture* t = mat.pbr_metallic_roughness.base_color_texture.texture;

        if( t && t->image && t->image->name )
        {
            std::string name = t->image->name;

            if( t->image->uri )
            {
                if( !std::string_view( t->image->uri )
                         .starts_with( TEXTURES_FOLDER_JUNCTION_PREFIX ) )
                {
                    debug::Warning( "Suspicious URI \"{}\" of an image with name \"{}\": "
                                    "If \"name\" field is provided, assumed that it's "
                                    "the original game texture. "
                                    "So expecting URI to start with {}. "
                                    "Texture overloading is disabled for this texture",
                                    t->image->uri,
                                    t->image->name,
                                    TEXTURES_FOLDER_JUNCTION_PREFIX );
                }
            }

            return name;
        }

        for( const auto& f : fallbacks )
        {
            if( !f.empty() )
            {
                return f.string();
            }
        }

        return "";
    }

    struct UploadTexturesResult
    {
        RgColor4DPacked32 color        = Utils::PackColor( 255, 255, 255, 255 );
        float             emissiveMult = 0.0f;
        std::string       pTextureName;
        float             metallicFactor  = 0.0f;
        float             roughnessFactor = 1.0f;
    };

    UploadTexturesResult UploadTextures( VkCommandBuffer              cmd,
                                         uint32_t                     frameIndex,
                                         const cgltf_material*        mat,
                                         TextureManager&              textureManager,
                                         const std::filesystem::path& gltfFolder,
                                         std::string_view             gltfPath )
    {
        if( mat == nullptr )
        {
            return {};
        }

        if( !mat->has_pbr_metallic_roughness )
        {
            debug::Warning( "{}: Ignoring material \"{}\":"
                            "Can't find PBR Metallic-Roughness",
                            gltfPath,
                            Utils::SafeCstr( mat->name ) );
            return {};
        }

        // clang-format off
        std::filesystem::path fullPaths[] = {
            std::filesystem::path(),
            std::filesystem::path(),
            std::filesystem::path(),
            std::filesystem::path(),
        };
        SamplerManager::Handle samplers[] = {
            SamplerManager::Handle( RG_SAMPLER_FILTER_AUTO, RG_SAMPLER_ADDRESS_MODE_REPEAT, RG_SAMPLER_ADDRESS_MODE_REPEAT ),
            SamplerManager::Handle( RG_SAMPLER_FILTER_AUTO, RG_SAMPLER_ADDRESS_MODE_REPEAT, RG_SAMPLER_ADDRESS_MODE_REPEAT ),
            SamplerManager::Handle( RG_SAMPLER_FILTER_AUTO, RG_SAMPLER_ADDRESS_MODE_REPEAT, RG_SAMPLER_ADDRESS_MODE_REPEAT ),
            SamplerManager::Handle( RG_SAMPLER_FILTER_AUTO, RG_SAMPLER_ADDRESS_MODE_REPEAT, RG_SAMPLER_ADDRESS_MODE_REPEAT ),
        };
        static_assert( std::size( fullPaths ) == TEXTURES_PER_MATERIAL_COUNT );
        static_assert( std::size( samplers ) == TEXTURES_PER_MATERIAL_COUNT );
        // clang-format on


        const std::pair< int, const cgltf_texture_view& > txds[] = {
            {
                TEXTURE_ALBEDO_ALPHA_INDEX,
                mat->pbr_metallic_roughness.base_color_texture,
            },
            {
                TEXTURE_OCCLUSION_ROUGHNESS_METALLIC_INDEX,
                mat->pbr_metallic_roughness.metallic_roughness_texture,
            },
            {
                TEXTURE_NORMAL_INDEX,
                mat->normal_texture,
            },
            {
                TEXTURE_EMISSIVE_INDEX,
                mat->emissive_texture,
            },
        };
        static_assert( std::size( txds ) == TEXTURES_PER_MATERIAL_COUNT );

        RgTextureSwizzling pbrSwizzling = RG_TEXTURE_SWIZZLING_NULL_ROUGHNESS_METALLIC;
        {
            cgltf_texture* texRM = mat->pbr_metallic_roughness.metallic_roughness_texture.texture;
            cgltf_texture* texO  = mat->occlusion_texture.texture;

            if( texRM && texRM->image )
            {
                if( texO && texO->image )
                {
                    if( texRM->image == texO->image )
                    {
                        pbrSwizzling = RG_TEXTURE_SWIZZLING_OCCLUSION_ROUGHNESS_METALLIC;
                    }
                    else
                    {
                        debug::Warning( "{}: Ignoring occlusion image \"{}\" of material \"{}\": "
                                        "Occlusion should be in the Red channel of "
                                        "Metallic-Roughness image \"{}\"",
                                        gltfPath,
                                        Utils::SafeCstr( texO->image->uri ),
                                        Utils::SafeCstr( mat->name ),
                                        Utils::SafeCstr( texRM->image->uri ) );
                    }
                }
            }
            else
            {
                if( texO && texO->image )
                {
                    debug::Warning( "{}: Ignoring occlusion image \"{}\" of material \"{}\": "
                                    "Occlusion should be in the Red channel of Metallic-Roughness "
                                    "image which doesn't exist on this material",
                                    gltfPath,
                                    Utils::SafeCstr( texO->image->uri ),
                                    Utils::SafeCstr( mat->name ) );
                }
            }
        }


        // https://registry.khronos.org/glTF/specs/2.0/glTF-2.0.html#_sampler_magfilter
        constexpr auto makeRgSamplerFilter = []( int magFilter ) {
            return magFilter == 9728   ? RG_SAMPLER_FILTER_NEAREST
                   : magFilter == 9729 ? RG_SAMPLER_FILTER_LINEAR
                                       : RG_SAMPLER_FILTER_AUTO;
        };
        constexpr auto makeRgSamplerAddrMode = []( int wrap ) {
            return wrap == 33071 ? RG_SAMPLER_ADDRESS_MODE_CLAMP : RG_SAMPLER_ADDRESS_MODE_REPEAT;
        };

        for( const auto& [ index, txview ] : txds )
        {
            if( !txview.texture || !txview.texture->image )
            {
                continue;
            }

            if( txview.texcoord != 0 )
            {
                debug::Warning(
                    "{}: Ignoring texture {} of material \"{}\":"
                    "Only one layer of texture coordinates supported. Found TEXCOORD_{}",
                    gltfPath,
                    Utils::SafeCstr( txview.texture->name ),
                    Utils::SafeCstr( mat->name ),
                    txview.texcoord );
                continue;
            }

            if( Utils::IsCstrEmpty( txview.texture->image->uri ) )
            {
                debug::Warning( "{}: Ignoring texture {} of material \"{}\": "
                                "Texture's image URI is empty",
                                gltfPath,
                                Utils::SafeCstr( txview.texture->name ),
                                Utils::SafeCstr( mat->name ) );
                continue;
            }

            fullPaths[ index ] = gltfFolder / Utils::SafeCstr( txview.texture->image->uri );

            if( txview.texture->sampler )
            {
                samplers[ index ] = SamplerManager::Handle(
                    makeRgSamplerFilter( txview.texture->sampler->mag_filter ),
                    makeRgSamplerAddrMode( txview.texture->sampler->wrap_s ),
                    makeRgSamplerAddrMode( txview.texture->sampler->wrap_t ) );
            }
        }


        std::string materialName = MakePTextureName( *mat, fullPaths );

        // if fullPaths are empty
        if( !materialName.empty() )
        {
            textureManager.TryCreateImportedMaterial(
                cmd, frameIndex, materialName, fullPaths, samplers, pbrSwizzling );
        }

        if( auto t = mat->pbr_metallic_roughness.metallic_roughness_texture.texture )
        {
            if( t->image )
            {
                if( std::abs( mat->pbr_metallic_roughness.metallic_factor - 1.0f ) > 0.01f ||
                    std::abs( mat->pbr_metallic_roughness.roughness_factor - 1.0f ) > 0.01f )
                {
                    debug::Warning(
                        "{}: Texture with image \"{}\" of material \"{}\" has "
                        "metallic / roughness factors that are not 1.0. These values are "
                        "used by RTGL1 only if surface doesn't have PBR texture",
                        gltfPath,
                        Utils::SafeCstr( t->image->uri ),
                        Utils::SafeCstr( mat->name ) );
                }
            }
        }

        return UploadTexturesResult{
            .color = Utils::PackColorFromFloat( mat->pbr_metallic_roughness.base_color_factor ),
            .emissiveMult    = Utils::Luminance( mat->emissive_factor ),
            .pTextureName    = std::move( materialName ),
            .metallicFactor  = mat->pbr_metallic_roughness.metallic_factor,
            .roughnessFactor = mat->pbr_metallic_roughness.roughness_factor,
        };
    }

}

// one vertex per triangle corner, carrying the crease slots (see ComputeBevelSlots);
// creases only between triangles of this primitive, in its local space
void MakeBevelVertices( const RgPrimitiveVertex*          vertices,
                        uint32_t                          vertexCount,
                        const uint32_t*                   indices,
                        uint32_t                          indexCount,
                        std::vector< RgPrimitiveVertex >& outVertices,
                        std::vector< uint32_t >&          outIndices )
{
    const uint32_t count = indices ? indexCount : vertexCount;
    auto           at    = [ & ]( uint32_t c ) { return indices ? indices[ c ] : c; };

    std::vector< BevelTri > tris;
    tris.reserve( count / 3 );
    for( uint32_t t = 0; t + 2 < count; t += 3 )
    {
        BevelTri b = {};
        for( int k = 0; k < 3; k++ )
        {
            const auto& p = vertices[ at( t + k ) ].position;
            b.p[ k ]      = { p[ 0 ], p[ 1 ], p[ 2 ] };
        }
        const RgFloat3D e1 = { b.p[ 1 ].data[ 0 ] - b.p[ 0 ].data[ 0 ], b.p[ 1 ].data[ 1 ] - b.p[ 0 ].data[ 1 ], b.p[ 1 ].data[ 2 ] - b.p[ 0 ].data[ 2 ] };
        const RgFloat3D e2 = { b.p[ 2 ].data[ 0 ] - b.p[ 0 ].data[ 0 ], b.p[ 2 ].data[ 1 ] - b.p[ 0 ].data[ 1 ], b.p[ 2 ].data[ 2 ] - b.p[ 0 ].data[ 2 ] };
        RgFloat3D       n  = { e1.data[ 1 ] * e2.data[ 2 ] - e1.data[ 2 ] * e2.data[ 1 ],
                               e1.data[ 2 ] * e2.data[ 0 ] - e1.data[ 0 ] * e2.data[ 2 ],
                               e1.data[ 0 ] * e2.data[ 1 ] - e1.data[ 1 ] * e2.data[ 0 ] };
        const float     l  = std::sqrt( n.data[ 0 ] * n.data[ 0 ] + n.data[ 1 ] * n.data[ 1 ] + n.data[ 2 ] * n.data[ 2 ] );
        if( l > 0 )
        {
            for( float& c : n.data )
            {
                c /= l;
            }
        }
        b.n = n;
        tris.push_back( b );
    }

    const auto slots = ComputeBevelSlots( tris );

    outVertices.clear();
    outIndices.clear();
    outVertices.reserve( tris.size() * 3 );
    outIndices.reserve( tris.size() * 3 );
    for( uint32_t c = 0; c < tris.size() * 3; c++ )
    {
        RgPrimitiveVertex v    = vertices[ at( c ) ];
        const auto&       slot = slots[ c / 3 ];
        switch( c % 3 )
        {
            case 0: v._padding0 = slot[ 1 ]; v._padding2 = slot[ 0 ]; break;
            case 1: v._padding0 = slot[ 2 ]; v._padding2 = slot[ 3 ]; break;
            default: v._padding0 = slot[ 4 ]; v._padding2 = slot[ 5 ]; break;
        }
        outVertices.push_back( v );
        outIndices.push_back( c );
    }
}
}

RTGL1::GltfImporter::GltfImporter( const std::filesystem::path& _gltfPath,
                                   const RgTransform&           _worldTransform,
                                   float                        _oneGameUnitInMeters )
    : data( nullptr )
    , gltfPath( _gltfPath.string() )
    , gltfFolder( _gltfPath.parent_path() )
    , oneGameUnitInMeters( _oneGameUnitInMeters )
{
    // An empty map during disconnect/transition intentionally clears the scene.
    if( _gltfPath.empty() )
    {
        return;
    }
    cgltf_result  r{ cgltf_result_success };
    cgltf_options options{};
    cgltf_data*   parsedData{ nullptr };

    struct FreeIfFail
    {
        cgltf_data** data;
        cgltf_data** parsedData;
        ~FreeIfFail()
        {
            if( *data == nullptr )
            {
                cgltf_free( *parsedData );
            }
        }
    } tmp = { &data, &parsedData };

    r = cgltf_parse_file( &options, gltfPath.c_str(), &parsedData );
    if( r == cgltf_result_file_not_found )
    {
        debug::Warning( "{}: Can't find a file, no static scene will be present", gltfPath );
        return;
    }
    else if( r != cgltf_result_success )
    {
        debug::Warning(
            "{}: cgltf_parse_file. Error code: {} {}", gltfPath, int( r ), CgltfErrorName( r ) );
        return;
    }

    r = cgltf_load_buffers( &options, parsedData, gltfPath.c_str() );
    if( r != cgltf_result_success )
    {
        debug::Warning(
            "{}: cgltf_load_buffers. Error code: {} {}. URI-s for .bin buffers might be incorrect",
            gltfPath,
            int( r ),
            CgltfErrorName( r ) );
        return;
    }

    r = cgltf_validate( parsedData );
    if( r != cgltf_result_success )
    {
        debug::Warning(
            "{}: cgltf_validate. Error code: {} {}", gltfPath, int( r ), CgltfErrorName( r ) );
        return;
    }

    if( parsedData->scenes_count == 0 )
    {
        debug::Warning( "{}: {}", gltfPath, "No scenes found" );
        return;
    }

    if( parsedData->scene == nullptr )
    {
        debug::Warning( "{}: {}", gltfPath, "No default scene, using first" );
        parsedData->scene = &parsedData->scenes[ 0 ];
    }

    cgltf_node* mainNode = FindMainRootNode( parsedData );

    if( !mainNode )
    {
        debug::Warning(
            "{}: {}", gltfPath, "No \"" RTGL1_MAIN_ROOT_NODE "\" node in the default scene" );
        return;
    }

    ApplyInverseWorldTransform( *mainNode, _worldTransform );

    data = parsedData;
}

RTGL1::GltfImporter::~GltfImporter()
{
    cgltf_free( data );
}

void RTGL1::GltfImporter::UploadToScene( VkCommandBuffer           cmd,
                                         uint32_t                  frameIndex,
                                         Scene&                    scene,
                                         TextureManager&           textureManager,
                                         const TextureMetaManager& textureMeta ) const
{
    cgltf_node* mainNode = FindMainRootNode( data );
    if( !mainNode )
    {
        return;
    }

    if( mainNode->mesh || mainNode->light )
    {
        debug::Warning( "{}: Main node ({}) should not have meshes / lights. Ignoring",
                        gltfPath,
                        mainNode->name );
    }

    // meshes
    // edge bevels: creases between faces of the whole static scene
    std::unordered_map< const cgltf_primitive*, std::pair< size_t, RgTransform > > bevelOffsets;
    std::vector< std::array< uint32_t, 3 * BEVEL_SLOTS > >                        bevelData;
    {
        std::vector< BevelTri > tris;
        for( cgltf_node* srcNode : std::span( mainNode->children, mainNode->children_count ) )
        {
            if( !srcNode || !srcNode->mesh || Utils::IsCstrEmpty( srcNode->name ) )
            {
                continue;
            }
            const RgTransform tr = MakeRgTransformFromGltfNode( *srcNode );
            for( uint32_t i = 0; i < srcNode->mesh->primitives_count; i++ )
            {
                const cgltf_primitive& srcPrim = srcNode->mesh->primitives[ i ];
                if( srcPrim.material && srcPrim.material->alpha_mode != cgltf_alpha_mode_opaque )
                {
                    continue;
                }
                const auto v   = GatherVertices( srcPrim, *srcNode, gltfPath );
                const auto idx = GatherIndices( srcPrim, *srcNode, gltfPath );
                if( v.empty() || idx.empty() )
                {
                    continue;
                }
                bevelOffsets[ &srcPrim ] = { tris.size(), tr };
                for( size_t t = 0; t + 2 < idx.size(); t += 3 )
                {
                    BevelTri b = {};
                    for( int k = 0; k < 3; k++ )
                    {
                        b.p[ k ] = TransformPoint( tr, v[ idx[ t + k ] ].position );
                    }
                    const RgFloat3D e1 = { b.p[ 1 ].data[ 0 ] - b.p[ 0 ].data[ 0 ], b.p[ 1 ].data[ 1 ] - b.p[ 0 ].data[ 1 ], b.p[ 1 ].data[ 2 ] - b.p[ 0 ].data[ 2 ] };
                    const RgFloat3D e2 = { b.p[ 2 ].data[ 0 ] - b.p[ 0 ].data[ 0 ], b.p[ 2 ].data[ 1 ] - b.p[ 0 ].data[ 1 ], b.p[ 2 ].data[ 2 ] - b.p[ 0 ].data[ 2 ] };
                    RgFloat3D       n  = { e1.data[ 1 ] * e2.data[ 2 ] - e1.data[ 2 ] * e2.data[ 1 ],
                                           e1.data[ 2 ] * e2.data[ 0 ] - e1.data[ 0 ] * e2.data[ 2 ],
                                           e1.data[ 0 ] * e2.data[ 1 ] - e1.data[ 1 ] * e2.data[ 0 ] };
                    const float     l  = std::sqrt( n.data[ 0 ] * n.data[ 0 ] + n.data[ 1 ] * n.data[ 1 ] + n.data[ 2 ] * n.data[ 2 ] );
                    if( l > 0 )
                    {
                        for( float& c : n.data )
                        {
                            c /= l;
                        }
                    }
                    b.n = n;
                    tris.push_back( b );
                }
            }
        }
        bevelData = ComputeBevelSlots( tris );
        {
            size_t withSlots = 0;
            for( const auto& sl : bevelData )
            {
                withSlots += ( sl[ 0 ] != 0 ) ? 1 : 0;
            }
            debug::Info( "{}: bevels: {} triangles, {} with creases", gltfPath, tris.size(), withSlots );
        }
        debug::Verbose( "{}: bevel edges computed for {} triangles", gltfPath, tris.size() );
    }

    for( cgltf_node* srcNode : std::span( mainNode->children, mainNode->children_count ) )
    {
        if( !srcNode || !srcNode->mesh )
        {
            continue;
        }

        if( Utils::IsCstrEmpty( srcNode->name ) )
        {
            debug::Warning( "{}: Found srcMesh with null name (a child node of {}). Ignoring",
                            gltfPath,
                            mainNode->name );
            continue;
        }

        if( srcNode->children_count > 0 )
        {
            debug::Warning( "{}: Found a child nodes of {}->{}. Ignoring them",
                            gltfPath,
                            mainNode->name,
                            srcNode->name );
        }
        
        auto primitiveExtra = json_parser::ReadStringAs< PrimitiveExtraInfo >(
            Utils::SafeCstr( srcNode->extras.data ) );

        // TODO: really bad way to reduce hash64 to 32 bits
        RgMeshInfo dstMesh = {
            .uniqueObjectID =
                uint32_t( std::hash< std::string_view >{}( srcNode->name ) % UINT32_MAX ),
            .pMeshName    = srcNode->name,
            .transform    = MakeRgTransformFromGltfNode( *srcNode ),
            .isExportable = true,
        };

        for( uint32_t i = 0; i < srcNode->mesh->primitives_count; i++ )
        {
            const cgltf_primitive& srcPrim = srcNode->mesh->primitives[ i ];

            auto vertices = GatherVertices( srcPrim, *srcNode, gltfPath );
            if( vertices.empty() )
            {
                continue;
            }

            auto indices = GatherIndices( srcPrim, *srcNode, gltfPath );
            if( indices.empty() )
            {
                continue;
            }


            RgMeshPrimitiveFlags dstFlags = 0;

            if( srcPrim.material )
            {
                if( srcPrim.material->alpha_mode == cgltf_alpha_mode_mask )
                {
                    dstFlags |= RG_MESH_PRIMITIVE_ALPHA_TESTED;
                }
                else if( srcPrim.material->alpha_mode == cgltf_alpha_mode_blend )
                {
                    debug::Warning(
                        "{}: Ignoring primitive of ...->{}->{}: Found blend material, "
                        "so it requires to be uploaded each frame, and not once on load",
                        gltfPath,
                        NodeName( srcNode->parent ),
                        NodeName( srcNode ) );
                    continue;
                    dstFlags |= RG_MESH_PRIMITIVE_TRANSLUCENT;
                }
            }


            auto matinfo = UploadTextures(
                cmd, frameIndex, srcPrim.material, textureManager, gltfFolder, gltfPath );

            auto primname = std::to_string( i );

            RgEditorInfo editorInfo = {};

            RgMeshPrimitiveInfo dstPrim = {
                .pPrimitiveNameInMesh = primname.c_str(),
                .primitiveIndexInMesh = uint32_t( i ),
                .flags                = dstFlags,
                .pVertices            = vertices.data(),
                .vertexCount          = uint32_t( vertices.size() ),
                .pIndices             = indices.empty() ? nullptr : indices.data(),
                .indexCount           = uint32_t( indices.size() ),
                .pTextureName         = matinfo.pTextureName.c_str(),
                .textureFrame         = 0,
                .color                = matinfo.color,
                .emissive             = matinfo.emissiveMult,
                .pEditorInfo          = &editorInfo,
            };

            textureMeta.Modify( dstPrim, editorInfo, true );
            {
                // glTF material factors, unless textures.json (global, per-map or a live
                // editor override) sets the value explicitly: exported maps carry only
                // default factors, so otherwise world materials could never be tuned
                const auto meta = textureMeta.Access( matinfo.pTextureName.c_str() );
                auto isSet = [ & ]( bool TextureMeta::*field ) { return meta && ( *meta ).*field; };

                editorInfo.pbrInfoExists = true;
                editorInfo.pbrInfo       = {
                          .metallicDefault  = isSet( &TextureMeta::metallicExplicit )
                                                  ? Utils::Saturate( meta->metallicDefault )
                                                  : matinfo.metallicFactor,
                          .roughnessDefault = isSet( &TextureMeta::roughnessExplicit )
                                                  ? Utils::Saturate( meta->roughnessDefault )
                                                  : matinfo.roughnessFactor,
                };
            }

            // smooth normals across faces of curved brushes (e.g. cylinders)
            {
                const auto  meta  = textureMeta.Access( matinfo.pTextureName.c_str() );
                const float angle = meta ? meta->smoothNormalsAngle : TextureMeta{}.smoothNormalsAngle;
                const bool  forced =
                    meta && ( meta->forceGenerateNormals || meta->forceExactNormals );

                if( angle > 0.0f && !forced &&
                    !( dstPrim.flags & RG_MESH_PRIMITIVE_FORCE_EXACT_NORMALS ) )
                {
                    SmoothNormals( vertices, indices, std::cos( Utils::DegToRad( angle ) ) );
                    dstPrim.flags |= RG_MESH_PRIMITIVE_DONT_GENERATE_NORMALS;
                }
            }

            // edge bevels: one vertex per triangle corner to carry the per-edge data
            if( auto it = bevelOffsets.find( &srcPrim ); it != bevelOffsets.end() )
            {
                const auto [ offset, tr ] = it->second;
                std::vector< RgPrimitiveVertex > unindexed;
                unindexed.reserve( indices.size() );
                for( size_t c = 0; c < indices.size(); c++ )
                {
                    RgPrimitiveVertex v    = vertices[ indices[ c ] ];
                    const auto&       slot = bevelData[ offset + c / 3 ];
                    // slot layout over the 3 corners (see VertexData.inl makeTriangle):
                    // a: pos.w = s0.p0, pad = s0.n;  b: pos.w = s0.p1, pad = s1.n;  c: pos.w = s1.p0, pad = s1.p1
                    switch( c % 3 )
                    {
                        case 0:
                            v._padding0 = slot[ 1 ];
                            v._padding2 = BevelToLocal( slot[ 0 ], tr );
                            break;
                        case 1:
                            v._padding0 = slot[ 2 ];
                            v._padding2 = BevelToLocal( slot[ 3 ], tr );
                            break;
                        default:
                            v._padding0 = slot[ 4 ];
                            v._padding2 = slot[ 5 ];
                            break;
                    }
                    unindexed.push_back( v );
                }
                vertices = std::move( unindexed );
                for( size_t c = 0; c < indices.size(); c++ )
                {
                    indices[ c ] = uint32_t( c );
                }
                dstPrim.pVertices   = vertices.data();
                dstPrim.vertexCount = uint32_t( vertices.size() );
                dstPrim.pIndices    = indices.data();
                dstPrim.flags |= RG_MESH_PRIMITIVE_BEVEL_EDGES;
            }

            if( primitiveExtra.isGlass )
            {
                dstPrim.flags |= RG_MESH_PRIMITIVE_GLASS;
            }

            if( primitiveExtra.isMirror )
            {
                dstPrim.flags |= RG_MESH_PRIMITIVE_MIRROR;
            }

            if( primitiveExtra.isWater )
            {
                dstPrim.flags |= RG_MESH_PRIMITIVE_WATER;
            }

            if( primitiveExtra.isSkyVisibility )
            {
                dstPrim.flags |= RG_MESH_PRIMITIVE_SKY_VISIBILITY;
            }

            if( primitiveExtra.isAcid )
            {
                dstPrim.flags |= RG_MESH_PRIMITIVE_ACID;
            }

            if( primitiveExtra.isThinMedia )
            {
                dstPrim.flags |= RG_MESH_PRIMITIVE_THIN_MEDIA;
            }

            auto r = scene.UploadPrimitive( frameIndex, dstMesh, dstPrim, textureManager, true );


            if( !( r == UploadResult::Static || r == UploadResult::ExportableStatic ) )
            {
                assert( 0 );
            }
        }
    }

    bool     foundLight = false;
    bool     directionalSeen = false;
    uint64_t counter    = 0;

    bool editorOwnsLights = false;
    if( auto editor = json_parser::ReadEditorGltf( gltfPath );
        editor && editor->rt_suppress_original_lights )
    {
        editorOwnsLights = true;
        for( const EditorGltfLight& light : editor->rt_editor_lights )
        {
            uint64_t uniqueId = UINT64_MAX - counter++;
            if( !light.rt_editor_id.empty() )
            {
                try
                {
                    uniqueId = std::stoull( light.rt_editor_id );
                }
                catch( const std::exception& )
                {
                    uniqueId = std::hash< std::string >{}( light.rt_editor_id );
                }
            }
            const RgLightExtraInfo extra = {
                .exists = true,
                .lightstyle = std::clamp( light.lightstyle, 0, 63 ),
                .isVolumetric = light.isVolumetric,
            };
            const auto color = Utils::PackColor( light.color[ 0 ],
                                                 light.color[ 1 ],
                                                 light.color[ 2 ],
                                                 255 );
            const RgFloat3D position{ RG_ACCESS_VEC3( light.position ) };
            const RgFloat3D direction =
                Utils::SafeNormalize( RgFloat3D{ RG_ACCESS_VEC3( light.direction ) },
                                      { 0, 0, -1 } );

            if( light.type == "directional" )
            {
                if( !live_editor_logic::AcceptUniqueDirectionalLight( true, directionalSeen ) )
                {
                    debug::Warning(
                        "{}: Ignoring additional editor directional light \"{}\"; only one sun is supported",
                        gltfPath,
                        light.name );
                    continue;
                }
                RgDirectionalLightUploadInfo info = {
                    .uniqueID = uniqueId,
                    .isExportable = true,
                    .extra = extra,
                    .color = color,
                    .intensity = std::max( light.intensity, 0.0f ),
                    .direction = direction,
                    .angularDiameterDegrees =
                        std::max( light.rt_angular_diameter_degrees, 0.0f ),
                };
                scene.UploadLight( frameIndex, &info, nullptr, true );
            }
            else if( light.type == "spot" )
            {
                RgSpotLightUploadInfo info = {
                    .uniqueID = uniqueId,
                    .isExportable = true,
                    .extra = extra,
                    .color = color,
                    .intensity = std::max( light.intensity, 0.0f ),
                    .position = position,
                    .direction = direction,
                    .radius = std::max( light.rt_source_radius, 0.0f ),
                    .angleOuter = std::max( light.outerConeAngle, 0.0f ),
                    .angleInner = std::clamp( light.innerConeAngle,
                                              0.0f,
                                              std::max( light.outerConeAngle, 0.0f ) ),
                };
                scene.UploadLight( frameIndex, &info, nullptr, true );
            }
            else
            {
                RgSphericalLightUploadInfo info = {
                    .uniqueID = uniqueId,
                    .isExportable = true,
                    .extra = extra,
                    .color = color,
                    .intensity = std::max( light.intensity, 0.0f ),
                    .position = position,
                    .radius = std::max( light.rt_source_radius, 0.0f ),
                };
                scene.UploadLight( frameIndex, &info, nullptr, true );
            }
            foundLight = true;
        }
    }

    // lights
    for( cgltf_node* srcNode : editorOwnsLights
                                   ? std::span< cgltf_node* >{}
                                   : std::span( mainNode->children, mainNode->children_count ) )
    {
        if( !srcNode || !srcNode->light )
        {
            continue;
        }

        if( srcNode->children_count > 0 )
        {
            debug::Warning( "{}: Found a child nodes of {}->{}. Ignoring them",
                            gltfPath,
                            mainNode->name,
                            srcNode->name );
        }

        constexpr auto candelaToLuminousFlux = []( float lumensPerSteradian ) {
            // to lumens
            return lumensPerSteradian * ( 4 * float( Utils::M_PI ) );
        };

        auto makeExtras = []( const char* extradata ) {
            return json_parser::ReadStringAs< RgLightExtraInfo >( Utils::SafeCstr( extradata ) );
        };

        RgTransform tr = MakeRgTransformFromGltfNode( *srcNode );

        RgFloat3D position = {
            tr.matrix[ 0 ][ 3 ],
            tr.matrix[ 1 ][ 3 ],
            tr.matrix[ 2 ][ 3 ],
        };

        RgFloat3D direction = {
            -tr.matrix[ 0 ][ 2 ],
            -tr.matrix[ 1 ][ 2 ],
            -tr.matrix[ 2 ][ 2 ],
        };

        RgColor4DPacked32 packedColor =
            Utils::PackColorFromFloat( RG_ACCESS_VEC3( srcNode->light->color ), 1.0f );

        // TODO: change id
        uint64_t uniqueId = UINT64_MAX - counter;
        counter++;

        switch( srcNode->light->type )
        {
            case cgltf_light_type_directional: {
                if( !live_editor_logic::AcceptUniqueDirectionalLight( true, directionalSeen ) )
                {
                    debug::Warning(
                        "{}: Ignoring additional directional light \"{}\"; only one sun is supported",
                        gltfPath,
                        Utils::SafeCstr( srcNode->name ) );
                    break;
                }
                RgDirectionalLightUploadInfo info = {
                    .uniqueID               = uniqueId,
                    .isExportable           = true,
                    .extra                  = makeExtras( srcNode->light->extras.data ),
                    .color                  = packedColor,
                    .intensity              = srcNode->light->intensity, // already in lm/m^2
                    .direction              = direction,
                    .angularDiameterDegrees = 0.5f,
                };
                scene.UploadLight( frameIndex, &info, nullptr, true );
                foundLight = true;
                break;
            }
            case cgltf_light_type_point: {
                RgSphericalLightUploadInfo info = {
                    .uniqueID     = uniqueId,
                    .isExportable = true,
                    .extra        = makeExtras( srcNode->light->extras.data ),
                    .color        = packedColor,
                    .intensity =
                        candelaToLuminousFlux( srcNode->light->intensity ), // from lm/sr to lm
                    .position = position,
                    .radius   = 0.05f / oneGameUnitInMeters,
                };
                scene.UploadLight( frameIndex, &info, nullptr, true );
                foundLight = true;
                break;
            }
            case cgltf_light_type_spot: {
                RgSpotLightUploadInfo info = {
                    .uniqueID     = uniqueId,
                    .isExportable = true,
                    .extra        = makeExtras( srcNode->light->extras.data ),
                    .color        = packedColor,
                    .intensity =
                        candelaToLuminousFlux( srcNode->light->intensity ), // from lm/sr to lm
                    .position   = position,
                    .direction  = direction,
                    .radius     = 0.05f / oneGameUnitInMeters,
                    .angleOuter = srcNode->light->spot_outer_cone_angle,
                    .angleInner = srcNode->light->spot_inner_cone_angle,
                };
                scene.UploadLight( frameIndex, &info, nullptr, true );
                foundLight = true;
                break;
            }
            case cgltf_light_type_invalid:
            case cgltf_light_type_max_enum:
            default: break;
        }
    }

    if( !foundLight && !editorOwnsLights )
    {
        debug::Warning( "Haven't found any lights in {}: "
                        "Original exportable lights will be used",
                        gltfPath );
    }
}

RTGL1::GltfImporter::operator bool() const
{
    return data != nullptr;
}

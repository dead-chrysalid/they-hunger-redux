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

#include <unordered_map>

#include "Const.h"
#include "LiveEditorLogic.h"
#include "MapGeometry.h"
#include "Matrix.h"
#include "Scene.h"
#include "Vegetation.h"

#include <set>
#include <map>
#include <algorithm>
#include "Utils.h"

#include "Generated/ShaderCommonC.h"

#include "cgltf/cgltf.h"
#include <cfloat>

#include <format>
#include <sstream>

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

    // Per vertex: average the distinct face planes that meet at its position within
    // the angle of the vertex's own face. Planes are counted once, so a face split into
    // several triangles doesn't outweigh its neighbours.
} // the importer isn't the only user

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

namespace
{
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

namespace
{
using namespace RTGL1;

struct Plants
{
    std::vector< VegetationRegion >            regions;
    std::vector< std::optional< TreesFile > >  trees; // for each region
    std::optional< VegetationSeeds >           all;   // the seeds of all regions
    std::filesystem::path                      treesPath; // for edited trees
    std::vector< std::array< float, 3 > >      erased;    // forest trees that the editor removed
    std::vector< PlacedTree >                  placed;    // trees that are objects of the map
};

int MoverOf( const VegetationSeeds& seeds, const std::string& model )
{
    if( !model.empty() )
    {
        for( size_t m = 0; m < seeds.movers.size(); m++ )
        {
            if( seeds.movers[ m ].model == model )
            {
                return int( m );
            }
        }
    }
    return -1;
}

std::optional< VegetationSeeds > LoadSeeds( const std::filesystem::path& scenes, const std::string& map, const VegetationConfig& cfg )
{
    auto seeds = ReadVegetationSeeds( scenes / map / ( map + ".vegetation.json" ) );
    // forestFrom: grow the band as the earlier map with the same walls does
    if( seeds )
    {
        const VegetationMapSettings* ms = nullptr;
        for( const auto& m : cfg.maps )
        {
            if( m.map == map )
            {
                ms = &m;
            }
        }
        if( ms && ms->forestFrom && !ms->forestFrom->empty() )
        {
            const auto refPath = scenes / *ms->forestFrom /
                                 ( *ms->forestFrom + ".vegetation.json" );
            if( const auto ref = ReadVegetationSeeds( refPath ) )
            {
                auto key = []( const VegetationForestWall& w ) {
                    std::string k;
                    for( const auto& q : w.p )
                    {
                        k += std::to_string( std::lround( q[ 0 ] ) ) + "," + std::to_string( std::lround( q[ 1 ] ) ) + "," +
                             std::to_string( std::lround( q[ 2 ] ) ) + ";";
                    }
                    return k;
                };
                std::map< std::string, size_t > mine;
                for( size_t i = 0; i < seeds->forestWalls.size(); i++ )
                {
                    mine.emplace( key( seeds->forestWalls[ i ] ), i );
                }
                std::vector< VegetationForestWall > walls;
                std::vector< char >                 used( seeds->forestWalls.size(), 0 );
                uint32_t                            matched = 0;
                for( const auto& rw : ref->forestWalls )
                {
                    if( auto it = mine.find( key( rw ) ); it != mine.end() && !used[ it->second ] )
                    {
                        used[ it->second ] = 1;
                        walls.push_back( seeds->forestWalls[ it->second ] );
                        matched++;
                    }
                    else
                    {
                        walls.push_back( rw );
                        walls.back().ghost = true;
                    }
                }
                for( size_t i = 0; i < seeds->forestWalls.size(); i++ )
                {
                    if( !used[ i ] )
                    {
                        walls.push_back( seeds->forestWalls[ i ] );
                    }
                }
                debug::Info( "{}: forest band grown as in {}: {} of {} walls shared", map, *ms->forestFrom, matched,
                             seeds->forestWalls.size() );
                seeds->forestWalls = std::move( walls );
            }
            else
            {
                debug::Warning( "{}: forestFrom {}: no {}", map, *ms->forestFrom, refPath.string() );
            }
        }
    }
    return seeds;
}

Plants LoadPlants( const std::filesystem::path& gltf, const MapGeometry* geometry, const std::optional< VegetationConfig >& cfg )
{
    const auto        scenes = gltf.parent_path().parent_path();
    const std::string own    = gltf.stem().string();
    std::error_code   ec;
    Plants            out;
    out.treesPath = std::filesystem::path( gltf ).replace_extension( ".trees.json" );
    if( !cfg )
    {
        return out;
    }
    auto edited = ReadTreesFile( out.treesPath );

    if( !geometry || geometry->plants.empty() ||
        std::filesystem::exists( std::filesystem::path( gltf ).replace_extension( ".vegetation.json" ), ec ) )
    {
        out.regions.push_back( { own, LoadSeeds( scenes, own, *cfg ) } );
        out.trees.push_back( std::move( edited ) );
        out.all = out.regions[ 0 ].seeds;
    }
    else
    {
        std::map< std::string, std::string > models; // "they30*63": what it is here
        std::vector< std::string >           places;
        std::istringstream                   lines( geometry->plants );
        for( std::string line; std::getline( lines, line ); )
        {
            std::istringstream words( line );
            std::string        a, b;
            words >> a;
            if( a == "tree" )
            {
                PlacedTree t;
                if( words >> t.kind >> t.p[ 0 ] >> t.p[ 1 ] >> t.p[ 2 ] >> t.yaw >> t.scale >> t.tall >> t.seed )
                {
                    out.placed.push_back( std::move( t ) );
                }
            }
            else if( a.find( '*' ) != std::string::npos )
            {
                words >> b;
                models[ a ] = b;
            }
            else if( !a.empty() )
            {
                places.push_back( line );
            }
        }
        for( const std::string& line : places )
        {
            std::istringstream     words( line );
            std::string            map;
            std::array< float, 3 > at{};
            float                  yaw = 0;
            std::string            only;
            words >> map >> at[ 0 ] >> at[ 1 ] >> at[ 2 ] >> yaw >> only;

            auto seeds = LoadSeeds( scenes, map, *cfg );
            auto trees = only == "grass" ? std::nullopt : ReadTreesFile( scenes / map / ( map + ".trees.json" ) );
            if( only == "grass" )
            {
                if( seeds )
                {
                    seeds->trees.clear();
                    seeds->forestWalls.clear();
                }
                else
                {
                    continue;
                }
            }
            if( !seeds && !trees )
            {
                debug::Warning( "{}: no plants of \"{}\"", own, map );
                continue;
            }
            if( seeds )
            {
                MoveVegetation( *seeds, yaw, at );
                auto renumber = [ & ]( std::string& model ) {
                    if( !model.empty() )
                    {
                        const auto it = models.find( map + model );
                        model         = it != models.end() ? it->second : std::string{};
                    }
                };
                std::erase_if( seeds->movers, [ & ]( const VegetationMover& m ) { return !models.contains( map + m.model ); } );
                for( auto& m : seeds->movers )
                {
                    renumber( m.model );
                }
                for( auto& w : seeds->forestWalls )
                {
                    renumber( w.model );
                }
                for( auto& g : seeds->ground )
                {
                    renumber( g.model );
                }
                if( !out.all )
                {
                    out.all.emplace();
                }
                auto append = []( auto& to, const auto& from ) { to.insert( to.end(), from.begin(), from.end() ); };
                append( out.all->movers, seeds->movers );
                append( out.all->covers, seeds->covers );
                append( out.all->forestWalls, seeds->forestWalls );
                append( out.all->trees, seeds->trees );
                append( out.all->ground, seeds->ground );
            }
            if( trees )
            {
                MoveTrees( *trees, yaw, at );
            }
            if( edited && only != "grass" )
            {
                // the editor saves all trees of a map into one file
                const bool first = out.regions.empty();
                if( edited->more )
                {
                    // written by hand: added to what the single maps have
                    if( !trees && seeds && !seeds->trees.empty() )
                    {
                        // a trees file replaces the trees at the map's tree entities, and this map has none of its own
                        debug::Warning( "{}: nothing added to the plants of \"{}\", it has no trees file", own, map );
                    }
                    else
                    {
                        if( !trees )
                        {
                            trees.emplace();
                        }
                        trees->forestErase.insert( trees->forestErase.end(), edited->forestErase.begin(), edited->forestErase.end() );
                    }
                    if( first && !edited->trees.empty() )
                    {
                        debug::Warning( "{}: \"more\" is only for forestErase, its trees are left out", own );
                    }
                }
                else
                {
                    trees.emplace();
                    trees->forestErase = edited->forestErase;
                    if( first )
                    {
                        trees->trees = edited->trees;
                    }
                }
            }
            out.regions.push_back( { map, std::move( seeds ), only == "grass" } );
            out.trees.push_back( std::move( trees ) );
        }
    }
    for( const auto& t : out.trees )
    {
        for( const auto& e : t ? t->forestErase : std::vector< std::array< float, 3 > >{} )
        {
            if( std::ranges::find( out.erased, e ) == out.erased.end() )
            {
                out.erased.push_back( e );
            }
        }
    }
    if( out.all )
    {
        for( auto& w : out.all->forestWalls )
        {
            w.mover = MoverOf( *out.all, w.model );
        }
        for( auto& r : out.regions )
        {
            if( r.seeds )
            {
                for( auto& w : r.seeds->forestWalls )
                {
                    w.mover = MoverOf( *out.all, w.model );
                }
            }
        }
    }
    return out;
}
}

void RTGL1::GltfImporter::UploadToScene( VkCommandBuffer           cmd,
                                         uint32_t                  frameIndex,
                                         Scene&                    scene,
                                         TextureManager&           textureManager,
                                         const TextureMetaManager& textureMeta,
                                         MapGeometry*              mapGeometry ) const
{
    // a map from Blender may have no scene file
    cgltf_node* mainNode = FindMainRootNode( data );
    if( !mainNode && !mapGeometry )
    {
        return;
    }
    const auto children = mainNode ? std::span( mainNode->children, mainNode->children_count ) : std::span< cgltf_node* >{};

    // trees and forest edges: the map's own, or those of the maps that it was made from
    const auto       cfgPath = std::filesystem::path( gltfPath ).parent_path().parent_path().parent_path() / "data" / "vegetation.json";
    auto             cfg     = ReadVegetationConfig( cfgPath );
    const Plants     plants  = LoadPlants( gltfPath, mapGeometry, cfg );

    if( mainNode && ( mainNode->mesh || mainNode->light ) )
    {
        debug::Warning( "{}: Main node ({}) should not have meshes / lights. Ignoring",
                        gltfPath,
                        mainNode->name );
    }

    // meshes: gather all static primitives first, as they share one lightmap atlas
    struct PendingPrimitive
    {
        cgltf_node*       srcNode;
        uint32_t          primIndex;
        RgMeshInfo        dstMesh;
        LightmapPrimitive geom;
        std::string       textureName;
    };
    std::vector< PendingPrimitive > pending;

    for( cgltf_node* srcNode : children )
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

            pending.push_back( PendingPrimitive{
                .srcNode   = srcNode,
                .primIndex = i,
                .dstMesh   = dstMesh,
                .geom =
                    LightmapPrimitive{
                        .vertices  = std::move( vertices ),
                        .indices   = std::move( indices ),
                        .transform = dstMesh.transform,
                    },
            } );
        }
    }

    // lightmap UVs for the hybrid renderer's baked indirect light
    {
        std::vector< LightmapPrimitive > lm;
        lm.reserve( pending.size() );
        for( auto& p : pending )
        {
            lm.push_back( std::move( p.geom ) );
        }

        auto layout = std::make_shared< LightmapLayout >();
        if( UnwrapLightmap( lm, 2048, gltfPath, *layout ) )
        {
            layout->filePath = std::filesystem::path( gltfPath ).replace_extension( ".lightmap" );
            scene.SetLightmapLayout( std::move( layout ) );
        }

        for( size_t k = 0; k < pending.size(); k++ )
        {
            pending[ k ].geom = std::move( lm[ k ] );
        }
    }

    // forest walls that the vegetation band replaces
    std::vector< std::string >          hiddenWallTextures;
    std::vector< VegetationForestWall > hiddenWallFaces;
    VegetationPrimitive                 wallCard{};   // textureName empty: hide instead
    std::vector< float >                wallCardProfile;
    {
        if( cfg && ( cfg->forestHideWalls || !cfg->forestWallCard.empty() ) )
        {
            bool forest = cfg->forest;
            for( const auto& m : cfg->maps )
            {
                if( !plants.regions.empty() && m.map == plants.regions[ 0 ].map && m.forest )
                {
                    forest = *m.forest;
                }
            }
            // only where a forest band replaces them: elsewhere the cards are the horizon
            const auto& seeds = plants.all;
            if( forest && seeds && !seeds->forestWalls.empty() )
            {
                for( const std::string& t : cfg->forestWallTextures )
                {
                    hiddenWallTextures.push_back( VegetationTextureBaseName( t ) );
                }
                hiddenWallFaces = seeds->forestWalls;
                if( !cfg->forestWallCard.empty() )
                {
                    wallCard.meshName    = "rt_veg_wallcard";
                    wallCard.textureName = "veg/" + cfg->forestWallCard;
                    wallCard.texturePath = cfgPath.parent_path() / "vegetation" / "textures" / ( cfg->forestWallCard + ".png" );
                    wallCard.color       = Utils::PackColor( 255, 255, 255, 255 );
                    wallCardProfile      = cfg->forestWallCardProfile;
                    // without a silhouette profile: the card itself on the wall faces, alpha-tested,
                    // mapped as the engine maps it
                    wallCard.flags       = wallCardProfile.empty() ? RG_MESH_PRIMITIVE_ALPHA_TESTED : 0;
                }
            }
        }
        scene.SetHiddenTextures( hiddenWallTextures );
    }
    auto isWallTexture = [ & ]( const std::string& textureName ) {
        if( hiddenWallTextures.empty() || textureName.empty() )
        {
            return false;
        }
        std::string base = VegetationTextureBaseName( textureName );
        if( !base.empty() && base[ 0 ] == '{' )
        {
            base.erase( 0, 1 );
        }
        return std::ranges::find( hiddenWallTextures, base ) != hiddenWallTextures.end();
    };
    // a triangle that lies on one of the forest-wall faces the band replaces
    auto onWallFace = [ & ]( const RgFloat3D& c ) -> const VegetationForestWall* {
        for( const VegetationForestWall& w : hiddenWallFaces )
        {
            if( w.p.empty() )
            {
                continue;
            }
            const float d = ( c.data[ 0 ] - w.p[ 0 ][ 0 ] ) * w.n[ 0 ] + ( c.data[ 1 ] - w.p[ 0 ][ 1 ] ) * w.n[ 1 ];
            if( std::abs( d ) > 4.0f )
            {
                continue;
            }
            const float tx = -w.n[ 1 ], ty = w.n[ 0 ];
            float       smin = 1e30f, smax = -1e30f, zmin = 1e30f, zmax = -1e30f;
            for( const auto& p : w.p )
            {
                const float s = p[ 0 ] * tx + p[ 1 ] * ty;
                smin          = std::min( smin, s );
                smax          = std::max( smax, s );
                zmin          = std::min( zmin, p[ 2 ] );
                zmax          = std::max( zmax, p[ 2 ] );
            }
            const float s = c.data[ 0 ] * tx + c.data[ 1 ] * ty;
            if( s >= smin - 4 && s <= smax + 4 && c.data[ 2 ] >= zmin - 4 && c.data[ 2 ] <= zmax + 4 )
            {
                return &w;
            }
        }
        return nullptr;
    };
    uint32_t hiddenWalls = 0;

    for( PendingPrimitive& pend : pending )
    {
        cgltf_node*       srcNode = pend.srcNode;
        const RgMeshInfo& dstMesh = pend.dstMesh;
        const uint32_t    i       = pend.primIndex;

        auto primitiveExtra = json_parser::ReadStringAs< PrimitiveExtraInfo >(
            Utils::SafeCstr( srcNode->extras.data ) );

        {
            const cgltf_primitive& srcPrim = srcNode->mesh->primitives[ i ];

            auto& vertices = pend.geom.vertices;
            auto& indices  = pend.geom.indices;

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
            pend.textureName = matinfo.pTextureName;

            if( isWallTexture( matinfo.pTextureName ) && !hiddenWallFaces.empty() && !indices.empty() )
            {
                const RgTransform& tr  = pend.dstMesh.transform;
                auto               toW = [ & ]( const RgPrimitiveVertex& v ) {
                    RgFloat3D r;
                    for( int k = 0; k < 3; k++ )
                    {
                        r.data[ k ] = tr.matrix[ k ][ 0 ] * v.position[ 0 ] + tr.matrix[ k ][ 1 ] * v.position[ 1 ] +
                                      tr.matrix[ k ][ 2 ] * v.position[ 2 ] + tr.matrix[ k ][ 3 ];
                    }
                    return r;
                };
                std::vector< uint32_t > kept;
                kept.reserve( indices.size() );
                for( size_t t = 0; t + 2 < indices.size(); t += 3 )
                {
                    const RgFloat3D a = toW( vertices[ indices[ t ] ] ), b = toW( vertices[ indices[ t + 1 ] ] ),
                                    c = toW( vertices[ indices[ t + 2 ] ] );
                    const RgFloat3D m = { ( a.data[ 0 ] + b.data[ 0 ] + c.data[ 0 ] ) / 3,
                                          ( a.data[ 1 ] + b.data[ 1 ] + c.data[ 1 ] ) / 3,
                                          ( a.data[ 2 ] + b.data[ 2 ] + c.data[ 2 ] ) / 3 };
                    if( const VegetationForestWall* w = onWallFace( m ) )
                    {
                        hiddenWalls++;
                        if( !wallCard.textureName.empty() && wallCardProfile.empty() && w->st.size() == 8 )
                        {
                            const auto first = uint32_t( wallCard.vertices.size() );
                            for( const RgFloat3D* p : { &a, &b, &c } )
                            {
                                RgPrimitiveVertex v = {};
                                v.position[ 0 ]     = p->data[ 0 ];
                                v.position[ 1 ]     = p->data[ 1 ];
                                v.position[ 2 ]     = p->data[ 2 ];
                                v.normal[ 0 ]       = -w->n[ 0 ];
                                v.normal[ 1 ]       = -w->n[ 1 ];
                                v.tangent[ 0 ]      = -w->n[ 1 ];
                                v.tangent[ 1 ]      = w->n[ 0 ];
                                v.tangent[ 3 ]      = 1;
                                v.texCoord[ 0 ]     = w->st[ 0 ] * p->data[ 0 ] + w->st[ 1 ] * p->data[ 1 ] +
                                                  w->st[ 2 ] * p->data[ 2 ] + w->st[ 3 ];
                                v.texCoord[ 1 ] = w->st[ 4 ] * p->data[ 0 ] + w->st[ 5 ] * p->data[ 1 ] +
                                                  w->st[ 6 ] * p->data[ 2 ] + w->st[ 7 ];
                                v.color = Utils::PackColor( 255, 255, 255, 255 );
                                wallCard.vertices.push_back( v );
                            }
                            wallCard.indices.insert( wallCard.indices.end(),
                                                     { first, first + 1, first + 2, first, first + 2, first + 1 } );
                        }
                    }
                    else
                    {
                        kept.insert( kept.end(), { indices[ t ], indices[ t + 1 ], indices[ t + 2 ] } );
                    }
                }
                if( kept.empty() )
                {
                    continue;
                }
                indices = std::move( kept );
            }

            auto primname = std::to_string( i );

            RgEditorInfo editorInfo = {};
            if( pend.geom.lightmapUV.size() == vertices.size() )
            {
                // lightmap UVs ride on layer 1 without a texture: the hybrid renderer
                // samples its baked atlas there (RT shading ignores the lightmap layer)
                editorInfo.layer1Exists = true;
                editorInfo.layer1       = {
                          .pTexCoord    = pend.geom.lightmapUV.data(),
                          .pTextureName = nullptr,
                          .blend        = RG_TEXTURE_LAYER_BLEND_TYPE_SHADE,
                          .color        = rgUtilPackColorByte4D( 255, 255, 255, 255 ),
                };
            }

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

    // the forest walls, rebuilt opaque from the card's silhouette: one quad per texture column
    // from the wall's bottom up to the tree tops (cheaper to trace than an alpha-tested card,
    // and it replaces both the engine's card brushes and the scene's plain backing)
    if( !wallCard.textureName.empty() && !wallCardProfile.empty() && !hiddenWallFaces.empty() )
    {
        const auto bins = uint32_t( std::max< size_t >( wallCardProfile.size(), 1 ) );
        for( const VegetationForestWall& w : hiddenWallFaces )
        {
            if( w.p.size() < 3 )
            {
                continue;
            }
            const float tx = -w.n[ 1 ], ty = w.n[ 0 ];
            float smin = 1e30f, smax = -1e30f, zmin = 1e30f, zmax = -1e30f, d = 0;
            for( const auto& p : w.p )
            {
                const float s = p[ 0 ] * tx + p[ 1 ] * ty;
                smin          = std::min( smin, s );
                smax          = std::max( smax, s );
                zmin          = std::min( zmin, p[ 2 ] );
                zmax          = std::max( zmax, p[ 2 ] );
                d += ( p[ 0 ] * w.n[ 0 ] + p[ 1 ] * w.n[ 1 ] ) / float( w.p.size() );
            }
            const float h = zmax - zmin;
            if( h < 8.0f || smax - smin < 1.0f )
            {
                continue;
            }
            // the face's own mapping (as the engine draws the card), else one tile per wall height
            const bool  hasSt = w.st.size() == 8;
            auto        uvAt  = [ & ]( float x, float y, float z, float& u, float& v ) {
                if( hasSt )
                {
                    u = w.st[ 0 ] * x + w.st[ 1 ] * y + w.st[ 2 ] * z + w.st[ 3 ];
                    v = w.st[ 4 ] * x + w.st[ 5 ] * y + w.st[ 6 ] * z + w.st[ 7 ];
                }
                else
                {
                    u = ( x * tx + y * ty ) / h;
                    v = ( zmax - z ) / h;
                }
            };
            auto vert = [ & ]( float s, float z ) {
                RgPrimitiveVertex v = {};
                v.position[ 0 ]     = tx * s + w.n[ 0 ] * d;
                v.position[ 1 ]     = ty * s + w.n[ 1 ] * d;
                v.position[ 2 ]     = z;
                v.normal[ 0 ]       = -w.n[ 0 ];
                v.normal[ 1 ]       = -w.n[ 1 ];
                v.tangent[ 0 ]      = tx;
                v.tangent[ 1 ]      = ty;
                v.tangent[ 3 ]      = 1;
                uvAt( v.position[ 0 ], v.position[ 1 ], z, v.texCoord[ 0 ], v.texCoord[ 1 ] );
                v.color             = Utils::PackColor( 255, 255, 255, 255 );
                return v;
            };
            // texture units per world unit along the wall and down it
            const float dudS = hasSt ? w.st[ 0 ] * tx + w.st[ 1 ] * ty : 1.0f / h;
            const float dvdZ = hasSt ? w.st[ 6 ] : -1.0f / h;
            if( std::abs( dudS ) < 1e-6f )
            {
                continue;
            }
            // columns of one profile bin each, aligned to the texture
            const float ds  = 1.0f / ( float( bins ) * std::abs( dudS ) );
            const float off = [ & ] {
                float u0, v0;
                uvAt( tx * smin + w.n[ 0 ] * d, ty * smin + w.n[ 1 ] * d, zmax, u0, v0 );
                const float f = u0 * float( bins ) - std::floor( u0 * float( bins ) );
                return dudS > 0 ? f * ds : ( 1.0f - f ) * ds;
            }();
            for( float s0 = smin - off; s0 < smax; s0 += ds )
            {
                const float a = std::max( s0, smin ), b = std::min( s0 + ds, smax );
                if( b - a < 0.01f )
                {
                    continue;
                }
                const float sm = 0.5f * ( a + b );
                float       u, vTop;
                uvAt( tx * sm + w.n[ 0 ] * d, ty * sm + w.n[ 1 ] * d, zmax, u, vTop );
                const auto  bin  = std::min( uint32_t( ( u - std::floor( u ) ) * float( bins ) ), bins - 1 );
                const float prof = wallCardProfile.empty() ? 0.0f : std::clamp( wallCardProfile[ bin ], 0.0f, 1.0f );
                // the tile at the wall's top: opaque from 'prof' down; above it the card is empty
                float       top  = zmax;
                const float f    = vTop - std::floor( vTop );
                if( f < prof && dvdZ < -1e-6f )
                {
                    top = zmax + ( prof - f ) / dvdZ;
                }
                if( top <= zmin + 1.0f )
                {
                    continue;
                }
                const auto first = uint32_t( wallCard.vertices.size() );
                wallCard.vertices.push_back( vert( a, zmin ) );
                wallCard.vertices.push_back( vert( b, zmin ) );
                wallCard.vertices.push_back( vert( b, top ) );
                wallCard.vertices.push_back( vert( a, top ) );
                // both sides
                wallCard.indices.insert( wallCard.indices.end(),
                                         { first, first + 1, first + 2, first, first + 2, first + 3,
                                           first, first + 2, first + 1, first, first + 3, first + 2 } );
            }
        }
    }

    if( hiddenWalls > 0 )
    {
        debug::Info( "{}: {} forest wall triangles hidden (vegetation forestHideWalls)", gltfPath, hiddenWalls );
    }

    // the map itself, unless the scene file has it
    const bool ownMap = mapGeometry && !scene.IsStaticMeshLoaded( mapGeometry->meshName.c_str() );
    if( ownMap )
    {
        scene.UploadMapGeometry(
            frameIndex, *mapGeometry, textureManager, textureMeta, oneGameUnitInMeters,
            [ & ]( const std::string& textureName, const RgFloat3D& centre ) {
                return !hiddenWallFaces.empty() && isWallTexture( textureName ) && onWallFace( centre );
            },
            std::filesystem::path( gltfPath ).replace_extension( ".lightmap" ) );
    }

    // procedural vegetation (rt/data/vegetation.json): grass on ground textures, ...
    {
        if( cfg )
        {
            std::vector< VegetationSource > sources;
            sources.reserve( pending.size() );
            for( const PendingPrimitive& p : pending )
            {
                if( !p.textureName.empty() )
                {
                    sources.push_back( VegetationSource{
                        .vertices    = &p.geom.vertices,
                        .indices     = &p.geom.indices,
                        .transform   = p.dstMesh.transform,
                        .textureName = p.textureName,
                    } );
                }
            }

            if( ownMap )
            {
                for( const MapGeometry::Primitive& p : mapGeometry->primitives )
                {
                    sources.push_back( VegetationSource{
                        .vertices    = &p.vertices,
                        .indices     = &p.indices,
                        .transform   = mapGeometry->transform,
                        .textureName = p.textureName,
                    } );
                }
            }

            const std::string mapName = std::filesystem::path( gltfPath ).stem().string();
            const auto&       seeds   = plants.all;
            auto              moverOf = [ & ]( const std::string& model ) { return seeds ? MoverOf( *seeds, model ) : -1; };
            scene.SetWindRadius( cfg->grassWindRadius );

            // brush entities the scene export left out: their grass faces from the seeds
            std::vector< std::vector< RgPrimitiveVertex > > groundVerts;
            std::vector< std::vector< uint32_t > >          groundInds;
            std::vector< std::string >                      groundTex;
            std::vector< int >                              groundMover;
            if( seeds && !seeds->ground.empty() )
            {
                std::set< std::string >              sceneNodes;
                std::map< std::string, std::string > sceneTextures;   // base name -> material name
                for( const PendingPrimitive& p : pending )
                {
                    if( p.srcNode && p.srcNode->name )
                    {
                        sceneNodes.insert( p.srcNode->name );
                    }
                    if( !p.textureName.empty() )
                    {
                        sceneTextures.emplace( VegetationTextureBaseName( p.textureName ), p.textureName );
                    }
                }
                for( const auto& s : sources )
                {
                    sceneTextures.emplace( VegetationTextureBaseName( s.textureName ), s.textureName );
                }
                for( const VegetationGroundFace& f : seeds->ground )
                {
                    if( f.p.size() < 3 || sceneNodes.contains( f.model ) )
                    {
                        continue;
                    }
                    auto& vv = groundVerts.emplace_back();
                    auto& ii = groundInds.emplace_back();
                    groundMover.push_back( moverOf( f.model ) );
                    for( const auto& q : f.p )
                    {
                        RgPrimitiveVertex v = {};
                        v.position[ 0 ] = q[ 0 ];
                        v.position[ 1 ] = q[ 1 ];
                        v.position[ 2 ] = q[ 2 ];
                        v.normal[ 2 ]   = 1;
                        // planar, like a top-down GoldSrc texture at scale 1 (the blades take
                        // their tint from the texel under them)
                        v.texCoord[ 0 ] = q[ 0 ] / 128.0f;
                        v.texCoord[ 1 ] = -q[ 1 ] / 128.0f;
                        vv.push_back( v );
                    }
                    for( uint32_t k = 1; k + 1 < uint32_t( f.p.size() ); k++ )
                    {
                        ii.insert( ii.end(), { 0, k, k + 1 } );
                    }
                    // the scene's own material of that texture: the grass takes its tint from it
                    // (an engine-only name has no material here and the blades come out black)
                    const auto st = sceneTextures.find( f.texture );
                    if( st != sceneTextures.end() )
                    {
                        groundTex.push_back( st->second );
                    }
                    else
                    {
                        // a texture only brush entities use has no material here yet and the blades
                        // would come out white: tint them like the nearest grass ground of the map
                        std::string fallback;
                        {
                            float cx = 0, cy = 0, cz = 0;
                            for( const auto& q : f.p )
                            {
                                cx += q[ 0 ] / float( f.p.size() );
                                cy += q[ 1 ] / float( f.p.size() );
                                cz += q[ 2 ] / float( f.p.size() );
                            }
                            float bestD = FLT_MAX;
                            for( const auto& s : sources )
                            {
                                const std::string base = VegetationTextureBaseName( s.textureName );
                                bool              grass = false;
                                for( const auto& m : cfg->grassMaterials )
                                {
                                    if( m.texture == base && m.density > 0.0f )
                                    {
                                        grass = true;
                                        break;
                                    }
                                }
                                if( !grass || !s.vertices || !s.indices )
                                {
                                    continue;
                                }
                                for( size_t k = 0; k + 2 < s.indices->size(); k += 3 )
                                {
                                    float tx = 0, ty = 0, tz = 0;
                                    for( int j = 0; j < 3; j++ )
                                    {
                                        const uint32_t vi = ( *s.indices )[ k + j ];
                                        if( vi >= s.vertices->size() )
                                        {
                                            continue;
                                        }
                                        const auto& v = ( *s.vertices )[ vi ].position;
                                        const auto& m = s.transform.matrix;
                                        tx += ( m[ 0 ][ 0 ] * v[ 0 ] + m[ 0 ][ 1 ] * v[ 1 ] + m[ 0 ][ 2 ] * v[ 2 ] + m[ 0 ][ 3 ] ) / 3.0f;
                                        ty += ( m[ 1 ][ 0 ] * v[ 0 ] + m[ 1 ][ 1 ] * v[ 1 ] + m[ 1 ][ 2 ] * v[ 2 ] + m[ 1 ][ 3 ] ) / 3.0f;
                                        tz += ( m[ 2 ][ 0 ] * v[ 0 ] + m[ 2 ][ 1 ] * v[ 1 ] + m[ 2 ][ 2 ] * v[ 2 ] + m[ 2 ][ 3 ] ) / 3.0f;
                                    }
                                    const float d = ( tx - cx ) * ( tx - cx ) + ( ty - cy ) * ( ty - cy ) + 4.0f * ( tz - cz ) * ( tz - cz );
                                    if( d < bestD )
                                    {
                                        bestD    = d;
                                        fallback = s.textureName;
                                    }
                                }
                            }
                        }
                        groundTex.push_back( fallback.empty() ? "#maps/" + f.texture + ".mip" : fallback );
                        debug::Warning( "{}: brush entity ground texture {} is not in the scene: grass tinted like {}",
                                        mapName, f.texture, fallback.empty() ? "(none)" : fallback );
                    }
                }
                for( size_t k = 0; k < groundVerts.size(); k++ )
                {
                    sources.push_back( VegetationSource{
                        .vertices    = &groundVerts[ k ],
                        .indices     = &groundInds[ k ],
                        .transform   = RgTransform{ { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 } } },
                        .textureName = groundTex[ k ],
                        .mover       = groundMover[ k ],
                    } );
                }
                if( !groundVerts.empty() )
                {
                    debug::Info( "{}: grass on {} brush entity faces", mapName, groundVerts.size() );
                }
            }
            // ground material transitions: the floors' textures from above
            scene.SetGroundGrid( BuildGroundGrid(
                sources,
                [ & ]( const std::string& name ) -> uint32_t {
                    const uint32_t t = textureManager.GetMaterialTextures( name.c_str() ).indices[ TEXTURE_ALBEDO_ALPHA_INDEX ];
                    return t == MATERIAL_NO_TEXTURE ? UINT32_MAX : t;
                },
                8.0f ) );
            const auto& treesPath = plants.treesPath;
            auto       veg       = GenerateVegetation( *cfg,
                                               mapName,
                                               sources,
                                               seeds ? &*seeds : nullptr,
                                               plants.regions,
                                               RgFloat3D{ 0, 0, 1 },
                                               cfgPath.parent_path(),
                                               plants.trees,
                                               &scene.GetGroundGrid(),
                                               plants.placed );
            if( !wallCard.vertices.empty() )
            {
                veg.primitives.push_back( std::move( wallCard ) );
            }
            const auto& prims = veg.primitives;

            // model textures: albedo-only materials straight from the converted images
            std::vector< const VegetationPrimitive* > withTextures;
            for( const auto& vp : prims )
            {
                withTextures.push_back( &vp );
            }
            for( const auto& m : veg.models )
            {
                for( const auto& vp : m.parts )
                {
                    withTextures.push_back( &vp );
                }
            }
            std::set< std::string > createdMaterials;
            for( const VegetationPrimitive* pvp : withTextures )
            {
                const VegetationPrimitive& vp = *pvp;
                if( vp.texturePath.empty() || !createdMaterials.insert( vp.textureName ).second )
                {
                    continue;
                }
                std::filesystem::path paths[ TEXTURES_PER_MATERIAL_COUNT ] = { vp.texturePath };
                SamplerManager::Handle samplers[ TEXTURES_PER_MATERIAL_COUNT ];
                for( auto& s : samplers )
                {
                    s = SamplerManager::Handle(
                        RG_SAMPLER_FILTER_AUTO, RG_SAMPLER_ADDRESS_MODE_REPEAT, RG_SAMPLER_ADDRESS_MODE_REPEAT );
                }
                textureManager.TryCreateImportedMaterial( cmd,
                                                          frameIndex,
                                                          vp.textureName,
                                                          paths,
                                                          samplers,
                                                          RG_TEXTURE_SWIZZLING_NULL_ROUGHNESS_METALLIC );
            }

            // vegetation on moving brush entities: per mover, grass and the rest as instanced
            // models whose instance follows the entity
            std::map< int, std::vector< const VegetationPrimitive* > > moverPrims;
            for( const VegetationPrimitive& vp : prims )
            {
                if( vp.mover >= 0 && seeds && vp.mover < int( seeds->movers.size() ) )
                {
                    moverPrims[ vp.mover ].push_back( &vp );
                }
            }
            uint32_t moverParts = 0;
            for( const auto& [ mv, list ] : moverPrims )
            {
                const auto&    sm  = seeds->movers[ mv ];
                const uint32_t tag = 16 + uint32_t( mv );
                for( int grassPass = 0; grassPass < 2; grassPass++ )
                {
                    std::vector< std::vector< uint32_t > > flippedAll;
                    std::vector< RgMeshPrimitiveInfo >     parts;
                    for( const VegetationPrimitive* p : list )
                    {
                        if( p->grass != ( grassPass == 1 ) )
                        {
                            continue;
                        }
                        // instances face the other way than the static scene geometry
                        auto& fl = flippedAll.emplace_back( p->indices.size() );
                        for( size_t t = 0; t + 2 < p->indices.size(); t += 3 )
                        {
                            fl[ t ]     = p->indices[ t ];
                            fl[ t + 1 ] = p->indices[ t + 2 ];
                            fl[ t + 2 ] = p->indices[ t + 1 ];
                        }
                    }
                    size_t fi = 0;
                    for( const VegetationPrimitive* p : list )
                    {
                        if( p->grass != ( grassPass == 1 ) )
                        {
                            continue;
                        }
                        const auto& fl = flippedAll[ fi++ ];
                        parts.push_back( RgMeshPrimitiveInfo{
                            .pPrimitiveNameInMesh = p->meshName.c_str(),
                            .primitiveIndexInMesh = uint32_t( parts.size() ),
                            .flags        = RgMeshPrimitiveFlags( RG_MESH_PRIMITIVE_DONT_GENERATE_NORMALS | RG_MESH_PRIMITIVE_FOLIAGE | p->flags ),
                            .pVertices    = p->vertices.data(),
                            .vertexCount  = uint32_t( p->vertices.size() ),
                            .pIndices     = fl.data(),
                            .indexCount   = uint32_t( fl.size() ),
                            .pTextureName = p->textureName.empty() ? nullptr : p->textureName.c_str(),
                            .textureFrame = 0,
                            .color        = p->color,
                            .emissive     = 0.0f,
                            .pEditorInfo  = nullptr,
                        } );
                    }
                    if( parts.empty() )
                    {
                        continue;
                    }
                    if( auto id = scene.UploadInstancedModel( parts, textureManager, false, grassPass == 1 ) )
                    {
                        if( scene.AddModelInstance( *id, RgTransform{ { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 } } }, tag ) )
                        {
                            moverParts += uint32_t( parts.size() );
                        }
                    }
                }
                const uint32_t brushModel = uint32_t( std::strtoul( sm.model.c_str() + ( sm.model.starts_with( "*" ) ? 1 : 0 ), nullptr, 10 ) );
                scene.AddMover( Scene::Mover{ .brushModel = brushModel, .restOrigin = sm.origin, .tag = tag } );
            }
            if( !moverPrims.empty() )
            {
                debug::Info( "{}: vegetation on {} moving brush entities ({} parts)", mapName, moverPrims.size(), moverParts );
            }

            for( const VegetationPrimitive& vp : prims )
            {
                if( vp.mover >= 0 )
                {
                    continue;
                }
                if( vp.wind )
                {
                    // grass: its own updatable BLAS, placed once. Instances face the other way
                    // than the static scene geometry (see mdl2veg's trunk flip): reverse the winding
                    std::vector< uint32_t > flipped( vp.indices.size() );
                    for( size_t t = 0; t + 2 < vp.indices.size(); t += 3 )
                    {
                        flipped[ t ]     = vp.indices[ t ];
                        flipped[ t + 1 ] = vp.indices[ t + 2 ];
                        flipped[ t + 2 ] = vp.indices[ t + 1 ];
                    }
                    const RgMeshPrimitiveInfo part = {
                        .pPrimitiveNameInMesh = vp.meshName.c_str(),
                        .primitiveIndexInMesh = 0,
                        .flags = RgMeshPrimitiveFlags( RG_MESH_PRIMITIVE_DONT_GENERATE_NORMALS | RG_MESH_PRIMITIVE_FOLIAGE | vp.flags ),
                        .pVertices    = vp.vertices.data(),
                        .vertexCount  = uint32_t( vp.vertices.size() ),
                        .pIndices     = flipped.data(),
                        .indexCount   = uint32_t( flipped.size() ),
                        .pTextureName = vp.textureName.empty() ? nullptr : vp.textureName.c_str(),
                        .textureFrame = 0,
                        .color        = vp.color,
                        .emissive     = 0.0f,
                        .pEditorInfo  = nullptr,
                    };
                    if( auto id = scene.UploadInstancedModel( std::span( &part, 1 ), textureManager, true ) )
                    {
                        if( scene.AddModelInstance( *id, RgTransform{ { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 } } } ) )
                        {
                            continue;
                        }
                    }
                    // fall through: static, still
                }
                const RgMeshInfo mesh = {
                    .uniqueObjectID = uint32_t( std::hash< std::string >{}( vp.meshName ) % UINT32_MAX ),
                    .pMeshName      = vp.meshName.c_str(),
                    .transform      = RgTransform{ { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 } } },
                    .isExportable   = false,
                };
                const RgMeshPrimitiveInfo prim = {
                    .pPrimitiveNameInMesh = "0",
                    .primitiveIndexInMesh = 0,
                    .flags                = RgMeshPrimitiveFlags( RG_MESH_PRIMITIVE_DONT_GENERATE_NORMALS | RG_MESH_PRIMITIVE_FOLIAGE | vp.flags ),
                    .pVertices            = vp.vertices.data(),
                    .vertexCount          = uint32_t( vp.vertices.size() ),
                    .pIndices             = vp.indices.data(),
                    .indexCount           = uint32_t( vp.indices.size() ),
                    .pTextureName         = vp.textureName.empty() ? nullptr : vp.textureName.c_str(),
                    .textureFrame         = 0,
                    .color                = vp.color,
                    .emissive             = 0.0f,
                    .pEditorInfo          = nullptr,
                };
                scene.UploadPrimitive( frameIndex, mesh, prim, textureManager, true );
            }

            scene.UploadGrass( std::move( veg.grass ), veg.grassMaxBlades, textureManager );

            // instanced models: geometry once, a TLAS instance per placement
            std::vector< std::optional< uint32_t > > modelIds;
            for( const VegetationModelMesh& m : veg.models )
            {
                std::vector< RgMeshPrimitiveInfo > parts;
                for( const VegetationPrimitive& vp : m.parts )
                {
                    parts.push_back( RgMeshPrimitiveInfo{
                        .pPrimitiveNameInMesh = vp.meshName.c_str(),
                        .primitiveIndexInMesh = uint32_t( parts.size() ),
                        .flags = RgMeshPrimitiveFlags( RG_MESH_PRIMITIVE_DONT_GENERATE_NORMALS | RG_MESH_PRIMITIVE_FOLIAGE | vp.flags ),
                        .pVertices    = vp.vertices.data(),
                        .vertexCount  = uint32_t( vp.vertices.size() ),
                        .pIndices     = vp.indices.data(),
                        .indexCount   = uint32_t( vp.indices.size() ),
                        .pTextureName = vp.textureName.empty() ? nullptr : vp.textureName.c_str(),
                        .textureFrame = 0,
                        .color        = vp.color,
                        .emissive     = 0.0f,
                        .pEditorInfo  = nullptr,
                    } );
                }
                modelIds.push_back( scene.UploadInstancedModel( parts, textureManager ) );
            }
            uint32_t failedInstances = 0;
            for( const VegetationModelInstance& inst : veg.instances )
            {
                const auto& id = modelIds[ inst.model ];
                if( !id || !scene.AddModelInstance( *id, inst.transform, inst.tree ? 1 : 0 ) )
                {
                    failedInstances++;
                }
            }
            {
                // the live editor's Trees tab: catalog with the scene's model ids
                Scene::TreeEditData ted{ .file        = treesPath,
                                         .trees       = veg.treePlacements,
                                         .fromFile    = veg.treesFromFile,
                                         .bandTrees   = veg.bandTrees,
                                         .forestErase = plants.erased,
                                         .bandErased  = veg.bandErased };
                for( VegetationTreeModel m : veg.treeModels )
                {
                    if( m.model < modelIds.size() && modelIds[ m.model ] )
                    {
                        m.model = *modelIds[ m.model ];
                        ted.catalog.push_back( std::move( m ) );
                    }
                }
                scene.SetTreeEditData( std::move( ted ) );
            }
            if( failedInstances > 0 )
            {
                debug::Warning( "{}: {} vegetation model instances couldn't be added", gltfPath, failedInstances );
            }
        }
    }

    bool     foundLight = false;
    bool     directionalSeen = false;
    uint64_t counter    = 0;

    bool editorOwnsLights = false;
    // Fill ("ambient") lights: placed in the air to brighten a map, not lamps. A light that
    // doesn't say (ambient == 0) is one if no scene geometry is within this distance of it.
    constexpr float fillLightDistance = 40.0f;
    std::vector< std::array< float, 9 > > worldTris;
    auto resolveAmbient = [ & ]( RgLightExtraInfo e, const RgFloat3D& pos ) -> RgLightExtraInfo {
        if( e.ambient != 0 )
        {
            e.exists = true;
            return e;
        }
        if( worldTris.empty() )
        {
            for( const PendingPrimitive& pp : pending )
            {
                const auto& m  = pp.dstMesh.transform.matrix;
                auto        xf = [ & ]( const float* v, float* o ) {
                    for( int r = 0; r < 3; r++ )
                    {
                        o[ r ] = m[ r ][ 0 ] * v[ 0 ] + m[ r ][ 1 ] * v[ 1 ] + m[ r ][ 2 ] * v[ 2 ] + m[ r ][ 3 ];
                    }
                };
                const auto& vs = pp.geom.vertices;
                const auto& is = pp.geom.indices;
                for( size_t i = 0; i + 2 < is.size(); i += 3 )
                {
                    std::array< float, 9 > t{};
                    for( int k = 0; k < 3; k++ )
                    {
                        if( is[ i + k ] >= vs.size() )
                        {
                            goto skip;
                        }
                        xf( vs[ is[ i + k ] ].position, &t[ k * 3 ] );
                    }
                    worldTris.push_back( t );
                skip:;
                }
            }
        }
        if( worldTris.empty() )
        {
            // only lights in here, the game has the map: nothing to compare with
            e.exists  = true;
            e.ambient = -1;
            return e;
        }
        const float lim2 = fillLightDistance * fillLightDistance;
        const float P[ 3 ] = { pos.data[ 0 ], pos.data[ 1 ], pos.data[ 2 ] };
        for( const auto& t : worldTris )
        {
            // cheap reject on the triangle's bounds
            float d2 = 0;
            for( int k = 0; k < 3; k++ )
            {
                const float lo = std::min( { t[ k ], t[ 3 + k ], t[ 6 + k ] } );
                const float hi = std::max( { t[ k ], t[ 3 + k ], t[ 6 + k ] } );
                const float d  = P[ k ] < lo ? lo - P[ k ] : P[ k ] > hi ? P[ k ] - hi : 0.0f;
                d2 += d * d;
            }
            if( d2 > lim2 )
            {
                continue;
            }
            // closest point on the triangle (Ericson, Real-Time Collision Detection 5.1.5)
            auto sub3 = []( const float* a, const float* b, float* o ) {
                o[ 0 ] = a[ 0 ] - b[ 0 ]; o[ 1 ] = a[ 1 ] - b[ 1 ]; o[ 2 ] = a[ 2 ] - b[ 2 ];
            };
            auto dot3 = []( const float* a, const float* b ) { return a[ 0 ] * b[ 0 ] + a[ 1 ] * b[ 1 ] + a[ 2 ] * b[ 2 ]; };
            const float *A = &t[ 0 ], *B = &t[ 3 ], *C = &t[ 6 ];
            float ab[ 3 ], ac[ 3 ], ap[ 3 ], bp[ 3 ], cp[ 3 ], q[ 3 ];
            sub3( B, A, ab ); sub3( C, A, ac ); sub3( P, A, ap );
            const float d1 = dot3( ab, ap ), d2b = dot3( ac, ap );
            sub3( P, B, bp );
            const float d3 = dot3( ab, bp ), d4 = dot3( ac, bp );
            sub3( P, C, cp );
            const float d5 = dot3( ab, cp ), d6 = dot3( ac, cp );
            const float va = d3 * d6 - d5 * d4, vb = d5 * d2b - d1 * d6, vc = d1 * d4 - d3 * d2b;
            if( d1 <= 0 && d2b <= 0 ) { q[ 0 ] = A[ 0 ]; q[ 1 ] = A[ 1 ]; q[ 2 ] = A[ 2 ]; }
            else if( d3 >= 0 && d4 <= d3 ) { q[ 0 ] = B[ 0 ]; q[ 1 ] = B[ 1 ]; q[ 2 ] = B[ 2 ]; }
            else if( d6 >= 0 && d5 <= d6 ) { q[ 0 ] = C[ 0 ]; q[ 1 ] = C[ 1 ]; q[ 2 ] = C[ 2 ]; }
            else if( vc <= 0 && d1 >= 0 && d3 <= 0 )
            {
                const float v = d1 / ( d1 - d3 );
                for( int k = 0; k < 3; k++ ) q[ k ] = A[ k ] + ab[ k ] * v;
            }
            else if( vb <= 0 && d2b >= 0 && d6 <= 0 )
            {
                const float w = d2b / ( d2b - d6 );
                for( int k = 0; k < 3; k++ ) q[ k ] = A[ k ] + ac[ k ] * w;
            }
            else if( va <= 0 && ( d4 - d3 ) >= 0 && ( d5 - d6 ) >= 0 )
            {
                const float w = ( d4 - d3 ) / ( ( d4 - d3 ) + ( d5 - d6 ) );
                for( int k = 0; k < 3; k++ ) q[ k ] = B[ k ] + ( C[ k ] - B[ k ] ) * w;
            }
            else
            {
                const float den = 1.0f / ( va + vb + vc ), v = vb * den, w = vc * den;
                for( int k = 0; k < 3; k++ ) q[ k ] = A[ k ] + ab[ k ] * v + ac[ k ] * w;
            }
            float pq[ 3 ];
            sub3( P, q, pq );
            if( dot3( pq, pq ) <= lim2 )
            {
                e.exists  = true;
                e.ambient = -1;
                return e;
            }
        }
        e.exists  = true;
        e.ambient = 1;
        debug::Info( "{}: light at ({:.0f} {:.0f} {:.0f}) floats away from geometry: a fill light",
                     gltfPath, P[ 0 ], P[ 1 ], P[ 2 ] );
        return e;
    };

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
                .lightstyle = std::clamp( light.lightstyle, 0, 255 ),
                .isVolumetric = light.isVolumetric,
                .ambient = light.ambient,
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
                    .extra = resolveAmbient( extra, position ),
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
                    .extra = resolveAmbient( extra, position ),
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
                                   : children )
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
                    .extra        = resolveAmbient( makeExtras( srcNode->light->extras.data ), position ),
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
                    .extra        = resolveAmbient( makeExtras( srcNode->light->extras.data ), position ),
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

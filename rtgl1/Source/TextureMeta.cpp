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

#include "TextureMeta.h"
#include "TextureMetaResolve.h"

#include "Const.h"
#include "Utils.h"


namespace
{
std::string_view TEXTURES_FILENAME = "textures.json";

template< size_t N >
    requires( N == 3 || N == 4 )
RgColor4DPacked32 ClampAndPackColor( std::array< int, N > color )
{
    if constexpr( N == 3 )
    {
        uint8_t rgb[] = {
            uint8_t( std::clamp( color[ 0 ], 0, 255 ) ),
            uint8_t( std::clamp( color[ 1 ], 0, 255 ) ),
            uint8_t( std::clamp( color[ 2 ], 0, 255 ) ),
        };
        return RTGL1::Utils::PackColor( rgb[ 0 ], rgb[ 1 ], rgb[ 2 ], 255 );
    }
    if constexpr( N == 4 )
    {
        uint8_t rgba[] = {
            uint8_t( std::clamp( color[ 0 ], 0, 255 ) ),
            uint8_t( std::clamp( color[ 1 ], 0, 255 ) ),
            uint8_t( std::clamp( color[ 2 ], 0, 255 ) ),
            uint8_t( std::clamp( color[ 3 ], 0, 255 ) ),
        };
        return RTGL1::Utils::PackColor( rgba[ 0 ], rgba[ 1 ], rgba[ 2 ], rgba[ 3 ] );
    }

    assert( 0 );
    return 0;
}

}

RTGL1::TextureMetaManager::TextureMetaManager( std::filesystem::path _databaseFolder )
    : databaseFolder( std::move( _databaseFolder ) )
{
    sourceGlobal = databaseFolder / TEXTURES_FILENAME;
}

auto RTGL1::TextureMetaManager::Access( const char* pTextureName ) const
    -> const std::optional< TextureMeta >&
{
    static const std::optional< TextureMeta > nothing;
    if( Utils::IsCstrEmpty( pTextureName ) )
    {
        return nothing;
    }
    if( auto found = resolved.find( std::string_view( pTextureName ) ); found != resolved.end() )
    {
        return found->second;
    }
    return resolved.emplace( pTextureName, Resolve( pTextureName ) ).first->second;
}

auto RTGL1::TextureMetaManager::Resolve( const char* pTextureName ) const
    -> std::optional< TextureMeta >
{
    if( Utils::IsCstrEmpty( pTextureName ) )
    {
        return std::nullopt;
    }

    const std::string name = CanonicalTextureRuleName( pTextureName );
    TextureMeta result{};
    bool foundAny = false;
    const std::string base = UnlabeledTextureName( name );
    auto applyAll = [ & ]( const std::string& key ) {
        bool any = false;
        if( key == name && base != name )
        {
            // what every map has, but not what is meant for the other parts of this one
            for( const auto* source : { &dataGlobal, &liveGlobal } )
            {
                if( auto found = source->find( base ); found != source->end() )
                {
                    ApplyTextureMetaPatch( result, found->second );
                    any = true;
                }
            }
        }
        for( const auto* source : { &dataGlobal, &liveGlobal, &dataScene, &liveScene } )
        {
            if( auto found = source->find( key ); found != source->end() )
            {
                ApplyTextureMetaPatch( result, found->second );
                any = true;
            }
        }
        return any;
    };
    // Field-level inheritance, from renderer defaults through global and map layers.
    foundAny = applyAll( name );
    // a preset ("@name" entry) is applied first, the texture's own fields override it
    if( foundAny && !result.preset.empty() && result.preset != name )
    {
        const std::string preset = CanonicalTextureRuleName( result.preset );
        result = TextureMeta{};
        applyAll( preset );
        applyAll( name );
        result.preset = preset;
    }
    return foundAny ? std::optional< TextureMeta >( result ) : std::nullopt;
}

auto RTGL1::TextureMetaManager::AccessConfig( std::string_view textureName,
                                               bool perScene ) const
    -> std::optional< TextureMetaConfig >
{
    const std::string name = CanonicalTextureRuleName( textureName );
    TextureMetaConfig result{};
    result.textureName = name;
    bool foundAny = false;
    auto merge = [ & ]( const auto& source ) {
        if( auto found = source.find( name ); found != source.end() )
        {
            MergeTextureMetaPatch( result, found->second );
            foundAny = true;
        }
    };
    if( perScene )
    {
        merge( dataScene );
        merge( liveScene );
    }
    else
    {
        merge( dataGlobal );
        merge( liveGlobal );
    }
    return foundAny ? std::optional< TextureMetaConfig >( std::move( result ) ) : std::nullopt;
}

void RTGL1::TextureMetaManager::SetLiveOverride( std::string textureName,
                                                  TextureMetaConfig value,
                                                  bool perScene )
{
    resolved.clear();
    textureName = CanonicalTextureRuleName( textureName );
    value.textureName = textureName;
    ( perScene ? liveScene : liveGlobal ).insert_or_assign( std::move( textureName ),
                                                            std::move( value ) );
}

void RTGL1::TextureMetaManager::ClearLiveOverrides()
{
    resolved.clear();
    liveGlobal.clear();
    liveScene.clear();
}

std::vector< std::string > RTGL1::TextureMetaManager::GetConfiguredTextureNames() const
{
    std::vector< std::string > result;
    auto append = [ &result ]( const auto& source ) {
        for( const auto& [ name, unused ] : source )
        {
            if( std::ranges::find( result, name ) == result.end() )
            {
                result.push_back( name );
            }
        }
    };
    append( dataGlobal );
    append( dataScene );
    append( liveGlobal );
    append( liveScene );
    std::ranges::sort( result );
    return result;
}

void RTGL1::TextureMetaManager::RereadFromFiles( std::filesystem::path sceneFile )
{
    sourceScene = std::move( sceneFile );

    resolved.clear();
    dataGlobal.clear();
    dataScene.clear();

    auto reread = [ this ]( const std::filesystem::path& filepath, auto& data ) {
        if( !std::filesystem::exists( filepath ) )
        {
            return;
        }

        if( auto arr = json_parser::ReadFileAs< TextureMetaArray >( filepath ) )
        {
            for( TextureMetaConfig& v : arr->array )
            {
                const std::string key = CanonicalTextureRuleName( v.textureName );
                if( !data.contains( key ) )
                {
                    v.textureName = key;
                    data.insert_or_assign( key, std::move( v ) );
                }
                else
                {
                    debug::Warning( "{}: textureName \"{}\" seen not once in the array, ignoring",
                                    filepath.string(),
                                    key );
                }
            }

            debug::Info( "Reloaded texture meta: {}", filepath.string() );
        }
    };

    reread( sourceGlobal, dataGlobal );
    reread( sourceScene, dataScene );
}

bool RTGL1::TextureMetaManager::Modify( RgMeshPrimitiveInfo& prim,
                                        RgEditorInfo&        editor,
                                        bool                 isStatic ) const
{
    assert( prim.pEditorInfo == &editor );

    if( const auto& meta = Access( prim.pTextureName ) )
    {
        if( meta->forceGenerateNormals )
        {
            prim.flags &= ~RG_MESH_PRIMITIVE_DONT_GENERATE_NORMALS;
        }

        if( meta->forceExactNormals )
        {
            prim.flags |= RG_MESH_PRIMITIVE_FORCE_EXACT_NORMALS;
        }

        if( meta->forceAlphaTest )
        {
            prim.flags |= RG_MESH_PRIMITIVE_ALPHA_TESTED;
        }

        if( meta->forceOpaque )
        {
            prim.flags &= ~RG_MESH_PRIMITIVE_TRANSLUCENT;
            prim.flags &= ~RG_MESH_PRIMITIVE_WATER;
            prim.flags &= ~RG_MESH_PRIMITIVE_GLASS;
            prim.flags &= ~RG_MESH_PRIMITIVE_MIRROR;
            prim.flags &= ~RG_MESH_PRIMITIVE_ACID;

            auto c     = Utils::UnpackColor4DPacked32Components( prim.color );
            prim.color = Utils::PackColor( c[ 0 ], c[ 1 ], c[ 2 ], 255 );
        }
        else if( meta->forceTranslucent )
        {
            prim.flags |= RG_MESH_PRIMITIVE_TRANSLUCENT;
        }
        bool isTranslucent =
            ( prim.flags & RG_MESH_PRIMITIVE_TRANSLUCENT ) ||
            ( Utils::UnpackAlphaFromPacked32( prim.color ) < MESH_TRANSLUCENT_ALPHA_THRESHOLD );

        {
            editor.attachedLight.intensity = meta->attachedLightIntensity;
            editor.attachedLight.color     = Utils::PackColor( meta->attachedLightColor[ 0 ],
                                                           meta->attachedLightColor[ 1 ],
                                                           meta->attachedLightColor[ 2 ],
                                                           255 );
            editor.attachedLightExists =
                editor.attachedLight.intensity > 0.0f &&
                !Utils::IsColor4DPacked32Zero< false >( editor.attachedLight.color );

            if( meta->attachedLightEvenOnDynamic )
            {
                editor.attachedLightEvenOnDynamic = true;
            }
        }

        if( ( meta->isWater ) || ( meta->isWaterIfTranslucent && isTranslucent ) )
        {
            prim.flags |= RG_MESH_PRIMITIVE_WATER;
            prim.flags &= ~RG_MESH_PRIMITIVE_GLASS;
            prim.flags &= ~RG_MESH_PRIMITIVE_MIRROR;
            prim.flags &= ~RG_MESH_PRIMITIVE_ACID;
        }
        else if( ( meta->isGlass ) || ( meta->isGlassIfTranslucent && isTranslucent ) )
        {
            prim.flags &= ~RG_MESH_PRIMITIVE_WATER;
            prim.flags |= RG_MESH_PRIMITIVE_GLASS;
            prim.flags &= ~RG_MESH_PRIMITIVE_MIRROR;
            prim.flags &= ~RG_MESH_PRIMITIVE_ACID;
        }
        else if( meta->isMirror )
        {
            prim.flags &= ~RG_MESH_PRIMITIVE_WATER;
            prim.flags &= ~RG_MESH_PRIMITIVE_GLASS;
            prim.flags |= RG_MESH_PRIMITIVE_MIRROR;
            prim.flags &= ~RG_MESH_PRIMITIVE_ACID;
        }
        else if( meta->isAcid )
        {
            prim.flags &= ~RG_MESH_PRIMITIVE_WATER;
            prim.flags &= ~RG_MESH_PRIMITIVE_GLASS;
            prim.flags &= ~RG_MESH_PRIMITIVE_MIRROR;
            prim.flags |= RG_MESH_PRIMITIVE_ACID;
        }

        if( meta->isGlassIfSmooth )
        {
            prim.flags |= RG_MESH_PRIMITIVE_GLASS_IF_SMOOTH;
        }
        else if( meta->isMirrorIfSmooth )
        {
            prim.flags |= RG_MESH_PRIMITIVE_MIRROR_IF_SMOOTH;
        }

        if( meta->isThinMedia )
        {
            prim.flags |= RG_MESH_PRIMITIVE_THIN_MEDIA;
        }

        prim.emissive = Utils::Saturate( meta->emissiveMult );

        editor.pbrInfoExists = true;
        {
            editor.pbrInfo.metallicDefault  = Utils::Saturate( meta->metallicDefault );
            editor.pbrInfo.roughnessDefault = Utils::Saturate( meta->roughnessDefault );
        }

        if( !meta->detailMaterial.empty() || meta->parallaxDepth > 0.0f ||
            meta->roughnessExplicit || meta->metallicExplicit || meta->retroKeepPbr || meta->retroParallax )
        {
            editor.surfaceDetailExists = true;
            editor.surfaceDetail       = RgEditorSurfaceDetailInfo{
                      .pDetailMaterialName = meta->detailMaterial.empty()
                                                 ? nullptr
                                                 : InternName( meta->detailMaterial ),
                      .detailSize          = std::max( meta->detailSize, 0.01f ),
                      .detailStrength      = Utils::Saturate( meta->detailStrength ),
                      .parallaxDepth       = std::max( meta->parallaxDepth, 0.0f ),
                      .roughnessOverride   = meta->roughnessExplicit,
                      .metallicOverride    = meta->metallicExplicit,
                      .retroKeepPbr        = meta->retroKeepPbr,
                      .retroParallax       = meta->retroParallax,
            };
        }

        if( meta->forceIgnore )
        {
            return false;
        }

        if( meta->forceIgnoreIfRasterized && isTranslucent )
        {
            return false;
        }
    }

    return true;
}

void RTGL1::TextureMetaManager::RereadFromFiles( std::string_view currentSceneName )
{
    RereadFromFiles( databaseFolder / SCENES_FOLDER / currentSceneName / TEXTURES_FILENAME );
}

void RTGL1::TextureMetaManager::OnFileChanged( FileType                     type,
                                               const std::filesystem::path& filepath )
{
    if( type == FileType::JSON )
    {
        if( filepath == sourceGlobal || filepath == sourceScene )
        {
            RereadFromFiles( sourceScene );
        }
    }
}

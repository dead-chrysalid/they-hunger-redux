// Copyright (c) 2026 They Still Hunger contributors
// SPDX-License-Identifier: MIT

#pragma once

#include "JsonParser.h"

namespace RTGL1
{
inline std::string CanonicalTextureRuleName( std::string_view textureName )
{
    std::string result( textureName );
    const size_t separator = result.find_last_of( "/\\:" );
    const size_t leaf = separator == std::string::npos ? 0 : separator + 1;
    if( leaf + 1 < result.size() && result[ leaf ] == '-' &&
        result[ leaf + 1 ] >= '0' && result[ leaf + 1 ] <= '9' )
    {
        // GoldSrc -0/-1/... textures are random tiling frames of one material.
        // Rules target the family so every surface receives the same metadata.
        result[ leaf + 1 ] = '0';
    }
    // names of map textures come in capitals from a .bsp and in small letters from a .glb
    if( result.starts_with( "#maps/" ) )
    {
        for( char& c : result )
        {
            c = c >= 'A' && c <= 'Z' ? char( c - 'A' + 'a' ) : c;
        }
    }
    return result;
}

// Joined maps: "#maps/name@they6.mip" is the texture "#maps/name.mip" with settings of its own
inline std::string UnlabeledTextureName( std::string_view textureName )
{
    std::string  result( textureName );
    const size_t at = result.rfind( '@' ), dot = result.rfind( '.' );
    if( result.starts_with( "#maps/" ) && at != std::string::npos && at > 6 )
    {
        result.erase( at, dot != std::string::npos && dot > at ? dot - at : std::string::npos );
    }
    return result;
}

#define RT_TEXTURE_META_OPTIONAL_FIELDS( F ) \
    F( forceIgnore ) F( forceIgnoreIfRasterized ) F( forceAlphaTest ) \
    F( forceTranslucent ) F( forceOpaque ) F( forceGenerateNormals ) \
    F( forceExactNormals ) F( isMirror ) F( isWater ) F( isWaterIfTranslucent ) \
    F( isGlass ) F( isGlassIfTranslucent ) F( isAcid ) F( isGlassIfSmooth ) \
    F( isMirrorIfSmooth ) F( isThinMedia ) F( metallicDefault ) F( roughnessDefault ) \
    F( emissiveMult ) F( attachedLightIntensity ) F( attachedLightColor ) \
    F( attachedLightEvenOnDynamic ) F( preset ) F( parallaxDepth ) F( detailMaterial ) \
    F( detailSize ) F( detailStrength ) F( smoothNormalsAngle ) F( retroKeepPbr ) F( retroParallax )

inline void ApplyTextureMetaPatch( TextureMeta& dst, const TextureMetaConfig& src )
{
#define APPLY_FIELD( name ) if( src.name ) dst.name = *src.name;
    RT_TEXTURE_META_OPTIONAL_FIELDS( APPLY_FIELD )
#undef APPLY_FIELD
    if( src.metallicDefault ) dst.metallicExplicit = true;
    if( src.roughnessDefault ) dst.roughnessExplicit = true;
}

inline void MergeTextureMetaPatch( TextureMetaConfig& dst, const TextureMetaConfig& src )
{
#define MERGE_FIELD( name ) if( src.name ) dst.name = src.name;
    RT_TEXTURE_META_OPTIONAL_FIELDS( MERGE_FIELD )
#undef MERGE_FIELD
}

inline size_t CountConfiguredTextureFields( const TextureMetaConfig& src )
{
    size_t count = 0;
#define COUNT_FIELD( name ) if( src.name ) ++count;
    RT_TEXTURE_META_OPTIONAL_FIELDS( COUNT_FIELD )
#undef COUNT_FIELD
    return count;
}

template< typename... Patches >
TextureMeta ResolveTextureMeta( const Patches*... patches )
{
    TextureMeta result{};
    ( ( patches ? ApplyTextureMetaPatch( result, *patches ) : void() ), ... );
    return result;
}
}

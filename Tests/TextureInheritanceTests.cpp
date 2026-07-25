// Copyright (c) 2026 They Still Hunger contributors
// SPDX-License-Identifier: MIT

#include "TextureMetaResolve.h"

#include <cassert>

int main()
{
    RTGL1::TextureMetaConfig global{};
    global.forceOpaque = true;
    global.metallicDefault = 0.25f;
    global.roughnessDefault = 0.7f;
    global.attachedLightColor = std::array< uint8_t, 3 >{ 10, 20, 30 };

    RTGL1::TextureMetaConfig map{};
    map.forceOpaque = false;
    map.roughnessDefault = 0.1f;
    map.attachedLightIntensity = 42.0f;

    const RTGL1::TextureMeta effective = RTGL1::ResolveTextureMeta( &global, &map );
    assert( !effective.forceOpaque );
    assert( effective.metallicDefault == 0.25f );
    assert( effective.roughnessDefault == 0.1f );
    assert( effective.attachedLightIntensity == 42.0f );
    assert( effective.attachedLightColor == ( std::array< uint8_t, 3 >{ 10, 20, 30 } ) );

    // Unused global fields retain renderer defaults.
    const RTGL1::TextureMeta defaults = RTGL1::ResolveTextureMeta< RTGL1::TextureMetaConfig >( nullptr );
    assert( defaults.roughnessDefault == 1.0f );
    assert( defaults.metallicDefault == 0.0f );
    assert( !defaults.isMirror );

    RTGL1::TextureMetaConfig merged{};
    RTGL1::MergeTextureMetaPatch( merged, global );
    RTGL1::MergeTextureMetaPatch( merged, map );
    assert( merged.forceOpaque && !*merged.forceOpaque );
    assert( merged.metallicDefault == 0.25f );
    assert( merged.roughnessDefault == 0.1f );

    assert( RTGL1::CanonicalTextureRuleName( "#maps/-0glassbrick.mip" ) ==
            "#maps/-0glassbrick.mip" );
    assert( RTGL1::CanonicalTextureRuleName( "#maps/-7glassbrick.mip" ) ==
            "#maps/-0glassbrick.mip" );
    assert( RTGL1::CanonicalTextureRuleName( "-3rock" ) == "-0rock" );
    assert( RTGL1::CanonicalTextureRuleName( "#maps/+1animated.mip" ) ==
            "#maps/+1animated.mip" );
    return 0;
}

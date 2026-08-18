#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace RTGL1
{

struct InteractionOutlineStyle
{
    uint32_t packedColor = 0;
    float    haloWidth = 0.0f;
    uint32_t selected = 0;
    uint32_t xray = 0;

    bool operator==( const InteractionOutlineStyle& other ) const = default;
};

inline float InteractionDistanceAlpha( float distance, float fullDistance, float zeroDistance )
{
    zeroDistance = std::max( zeroDistance, 0.0f );
    fullDistance = std::clamp( fullDistance, 0.0f, zeroDistance );
    if( zeroDistance <= 0.0f || distance >= zeroDistance )
        return 0.0f;
    if( distance <= fullDistance || fullDistance >= zeroDistance )
        return 1.0f;
    const float t = std::clamp(
        ( distance - fullDistance ) / ( zeroDistance - fullDistance ), 0.0f, 1.0f );
    return 1.0f - t * t * ( 3.0f - 2.0f * t );
}

inline uint32_t FindOrAddInteractionStyle( std::vector< InteractionOutlineStyle >& styles,
                                           const InteractionOutlineStyle& style,
                                           size_t maximumStyles = 32 )
{
    const auto found = std::find( styles.begin(), styles.end(), style );
    if( found != styles.end() )
        return uint32_t( std::distance( styles.begin(), found ) ) + 1u;
    if( styles.size() >= maximumStyles )
        return 0u;
    styles.push_back( style );
    return uint32_t( styles.size() );
}

struct InteractionOutlineSeed
{
    uint32_t x;
    uint32_t y;
    uint32_t styleId;
};

inline uint32_t PackInteractionOutlineSeed( InteractionOutlineSeed seed )
{
    if( seed.x > 0x1FFFu || seed.y > 0x1FFFu || seed.styleId == 0u || seed.styleId > 0x3Fu )
        return 0u;
    return seed.x | ( seed.y << 13u ) | ( seed.styleId << 26u );
}

inline InteractionOutlineSeed UnpackInteractionOutlineSeed( uint32_t packed )
{
    return {
        .x = packed & 0x1FFFu,
        .y = ( packed >> 13u ) & 0x1FFFu,
        .styleId = packed >> 26u,
    };
}

struct InteractionOutlineProfile
{
    float core;
    float halo;
    float combinedIntensity;
};

inline InteractionOutlineProfile EvaluateInteractionOutlineProfile(
    float distance, float coreWidth, float haloWidth, float falloff,
    float coreIntensity, float opacity )
{
    coreWidth = std::max( coreWidth, 0.0001f );
    haloWidth = std::max( haloWidth, coreWidth );
    falloff = std::max( falloff, 0.0f );
    const float core = std::exp2( -falloff * std::pow( distance / coreWidth, 2.0f ) );
    const float wide = std::exp2( -falloff * std::pow( distance / haloWidth, 2.0f ) );
    const float halo = std::max( wide - core, 0.0f );
    return { core, halo, opacity * ( coreIntensity * core + halo ) };
}

}

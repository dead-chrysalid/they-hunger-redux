#include "Common.h"
#include "DrawFrameInfo.h"
#include "InteractionOutlineMath.h"

#include <cassert>
#include <cmath>

namespace
{
bool Close( float a, float b, float epsilon = 0.0001f )
{
    return std::abs( a - b ) <= epsilon;
}
}

int main()
{
    using namespace RTGL1;

    assert( Close( InteractionDistanceAlpha( 100.0f, 200.0f, 240.0f ), 1.0f ) );
    assert( Close( InteractionDistanceAlpha( 200.0f, 200.0f, 240.0f ), 1.0f ) );
    assert( Close( InteractionDistanceAlpha( 220.0f, 200.0f, 240.0f ), 0.5f ) );
    assert( Close( InteractionDistanceAlpha( 240.0f, 200.0f, 240.0f ), 0.0f ) );
    assert( Close( InteractionDistanceAlpha( 300.0f, 200.0f, 240.0f ), 0.0f ) );
    assert( Close( InteractionDistanceAlpha( 199.0f, 200.0f, 200.0f ), 1.0f ) );
    assert( Close( InteractionDistanceAlpha( 200.0f, 200.0f, 200.0f ), 0.0f ) );
    assert( Close( InteractionDistanceAlpha( 239.0f, 999.0f, 240.0f ), 1.0f ) );
    assert( Close( InteractionDistanceAlpha( 0.0f, -50.0f, -1.0f ), 0.0f ) );

    std::vector< InteractionOutlineStyle > styles;
    const InteractionOutlineStyle base{ 0xFF00FFFFu, 3.0f, 0u, 0u };
    assert( FindOrAddInteractionStyle( styles, base ) == 1u );
    assert( FindOrAddInteractionStyle( styles, base ) == 1u );
    assert( FindOrAddInteractionStyle( styles, { 0xFF00FFFFu, 16.0f, 1u, 0u } ) == 2u );
    for( uint32_t i = 2; i < 32; ++i )
        assert( FindOrAddInteractionStyle( styles, { i, float( i ), 0u, 0u } ) != 0u );
    assert( styles.size() == 32u );
    assert( FindOrAddInteractionStyle( styles, { 999u, 2.0f, 0u, 1u } ) == 0u );

    const uint32_t packedSeed = PackInteractionOutlineSeed( { 8191u, 4095u, 32u } );
    assert( packedSeed != 0u );
    const auto seed = UnpackInteractionOutlineSeed( packedSeed );
    assert( seed.x == 8191u && seed.y == 4095u && seed.styleId == 32u );
    assert( PackInteractionOutlineSeed( { 8192u, 0u, 1u } ) == 0u );

    const auto atEdge = EvaluateInteractionOutlineProfile( 0.0f, 1.25f, 3.0f, 2.0f, 1.4f, 0.5f );
    assert( Close( atEdge.core, 1.0f ) );
    assert( Close( atEdge.halo, 0.0f ) );
    assert( Close( atEdge.combinedIntensity, 0.7f ) );
    const auto outside = EvaluateInteractionOutlineProfile( 3.0f, 1.25f, 3.0f, 2.0f, 1.4f, 0.0f );
    assert( outside.core < 0.01f && outside.halo > 0.0f );
    assert( Close( outside.combinedIntensity, 0.0f ) );

    const auto defaults = detail::DefaultParams< RgDrawFrameInteractionOutlineParams >::value;
    assert( defaults.sType == RG_STRUCTURE_TYPE_INTERACTION_OUTLINE );
    assert( Close( defaults.nearbyCoreWidth, 1.25f ) );
    assert( Close( defaults.selectedCoreWidth, 1.75f ) );
    assert( Close( defaults.coreIntensity, 1.40f ) );
    assert( Close( defaults.haloFalloff, 2.0f ) );
    assert( defaults.diagnosticView == RG_INTERACTION_OUTLINE_DIAGNOSTIC_FINAL );

    return 0;
}

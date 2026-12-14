#ifndef HYBRID_QUARTER_RAYS_H_
#define HYBRID_QUARTER_RAYS_H_

// hybrid quarter rays: the pixel of each 2x2 block (regular pixel space) that traces shadow / AO
// rays this frame; the others store HYBRID_NO_SAMPLE and borrow its result. The order alternates
// checkerboard parity, so both halves of a glass / water split refresh every other frame
#define HYBRID_NO_SAMPLE -1.0
ivec2 hybridRayPixelOfBlock( const ivec2 regularPix )
{
    const uint  f = globalUniform.frameId & 3u;
    const ivec2 o = f == 0u ? ivec2( 0, 0 ) : f == 1u ? ivec2( 1, 0 ) : f == 2u ? ivec2( 1, 1 ) : ivec2( 0, 1 );
    return ( regularPix & ~1 ) + o;
}
bool hybridTracesRays( const ivec2 regularPix )
{
    return globalUniform.hybridQuarterRays == 0 || hybridRayPixelOfBlock( regularPix ) == regularPix;
}

#endif

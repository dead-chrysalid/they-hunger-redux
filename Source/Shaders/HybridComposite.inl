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

// Hybrid lighting: materials applied to the (noise-free) direct + indirect, no denoising.
// Mirrors CmNrdComposite.

// Shared by CmHybridComposite.comp and CmHybridBlurH.comp

#define DESC_SET_FRAMEBUFFERS 0
#define DESC_SET_GLOBAL_UNIFORM 1
#define DESC_SET_LIGHTMAP 2
#include "ShaderCommonGLSLFunc.h"
#include "BRDF.h"
#include "HybridQuarterRays.h"

layout( local_size_x = COMPUTE_SVGF_ATROUS_GROUP_SIZE_X,
        local_size_y = COMPUTE_SVGF_ATROUS_GROUP_SIZE_X,
        local_size_z = 1 ) in;

// The direct pass leaves two terms that come from a fixed per-pixel ray pattern:
// contact occlusion (IndirHitDist, checkerboard space) and the soft shadow ratio
// (NrdDiffIn, regular space). A separable depth / normal aware blur in regular pixel space
// turns the patterns into gradients; lighting itself (normal maps, texel relief) isn't blurred.
// HYBRID_BLUR_HORIZONTAL: first pass, writes (shadow, occlusion) to NrdSpecIn;
// otherwise: the vertical pass, reading NrdSpecIn, done inside the composite.
#define HYBRID_BLUR_RADIUS 3

void hybridBlur( const ivec2 pix, const ivec2 axis, out vec3 out_shadow, out float out_occl )
{
    const ivec2 chPix0  = getCheckerboardPix( pix );
    const float depth0  = texelFetch( framebufDepthWorld_Sampler, chPix0, 0 ).r;
    const vec3  normal0 = texelFetchNormal( chPix0 );

    vec3  shadowSum = vec3( 0.0 );
    float occlSum   = 0.0;
    float wsum      = 0.0;

    for( int i = -HYBRID_BLUR_RADIUS; i <= HYBRID_BLUR_RADIUS; i++ )
    {
        const ivec2 p = pix + axis * i;
        if( any( lessThan( p, ivec2( 0 ) ) ) ||
            p.x >= int( globalUniform.renderWidth ) || p.y >= int( globalUniform.renderHeight ) )
        {
            continue;
        }
        const ivec2 chP = getCheckerboardPix( p );
        if( isSkyPix( chP ) )
        {
            continue;
        }

        const float depth  = texelFetch( framebufDepthWorld_Sampler, chP, 0 ).r;
        const vec3  normal = texelFetchNormal( chP );

        const float wsLut[ 4 ] = { 1.0, 0.8824969, 0.6065307, 0.3246525 };
        const float ws = wsLut[ abs( i ) ];
        const float wd = exp( -abs( depth - depth0 ) / max( 0.02 * depth0, 0.01 ) );
        const float nd = max( dot( normal, normal0 ), 0.0 );
        const float n2 = nd * nd;
        const float n4 = n2 * n2;
        const float n8 = n4 * n4;
        const float wn = n8 * n8;
        const float w  = ws * wd * wn;

#ifdef HYBRID_BLUR_HORIZONTAL
        // output of the temporal pass
        const vec4 h = texelFetch( framebufAccumHistoryLength_Sampler, chP, 0 );
        shadowSum += w * h.rgb;
        occlSum += w * h.a;
#else
        const vec4 h = texelFetch( framebufNrdSpecIn_Sampler, p, 0 );
        shadowSum += w * h.rgb;
        occlSum += w * h.a;
#endif
        wsum += w;
    }

    out_shadow = wsum > 0.0 ? clamp( shadowSum / wsum, vec3( 0.0 ), vec3( 1.0 ) ) : vec3( 1.0 );
    out_occl   = wsum > 0.0 ? clamp( occlSum / wsum, 0.0, 1.0 ) : 1.0;
}

#if defined( HYBRID_TEMPORAL )
// raw shadow (rgb) and occlusion (a) at a checkerboard pixel; HYBRID_NO_SAMPLE if not traced
vec4 hybridRawAt( const ivec2 chPix )
{
    return vec4( texelFetch( framebufNrdDiffIn_Sampler, getRegularPixFromCheckerboardPix( chPix ), 0 ).rgb,
                 texelFetch( framebufIndirHitDist_Sampler, chPix, 0 ).r );
}

// quarter rays: a pixel that didn't trace this frame borrows from the one of its 2x2 block that
// did, if it's the same surface; 'valid' is false if there's nothing to borrow
vec4 hybridRawFilled( const ivec2 chPix, const float depth, const vec3 normal, out bool valid )
{
    vec4 raw = hybridRawAt( chPix );
    valid    = raw.a >= 0.0;
    if( valid )
    {
        return raw;
    }
    // the traced pixels of this frame within 2 pixels (2x2 blocks: at least 4 of them), the
    // closest in depth on the same surface; else their average, flagged invalid
    const ivec2 regular  = getRegularPixFromCheckerboardPix( chPix );
    const ivec2 blockRep = hybridRayPixelOfBlock( regular ) - ( regular & ~1 );
    vec4        best = vec4( 1.0 ), any4 = vec4( 0.0 );
    float       bestDz = 1e9, anyN = 0.0;
    for( int by = -2; by <= 2; by += 2 )
    {
        for( int bx = -2; bx <= 2; bx += 2 )
        {
            const ivec2 r = ( regular & ~1 ) + ivec2( bx, by ) + blockRep;
            if( any( lessThan( r, ivec2( 0 ) ) ) ||
                any( greaterThanEqual( r, ivec2( globalUniform.renderWidth, globalUniform.renderHeight ) ) ) ||
                any( greaterThan( abs( r - regular ), ivec2( 2 ) ) ) )
            {
                continue;
            }
            const ivec2 q = getCheckerboardPix( r );
            if( isSkyPix( q ) )
            {
                continue;
            }
            const vec4 v = hybridRawAt( q );
            if( v.a < 0.0 )
            {
                continue;
            }
            any4 += v;
            anyN += 1.0;
            const float dz = abs( texelFetch( framebufDepthWorld_Sampler, q, 0 ).r - depth );
            if( dz < max( 0.03 * depth, 0.05 ) && dot( texelFetchNormal( q ), normal ) > 0.9 && dz < bestDz )
            {
                bestDz = dz;
                best   = v;
            }
        }
    }
    valid = bestDz < 1e9;
    return valid ? best : ( anyN > 0.0 ? any4 / anyN : vec4( 1.0 ) );
}

// Checkerboard pixel space, as SVGF: the raw (shadow, occlusion) of this frame is blended
// into the reprojected history, which is first clamped to the 3x3 range of the raw values,
// so moving hard shadows don't trail while noisy (penumbra / shared ray) regions converge.
void main()
{
    const ivec2 pix = ivec2( gl_GlobalInvocationID.x, gl_GlobalInvocationID.y );
    if( pix.x >= uint( globalUniform.renderWidth ) || pix.y >= uint( globalUniform.renderHeight ) )
    {
        return;
    }

    if( isSkyPix( pix ) )
    {
        imageStore( framebufAccumHistoryLength, pix, vec4( 1.0 ) );
        imageStore( framebufDiffAccumMoments, pix, vec4( 0.0 ) );
        return;
    }

    const float depth  = texelFetch( framebufDepthWorld_Sampler, pix, 0 ).r;
    const vec3  normal = texelFetchNormal( pix );
    bool        rawValid;
    const vec4  raw = hybridRawFilled( pix, depth, normal, rawValid );

    const uint maxFrames = globalUniform.hybridTemporalFrames;
    if( maxFrames <= 1 )
    {
        imageStore( framebufAccumHistoryLength, pix, raw );
        imageStore( framebufDiffAccumMoments, pix, vec4( 1.0, 0.0, 0.0, 0.0 ) );
        return;
    }

    // neighbourhood range of the raw values
    vec4 mn = rawValid ? raw : vec4( 1e9 ), mx = rawValid ? raw : vec4( -1e9 );
    for( int yy = -1; yy <= 1; yy++ )
    {
        for( int xx = -1; xx <= 1; xx++ )
        {
            const ivec2 q = pix + ivec2( xx, yy );
            if( ( xx == 0 && yy == 0 ) || any( lessThan( q, ivec2( 0 ) ) ) ||
                q.x >= int( globalUniform.renderWidth ) || q.y >= int( globalUniform.renderHeight ) ||
                isSkyPix( q ) )
            {
                continue;
            }
            const vec4 v = hybridRawAt( q );
            if( v.a < 0.0 )
            {
                continue;
            }
            mn = min( mn, v );
            mx = max( mx, v );
        }
    }

    const ivec3 chRenderArea = getCheckerboardedRenderArea( pix );
    const float motionZ      = texelFetch( framebufMotion_Sampler, pix, 0 ).z;

    const vec2  posPrev = getPrevScreenPos( framebufMotion_Sampler, pix );
    const ivec2 pixPrev = ivec2( floor( posPrev - 0.5 ) );
    const vec2  subPix  = ( posPrev - 0.5 ) - floor( posPrev - 0.5 );
    const float bilinearWeights[ 2 ][ 2 ] = {
        { ( 1.0 - subPix.x ) * ( 1.0 - subPix.y ), subPix.x * ( 1.0 - subPix.y ) },
        { ( 1.0 - subPix.x ) * subPix.y, subPix.x * subPix.y },
    };

    vec4  prev      = vec4( 0.0 );
    float lenPrev   = 0.0;
    float weightSum = 0.0;
    for( int yy = 0; yy <= 1; yy++ )
    {
        for( int xx = 0; xx <= 1; xx++ )
        {
            const ivec2 xy = pixPrev + ivec2( xx, yy );
            if( !testPixInRenderArea( xy, chRenderArea ) )
            {
                continue;
            }
            const float depthPrev  = texelFetch( framebufDepthWorld_Prev_Sampler, xy, 0 ).r;
            const vec3  normalPrev = texelFetchNormal_Prev( xy );
            if( testReprojectedDepth( depth, depthPrev, motionZ ) && testReprojectedNormal( normal, normalPrev ) )
            {
                const float w = bilinearWeights[ yy ][ xx ];
                prev += w * texelFetch( framebufAccumHistoryLength_Prev_Sampler, xy, 0 );
                lenPrev += w * texelFetch( framebufDiffAccumMoments_Prev_Sampler, xy, 0 ).r;
                weightSum += w;
            }
        }
    }

    vec4  result = raw;
    float len    = 1.0;
    if( weightSum > 0.01 )
    {
        prev /= weightSum;
        lenPrev /= weightSum;

        // with quarter rays the neighbourhood is sparse: widen the clamp a bit
        const vec4 slack = globalUniform.hybridQuarterRays != 0 ? vec4( 0.15 ) : vec4( 0.0 );
        if( mn.a <= mx.a )
        {
            prev = clamp( prev, mn - slack, mx + slack );
        }
        len    = min( lenPrev + 1.0, float( maxFrames ) );
        // nothing borrowable this frame: keep the history
        result = rawValid ? mix( prev, raw, 1.0 / len ) : prev;
        len    = rawValid ? len : max( lenPrev, 1.0 );
    }

    imageStore( framebufAccumHistoryLength, pix, result );
    imageStore( framebufDiffAccumMoments, pix, vec4( len, 0.0, 0.0, 0.0 ) );
}

#elif defined( HYBRID_BLUR_HORIZONTAL )
void main()
{
    const ivec2 pix = ivec2( gl_GlobalInvocationID.x, gl_GlobalInvocationID.y );
    if( pix.x >= uint( globalUniform.renderWidth ) || pix.y >= uint( globalUniform.renderHeight ) )
    {
        return;
    }
    vec3  shadow = vec3( 1.0 );
    float occl   = 1.0;
    if( !isSkyPix( getCheckerboardPix( pix ) ) )
    {
        hybridBlur( pix, ivec2( 1, 0 ), shadow, occl );
    }
    imageStore( framebufNrdSpecIn, pix, vec4( shadow, occl ) );
}
#else

void main()
{
    const ivec2 pix = ivec2( gl_GlobalInvocationID.x, gl_GlobalInvocationID.y );
    if( pix.x >= uint( globalUniform.renderWidth ) || pix.y >= uint( globalUniform.renderHeight ) )
    {
        return;
    }

    const ivec2 chPix = getCheckerboardPix( pix );

    vec3 albedo     = texelFetch( framebufAlbedo_Sampler, pix, 0 ).rgb;
    vec3 throughput = texelFetch( framebufThroughput_Sampler, chPix, 0 ).rgb;
    if( ( globalUniform.debugShowFlags & DEBUG_SHOW_FLAG_ALBEDO_WHITE ) != 0 )
    {
        albedo = vec3( 1.0 );
    }

    vec3 illuminated;

    if( !isSkyPix( chPix ) )
    {
        const vec2  mr        = texelFetch( framebufMetallicRoughness_Sampler, chPix, 0 ).xy;
        const float metallic  = mr.x;
        const float roughness = mr.y;

        vec3  shadow;
        float occl;
        hybridBlur( pix, ivec2( 0, 1 ), shadow, occl );

        // direct light is stored unshadowed: the blurred shadow term is applied here
        vec3 direct   = texelFetchUnfilteredDirect( chPix ) * globalUniform.lightDirectMult * shadow * occl;
        vec3 indirect = texelFetchUnfilteredIndir( chPix );
        if( globalUniform.hybridIndirectSource == HYBRID_INDIRECT_BAKED &&
            globalUniform.lightmapAvailable != 0 )
        {
            // the baked atlas, if the surface has lightmap UVs (else the flat ambient stays)
            const uvec4 lm = texelFetch( framebufReservoirsInitial_Sampler, chPix, 0 );
            if( lm.z != 0 )
            {
                indirect = textureLod( g_lightmapAtlas_Sampler,
                                       vec2( uintBitsToFloat( lm.x ), uintBitsToFloat( lm.y ) ),
                                       0.0 ).rgb;
            }
            else
            {
                // models, sprites, anything else: the probe grid
                vec3 probe;
                if( sampleLightmapProbes( texelFetch( framebufSurfacePosition_Sampler, chPix, 0 ).xyz,
                                          texelFetchNormal( chPix ),
                                          probe ) )
                {
                    indirect = probe;
                }
            }
        }
        indirect *= globalUniform.lightIndirectMult * occl;
        vec3 specular = texelFetchUnfilteredSpecular( chPix ) * shadow +
                        indirect * globalUniform.hybridSpecularAmbient;

        // as the path traced composition: rough specular is replaced with indirect diffuse
        const float toIndir = smoothstep( FAKE_ROUGH_SPECULAR_THRESHOLD,
                                          FAKE_ROUGH_SPECULAR_THRESHOLD + FAKE_ROUGH_SPECULAR_LENGTH,
                                          roughness );
        specular = mix( specular, indirect, toIndir );

        if( ( globalUniform.debugShowFlags & DEBUG_SHOW_FLAG_ONLY_DIRECT_DIFFUSE ) != 0 )
        {
            indirect = vec3( 0.0 );
        }
        if( ( globalUniform.debugShowFlags & DEBUG_SHOW_FLAG_ONLY_INDIRECT_DIFFUSE ) != 0 )
        {
            direct = vec3( 0.0 );
        }

        const vec3 ro_s = getSpecularColor( albedo, metallic );
        const vec3 ro_d = albedo * ( 1.0 - metallic );

        illuminated = ( direct + indirect ) * ro_d + specular * ro_s;

        if( ( globalUniform.debugShowFlags & ( DEBUG_SHOW_FLAG_ONLY_DIRECT_DIFFUSE |
                                                DEBUG_SHOW_FLAG_ONLY_INDIRECT_DIFFUSE ) ) != 0 )
        {
            illuminated = ( direct + indirect ) * albedo;
        }
        else if( ( globalUniform.debugShowFlags & DEBUG_SHOW_FLAG_ONLY_SPECULAR ) != 0 )
        {
            illuminated = specular * ro_s;
        }

        illuminated *= throughput;
        illuminated *= getMaterialAmbient( albedo );
    }
    else
    {
        illuminated = albedo * throughput;
    }

    if( any( isnan( illuminated ) ) || any( isinf( illuminated ) ) )
    {
        illuminated = vec3( 0.0 );
    }

    imageStore( framebufHistogramInput, pix, vec4( max( 0.0, getLuminance( illuminated ) ) ) );

    if( classicShading( pix ) )
    {
        illuminated = albedo * throughput;
    }

    imageStore( framebufPreFinal, pix, vec4( max( vec3( 0.0 ), illuminated ), 0 ) );
}
#endif // HYBRID_BLUR_HORIZONTAL

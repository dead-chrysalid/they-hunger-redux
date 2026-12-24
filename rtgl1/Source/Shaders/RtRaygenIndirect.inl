// Copyright (c) 2021-2022 Sultim Tsyrendashiev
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

layout (constant_id = 0) const uint maxAlbedoLayerCount = 0;
layout (constant_id = 1) const uint lightmapLayerIndex = 3;
#define MATERIAL_MAX_ALBEDO_LAYERS maxAlbedoLayerCount
#define MATERIAL_LIGHTMAP_LAYER_INDEX lightmapLayerIndex

#define FORCE_EVALBRDF_GGX_LOOSE

#define DESC_SET_TLAS 0
#define DESC_SET_FRAMEBUFFERS 1
#define DESC_SET_GLOBAL_UNIFORM 2
#define DESC_SET_VERTEX_DATA 3
#define DESC_SET_TEXTURES 4
#define DESC_SET_RANDOM 5
#define DESC_SET_LIGHT_SOURCES 6
#define DESC_SET_CUBEMAPS 7
#define DESC_SET_RENDER_CUBEMAP 8
#define DESC_SET_RESTIR_INDIRECT 10
#if defined( RT_RAYGEN_LIGHTMAP_BAKE )
    #define DESC_SET_LIGHTMAP 12
#endif
#define LIGHT_SAMPLE_METHOD (LIGHT_SAMPLE_METHOD_INDIR)
#include "RaygenCommon.h"
#include "ReservoirIndirect.h"
#if defined( RT_RAYGEN_INDIRECT_INIT )
    #define SHARC_QUERY 1
#elif defined( RT_RAYGEN_SHARC_UPDATE )
    #define SHARC_UPDATE 1
#endif
#include "Sharc.h"



// v -- direction to viewer
// n -- surface normal
vec3 getSpecularBounce(const uint seed, uint bounceIndex,
                       const vec3 n, const float roughness, const vec3 surfSpecularColor,
                       const vec3 v, 
                       out float oneOverSourcePdf)
{
    const vec2 u = rndBlueNoise8( seed, RANDOM_SALT_SPEC_BOUNCE( bounceIndex ) ).xy;
    return sampleSmithGGX( n, v, roughness, u[ 0 ], u[ 1 ], oneOverSourcePdf );
}

// n -- surface normal
vec3 getDiffuseBounce(const uint seed, uint bounceIndex, const vec3 n, out float oneOverSourcePdf)
{
    const vec2 u = rndBlueNoise8( seed, RANDOM_SALT_DIFF_BOUNCE( bounceIndex ) ).xy;
    return sampleLambertian( n, u[ 0 ], u[ 1 ], oneOverSourcePdf );
}


#define FIRST_BOUNCE_MIP_BIAS 0
#define SECOND_BOUNCE_MIP_BIAS 32

Surface traceBounce(const vec3 originPosition, float originRoughness, uint originInstCustomIndex,
                    const vec3 bounceDir, float bounceMipBias, out vec3 out_emission)
{
    const ShPayload p = traceIndirectRay(originInstCustomIndex, originPosition, bounceDir); 

    if (!doesPayloadContainHitInfo(p))
    {
        Surface s;
        s.isSky = true;
        return s;
    }

    return hitInfoToSurface_Indirect(
        getHitInfoBounce(p, originPosition, originRoughness, bounceMipBias, out_emission), 
        bounceDir);
}

vec3 processSecondDiffuseBounce(const uint seed, const Surface surf, const vec3 bounceDir, float oneOverPdf)
{
    vec3 emis;
    const Surface hitSurf = traceBounce(surf.position + surf.normal * 0.01,
                                        surf.roughness,
                                        surf.instCustomIndex,
                                        bounceDir,
                                        SECOND_BOUNCE_MIP_BIAS,
                                        emis);
    emis *= globalUniform.emissionMapBoost;

    if (hitSurf.isSky)
    {
        return getSky(bounceDir) * oneOverPdf;
    }

#if RG_SHARC && SHARC_QUERY
    if( globalUniform.sharcEnabled != 0 )
    {
        // cached multi-bounce radiance leaving the hit point; usable only if the
        // path segment is longer than a voxel, otherwise the cache leaks / self-lights
        SharcParameters sharc = rgSharcParameters();
        if( length( hitSurf.position - surf.position ) > rgSharcVoxelSize( sharc, hitSurf.position ) )
        {
            vec3 cached;
            // same orientation as the update pass: interpolated normals may face away from the ray
            const vec3 n = dot( hitSurf.normal, bounceDir ) > 0 ? -hitSurf.normal : hitSurf.normal;
            if( SharcGetCachedRadiance( sharc, rgSharcHitData( hitSurf.position, n ), cached, false ) )
            {
                // cosine-weighted sampling: Lambert BRDF * cos / pdf == 1 (albedo is applied by the caller)
                return cached;
            }
        }
    }
#endif

    // calculate direct illumination in a hit position
    const vec3 diffuse = processDirectIllumination(seed, hitSurf, 2);

    return (emis + diffuse) * hitSurf.albedo * oneOverPdf;
}

SampleIndirect processIndirect( const uint seed, const Surface surf, out float oneOverSourcePdf )
{
    vec3 bounceDir;

#if 1
    bounceDir = getSpecularBounce( seed,
                                   1,
                                   surf.normal,
                                   surf.roughness,
                                   surf.specularColor,
                                   surf.toViewerDir,
                                   oneOverSourcePdf );
#else
    bounceDir = getDiffuseBounce( seed, 1, surf.normal, oneOverSourcePdf );
#endif

    vec3 emis;
    const Surface hitSurf = traceBounce(surf.position + surf.normal * 0.01, 
                                        surf.roughness, 
                                        surf.instCustomIndex, 
                                        bounceDir, 
                                        FIRST_BOUNCE_MIP_BIAS,
                                        emis);
    emis *= globalUniform.emissionMapBoost;

    if (hitSurf.isSky)
    {
        SampleIndirect s;
        s.position  = surf.position + bounceDir * MAX_RAY_LENGTH;
        s.normal    = -bounceDir;
        s.radiance  = getSky(bounceDir);
        
        return s;
    }
    
    // calculate direct diffuse illumination in a hit position
    vec3 diffuse = processDirectIllumination(seed, hitSurf, 1);

    // TODO: investigate why uncommenting this makes diffuse very red
    // if( globalUniform.indirSecondBounce != 0 )
    {
        float oneOverPdf_Second;
        const vec3 bounceDir_Second = getDiffuseBounce(seed, 2, hitSurf.normal, oneOverPdf_Second);

        diffuse += processSecondDiffuseBounce(seed, 
                                              hitSurf,
                                              bounceDir_Second,
                                              oneOverPdf_Second);
    }

    SampleIndirect s;
    s.position  = hitSurf.position;
    s.normal    = hitSurf.normal;
    s.radiance  = (emis + diffuse) * hitSurf.albedo;

    return s;
}

void shade(const Surface surf, const SampleIndirect indir, float oneOverPdf,
           out vec3 diffuse, out vec3 specular)
{
    vec3 l = safeNormalize(indir.position - surf.position);
    float nl = dot(surf.normal, l);

    if (nl <= 0)
    {
        diffuse = specular = vec3(0);
        return;
    }

    diffuse  = nl * indir.radiance * evalBRDFLambertian(1.0);
    specular = nl * indir.radiance * evalBRDFSmithGGX(surf.normal, surf.toViewerDir, l, surf.roughness, surf.specularColor);

    diffuse  *= oneOverPdf;
    specular *= oneOverPdf;
}

float targetPdfForIndirectSample(const SampleIndirect s)
{
    return getLuminance(s.radiance);
}

float getDiffuseWeight( float roughness );

// Target function at a specific surface: on glossy surfaces it includes the specular lobe
// for the current view, so samples outside the reflection lobe (e.g. reused from previous
// frames with a different view) lose their weight instead of dragging the reflection along.
// Rough surfaces keep the plain radiance target.
float targetPdfForIndirectSample( const SampleIndirect s, const Surface surf )
{
    const float w = getDiffuseWeight( surf.roughness );
    if( w >= 1.0 )
    {
        return getLuminance( s.radiance );
    }

    const vec3  l  = safeNormalize( s.position - surf.position );
    const float nl = dot( surf.normal, l );
    if( nl <= 0 )
    {
        return 0.0;
    }

    const float lobe = nl * getLuminance( evalBRDFSmithGGX( surf.normal, surf.toViewerDir, l, surf.roughness, vec3( 1.0 ) ) );
    return getLuminance( s.radiance ) * mix( lobe, 1.0, w );
}

bool testSurfaceForReuseIndirect(
    const ivec3 curChRenderArea, const ivec2 otherPix,
    float curDepth, float otherDepth,
    const vec3 curNormal, const vec3 otherNormal)
{
    const float DepthThreshold = 0.05;
    const float NormalThreshold = 0.0;

    return 
        testPixInRenderArea(otherPix, curChRenderArea) &&
        (abs(curDepth - otherDepth) / abs(curDepth) < DepthThreshold) &&
        (dot(curNormal, otherNormal) > NormalThreshold);
}

float getDiffuseWeight( float roughness )
{
    return smoothstep( MIN_GGX_ROUGHNESS,
                       FAKE_ROUGH_SPECULAR_THRESHOLD + FAKE_ROUGH_SPECULAR_LENGTH,
                       roughness );
}



#define TEMPORAL_SAMPLES_INDIR    1
#define TEMPORAL_RADIUS_INDIR_MAX 2.0

#define SPATIAL_SAMPLES_INDIR 6
#define SPATIAL_RADIUS_INDIR  mix( 8.0, 32.0, clamp( globalUniform.renderHeight / 1080.0, 0.0, 1.0 ) ) 

#define DEBUG_TRACE_BIAS_CORRECT_RAY 0



#ifdef RT_RAYGEN_INDIRECT_INIT
void main()
{
    const ivec2 pix = ivec2(gl_LaunchIDEXT.xy);
    const uint seed = getRandomSeed(pix, globalUniform.frameId);
    uint salt = RANDOM_SALT_RESAMPLE_INDIRECT_BASE;

    Surface surf = fetchGbufferSurface(pix);
    surf.position += surf.toViewerDir * RAY_ORIGIN_LEAK_BIAS;

    if (surf.isSky)
    {
        restirIndirect_StoreInitialSample( pix, emptySampleIndirect(), 0.0 );
        return;
    }

    float          oneOverSourcePdf;
    SampleIndirect initial = processIndirect( seed, surf, oneOverSourcePdf );

    restirIndirect_StoreInitialSample( pix, initial, oneOverSourcePdf );
}
#endif // RT_RAYGEN_INDIRECT_INIT



#ifdef RT_RAYGEN_INDIRECT_FINAL
// a single-sample reservoir: any target is valid for the neighbours,
// as reusing it renormalizes the weight with the target at the current surface
ReservoirIndirect loadInitialSampleAsReservoir( const ivec2 pix )
{
    float          oneOverSourcePdf;
    SampleIndirect s         = restirIndirect_LoadInitialSample( pix, oneOverSourcePdf );
    float          targetPdf = targetPdfForIndirectSample( s );

    ReservoirIndirect r = emptyReservoirIndirect();
    updateReservoirIndirect( r, s, targetPdf, oneOverSourcePdf, 0.5 );
    return r;
}

ReservoirIndirect loadInitialSampleAsReservoir( const ivec2 pix, const Surface surf )
{
    float          oneOverSourcePdf;
    SampleIndirect s         = restirIndirect_LoadInitialSample( pix, oneOverSourcePdf );
    float          targetPdf = targetPdfForIndirectSample( s, surf );

    ReservoirIndirect r = emptyReservoirIndirect();
    updateReservoirIndirect( r, s, targetPdf, oneOverSourcePdf, 0.5 );
    return r;
}

void main()
{
    const ivec2 pix  = ivec2( gl_LaunchIDEXT.xy );
    const uint  seed = getRandomSeed( pix, globalUniform.frameId );
    uint        salt = RANDOM_SALT_RESAMPLE_INDIRECT_BASE;

    Surface surf = fetchGbufferSurface( pix );
    surf.position += surf.toViewerDir * RAY_ORIGIN_LEAK_BIAS;

    if( surf.isSky )
    {
        return;
    }


    ReservoirIndirect combined = loadInitialSampleAsReservoir( pix, surf );


    // assuming that pix is checkerboarded
    const ivec3 chRenderArea = getCheckerboardedRenderArea( pix );
    const float motionZ           = texelFetch( framebufMotion_Sampler, pix, 0 ).z;
    const float depthCur          = texelFetch( framebufDepthWorld_Sampler, pix, 0 ).r;
    const vec2  posPrev           = getPrevScreenPos( framebufMotion_Sampler, pix );

    int spatialSamplesCount = int( SPATIAL_SAMPLES_INDIR * getDiffuseWeight( surf.roughness ) );


    for( int pixIndex = 0; pixIndex < TEMPORAL_SAMPLES_INDIR; pixIndex++ )
    {
        // TODO: need low discrepancy noise
        ivec2 pp;
        {
            vec2 rndOffset = rnd8_4( seed, salt++ ).xy * 2.0 - 1.0;
            rndOffset *= square( getDiffuseWeight( surf.roughness ) );

            pp = ivec2( floor( posPrev + rndOffset * TEMPORAL_RADIUS_INDIR_MAX ) );
        }

        {
            if( isSkyPix( pp ) )
            {
                continue;
            }
        }
        {
            const float depthPrev  = texelFetch( framebufDepthWorld_Prev_Sampler, pp, 0 ).r;
            const vec3  normalPrev = texelFetchNormal_Prev( pp );

            if( !testSurfaceForReuseIndirect(
                    chRenderArea, pp, depthCur, depthPrev - motionZ, surf.normal, normalPrev ) )
            {
                continue;
            }
        }
        {
            const float antilagAlpha_Indir = texelFetch(
                framebufDISGradientHistory_Sampler, pp / COMPUTE_ASVGF_STRATA_SIZE, 0 )[ 1 ];

            // if there's too much difference, don't use a temporal sample
            if( antilagAlpha_Indir > 0.25 )
            {
                spatialSamplesCount++;
                continue;
            }
        }

        ReservoirIndirect temporal = restirIndirect_LoadReservoir_Prev( pp );
        // renormalize to prevent precision problems; glossy surfaces keep a shorter
        // history, as their reflection changes with the view
        normalizeReservoirIndirect( temporal, uint( mix( 4.0, 20.0, getDiffuseWeight( surf.roughness ) ) ) );

        // re-evaluate the sample for the current surface and view (same surface point,
        // so the jacobian is ~1)
        float rnd = rnd16( seed, salt++ );
        updateCombinedReservoirIndirect_newSurf(
            combined, temporal, targetPdfForIndirectSample( temporal.selected, surf ), rnd );
    }



    {
        uint nobiasM = combined.M; 

        for( int pixIndex = 0; pixIndex < spatialSamplesCount; pixIndex++ )
        {
            // TODO: need low discrepancy noise
            ivec2 pp;
            {
                vec2 rndOffset = rnd8_4( seed, salt++ ).xy * 2.0 - 1.0;
                pp = pix + ivec2( rndOffset * SPATIAL_RADIUS_INDIR );
            }

            {
                if( isSkyPix( pp ) )
                {
                    continue;
                }

                const float depthOther  = texelFetch( framebufDepthWorld_Sampler, pp, 0 ).r;
                const vec3  normalOther = texelFetchNormal( pp );

                if( !testSurfaceForReuseIndirect(
                        chRenderArea, pp, depthCur, depthOther, surf.normal, normalOther ) )
                {
                    continue;
                }
            }

            ReservoirIndirect reservoir_q = loadInitialSampleAsReservoir( pp );

            float oneOverJacobian;
            {
                const vec3 x1_r = surf.position;
                const vec3 x1_q = texelFetch( framebufSurfacePosition_Sampler, pp, 0 ).xyz;

                const vec3 x2_q = reservoir_q.selected.position;
                const vec3 n2_q = reservoir_q.selected.normal;

                const DirectionAndLength phi_r = calcDirectionAndLengthSafe( x2_q, x1_r );
                const DirectionAndLength phi_q = calcDirectionAndLengthSafe( x2_q, x1_q );

                oneOverJacobian =
                    safePositiveRcp( getGeometryFactorClamped( n2_q, phi_r.dir, phi_r.len ) ) *
                    getGeometryFactorClamped( n2_q, phi_q.dir, phi_q.len );

    #if SHIPPING_HACK
                oneOverJacobian = clamp( oneOverJacobian, 0.0, 1.0 );
    #endif
            }

            float targetPdf_curSurf = 0.0;

#if DEBUG_TRACE_BIAS_CORRECT_RAY
            if( !traceShadowRay(
                    surf.instCustomIndex, surf.position, reservoir_q.selected.position, false ) )
#endif
            {
                targetPdf_curSurf =
                    targetPdfForIndirectSample( reservoir_q.selected, surf ) * oneOverJacobian;
            }

            float rnd = rnd16( seed, salt++ );
            updateCombinedReservoirIndirect_newSurf(
                combined, reservoir_q, targetPdf_curSurf, rnd );

            if( targetPdf_curSurf > 0.0 )
            {
                nobiasM += reservoir_q.M;
            }
        }

        combined.M = nobiasM;
    }

    restirIndirect_StoreReservoir( pix, combined );



    vec3 diffuse, specular;
    shade( surf, combined.selected, calcSelectedSampleWeightIndirect( combined ), diffuse, specular );

    // stylized contact occlusion: a short cosine-distributed visibility ray darkens
    // direct and indirect diffuse; noisy per frame, denoised together with them
    if( globalUniform.aoStrength > 0.0 )
    {
        // two rays, their occlusion multiplies: an open 90 degree corner darkens by ~75% at full strength
        float      occl  = 1.0;
        const vec3 start = surf.position + surf.normal * 0.02;
        for( uint r = 0; r < 2; r++ )
        {
            float      aoPdf;
            const vec2 u   = rnd16_2( getRandomSeed( pix, globalUniform.frameId ), RANDOM_SALT_RESAMPLE_INDIRECT_BASE + 97 + r * 2 );
            const vec3 dir = sampleLambertian( surf.normal, u.x, u.y, aoPdf );
            if( traceShadowRay( surf.instCustomIndex, start, start + dir * globalUniform.aoRadius, true ) )
            {
                occl *= 1.0 - globalUniform.aoStrength;
            }
        }
        if( occl < 1.0 )
        {
            diffuse *= occl;
            imageStoreUnfilteredDirect( pix, texelFetchUnfilteredDirect( pix ) * occl );
        }
    }

    const vec3 surfToHitPoint = combined.selected.position - surf.position;

    {
        const vec3 direct = texelFetchUnfilteredSpecular( pix );
        // save indirect hit distance, if brighter than the direct light
        if( getLuminance( direct ) < getLuminance( specular ) )
        {
            imageStore(
                framebufViewDirection, pix, vec4( -surf.toViewerDir, length( surfToHitPoint ) ) );
        }


        // demodulate for denoising
        imageStoreUnfilteredSpecular( pix,
                                      direct + demodulateSpecular( specular, surf.specularColor ) );
    }

    {
        imageStoreUnfilteredIndir( pix, diffuse );
        // for NRD: distance to the secondary hit (0 if no sample contributes)
        imageStore( framebufIndirHitDist,
                    pix,
                    vec4( getLuminance( diffuse ) > 0.0 ? length( surfToHitPoint ) : 0.0 ) );
    }
}
#endif // RT_RAYGEN_INDIRECT_FINAL


#ifdef RT_RAYGEN_SHARC_UPDATE
#define SHARC_UPDATE_BOUNCES 4

// Sparse path tracing that fills the radiance cache: one random pixel per
// SHARC_UPDATE_TILE_SIZE^2 tile, diffuse paths starting at the primary surface.
void main()
{
#if RG_SHARC
    const ivec2 tile = ivec2( gl_LaunchIDEXT.xy );
    const vec2  tileRnd = rnd16_2( getRandomSeed( tile, globalUniform.frameId ), 0 );
    const ivec2 pix = tile * SHARC_UPDATE_TILE_SIZE +
                      min( ivec2( tileRnd * SHARC_UPDATE_TILE_SIZE ), ivec2( SHARC_UPDATE_TILE_SIZE - 1 ) );

    if( pix.x >= int( globalUniform.renderWidth ) || pix.y >= int( globalUniform.renderHeight ) )
    {
        return;
    }

    Surface surf = fetchGbufferSurface( pix );
    if( surf.isSky )
    {
        return;
    }
    surf.position += surf.toViewerDir * RAY_ORIGIN_LEAK_BIAS;

    SharcParameters sharc = rgSharcParameters();
    SharcState            state;
    SharcInit( state );

    for( int bounce = 0; bounce < SHARC_UPDATE_BOUNCES; bounce++ )
    {
        const uint seed = getRandomSeed( pix, globalUniform.frameId * SHARC_UPDATE_BOUNCES + bounce + 7919 );

        float     oneOverPdf;
        const vec2 u   = rnd16_2( seed, 1 );
        const vec3 dir = sampleLambertian( surf.normal, u.x, u.y, oneOverPdf );

        // cosine-weighted: Lambert BRDF * cos / pdf == albedo
        SharcSetThroughput( state, surf.albedo );

        vec3    emis;
        Surface hitSurf = traceBounce( surf.position + surf.normal * 0.01,
                                             surf.roughness,
                                             surf.instCustomIndex,
                                             dir,
                                             SECOND_BOUNCE_MIP_BIAS,
                                             emis );
        if( hitSurf.isSky )
        {
            SharcUpdateMiss( sharc, state, getSky( dir ) );
            break;
        }
        emis *= globalUniform.emissionMapBoost;

        // interpolated normals are not flipped towards the ray origin: with a back-facing
        // normal the next bounce would start inside the geometry
        if( dot( hitSurf.normal, dir ) > 0 )
        {
            hitSurf.normal = -hitSurf.normal;
        }

        // bounce index 1: shadowed light sampling, the cache must not leak light
        const vec3 direct   = processDirectIllumination( seed, hitSurf, 1 );
        const vec3 radiance = ( emis + direct ) * hitSurf.albedo;

        if( !SharcUpdateHit( sharc, state, rgSharcHitData( hitSurf.position, hitSurf.normal ), radiance, rnd16( seed, 2 ) ) )
        {
            break;
        }

        surf = hitSurf;
    }
#endif
}
#endif // RT_RAYGEN_SHARC_UPDATE



#ifdef RT_RAYGEN_LIGHTMAP_BAKE
// Baked indirect light for the hybrid renderer: one cosine-distributed path per lightmap
// texel per frame, accumulated over frames. Only light that bounced at least once is kept:
// the light sources' direct contribution (and the emission of the first hit, which the
// light sources already cover) stays real-time.
#define LIGHTMAP_BAKE_BOUNCES 3
// texel positions lie on the surface: start the paths slightly above it
#define LIGHTMAP_BAKE_ORIGIN_BIAS 0.25
// a texel is inside geometry if more of its paths than this start on a back face
#define LIGHTMAP_INVALID_BACKFACE_SHARE 0.05

vec3 lightmapDecodeNormal( uint packed )
{
    const vec2 f = vec2( float( ( packed & 0xFFFFu ) - 1u ), float( ( packed >> 16 ) - 1u ) ) / 65534.0 * 2.0 - 1.0;
    vec3       n = vec3( f.x, f.y, 1.0 - abs( f.x ) - abs( f.y ) );
    if( n.z < 0.0 )
    {
        n.xy = ( 1.0 - abs( n.yx ) ) * vec2( n.x >= 0.0 ? 1.0 : -1.0, n.y >= 0.0 ? 1.0 : -1.0 );
    }
    return normalize( n );
}

// One path from 'origin' around 'normal'; 'backface' is set if the first hit is the back
// of a surface (the origin is inside geometry: the path brings no light).
vec3 lightmapBakePath( const ivec2 t, vec3 origin, vec3 normal, out bool backface )
{
    backface = false;

    vec3 radiance   = vec3( 0.0 );
    vec3 throughput = vec3( 1.0 );

    for( int bounce = 0; bounce < LIGHTMAP_BAKE_BOUNCES; bounce++ )
    {
        const uint seed =
            getRandomSeed( t, globalUniform.lightmapBakeSample * LIGHTMAP_BAKE_BOUNCES + bounce + 4049 );

        float      oneOverPdf;
        const vec2 u   = rnd16_2( seed, 1 );
        const vec3 dir = sampleLambertian( normal, u.x, u.y, oneOverPdf );

        vec3    emis;
        Surface hit = traceBounce( origin, 1.0, 0, dir, SECOND_BOUNCE_MIP_BIAS, emis );
        if( hit.isSky )
        {
            // the sky seen directly is ambient light the real-time pass doesn't have
            radiance += throughput * getSky( dir );
            break;
        }

        if( dot( hit.normal, dir ) > 0 )
        {
            if( bounce == 0 )
            {
                backface = true;
                break;
            }
            hit.normal = -hit.normal;
        }

        // the first hit's emission is the light sources' job, unless the map bakes emitters too
        radiance += throughput * emis * globalUniform.emissionMapBoost *
                    ( bounce > 0 ? 1.0 : globalUniform.lightmapBakeEmission );

        // cosine-weighted sampling: Lambert BRDF * cos / pdf == albedo
        const vec3 direct = processDirectIllumination( seed, hit, 1 );
        radiance += throughput * hit.albedo * direct;

        throughput *= hit.albedo;

        // russian roulette after the first bounce
        if( bounce > 0 )
        {
            const float p = clamp( max( throughput.r, max( throughput.g, throughput.b ) ), 0.05, 1.0 );
            if( rnd16( seed, 3 ) > p )
            {
                break;
            }
            throughput /= p;
        }

        normal = hit.normal;
        origin = hit.position + hit.normal * 0.01;
    }

    if( any( isnan( radiance ) ) || any( isinf( radiance ) ) )
    {
        radiance = vec3( 0.0 );
    }
    return radiance;
}

// Is this place in the weather zone whose light is baked now? As WeatherZones::At
bool lightmapZoneTurn( const vec3 p )
{
    if( globalUniform.weatherZoneBoxCount == 0 )
    {
        return globalUniform.weatherZoneBake == 0;
    }
    float zone = 0, layer = -1, nearest = 1e30;
    for( uint i = 0; i < globalUniform.weatherZoneBoxCount; i++ )
    {
        const vec4  lo = globalUniform.weatherZoneBoxes[ i * 2 ], hi = globalUniform.weatherZoneBoxes[ i * 2 + 1 ];
        const vec3  o  = max( lo.xyz - p, p - hi.xyz );
        const float m  = max( o.x, max( o.y, o.z ) );
        const float d  = m > 0 ? length( max( o, vec3( 0 ) ) ) : m;
        if( ( hi.w == 0 || d <= 0 ) && ( hi.w > layer || ( hi.w == layer && d < nearest ) ) )
        {
            zone    = lo.w;
            layer   = hi.w;
            nearest = d;
        }
    }
    return uint( zone ) == globalUniform.weatherZoneBake;
}

// Rows from 'lightmapProbeLaunchRow' on: one probe face per launch index.
void bakeProbeFace( const ivec2 t )
{
    const uint id    = uint( t.y - int( globalUniform.lightmapProbeLaunchRow ) ) * globalUniform.lightmapWidth + uint( t.x );
    const uint probe = id / 6;
    const uint face  = id % 6;
    if( probe >= globalUniform.lightmapProbeCount )
    {
        return;
    }

    const uint  dx = globalUniform.lightmapProbeDimX;
    const uint  dy = globalUniform.lightmapProbeDimY;
    const uvec3 c  = uvec3( probe % dx, ( probe / dx ) % dy, probe / ( dx * dy ) );

    vec3 normal = vec3( 0.0 );
    normal[ face / 2 ] = ( face % 2 == 0 ) ? 1.0 : -1.0;

    if( !lightmapZoneTurn( lightmapProbePosition( c ) ) )
    {
        return;
    }

    bool       backface;
    const vec3 radiance = lightmapBakePath( t, lightmapProbePosition( c ), normal, backface );

    const uint n   = globalUniform.lightmapBakeSample;
    vec4       sum = vec4( radiance, backface ? 1.0 : 0.0 );
    if( n > 0 )
    {
        sum += g_lightmapProbesAccum[ id ];
    }
    g_lightmapProbesAccum[ id ] = sum;
    g_lightmapProbes[ id ]      = sum / float( n + 1 );
}

void main()
{
    const ivec2 t = ivec2( gl_LaunchIDEXT.xy );
    if( t.x >= int( globalUniform.lightmapWidth ) )
    {
        return;
    }
    if( t.y >= int( globalUniform.lightmapProbeLaunchRow ) )
    {
        bakeProbeFace( t );
        return;
    }
    if( t.y >= int( globalUniform.lightmapHeight ) )
    {
        return;
    }

    const uvec4 texel = g_lightmapTexels[ uint( t.y ) * globalUniform.lightmapWidth + uint( t.x ) ];
    if( texel.w == 0 )
    {
        return;
    }

    const vec3 normal = lightmapDecodeNormal( texel.w );
    const vec3 origin = uintBitsToFloat( texel.xyz ) + normal * LIGHTMAP_BAKE_ORIGIN_BIAS;
    if( !lightmapZoneTurn( origin ) )
    {
        return;
    }

    bool       backface;
    const vec3 radiance = lightmapBakePath( t, origin, normal, backface );

    // alpha counts the paths that started on the back of a surface: a texel whose position
    // lies inside a wall (past the edge of its polygon) sees back faces, and through the void
    // outside the map, sky. Such a texel is marked invalid (atlas alpha 0); the denoise pass
    // fills it from its valid neighbours instead of spreading the leaked sky light.
    const uint n   = globalUniform.lightmapBakeSample;
    vec4       sum = vec4( radiance, backface ? 1.0 : 0.0 );
    if( n > 0 )
    {
        sum += imageLoad( g_lightmapAccum, t );
    }
    imageStore( g_lightmapAccum, t, sum );
    const bool valid = sum.a <= LIGHTMAP_INVALID_BACKFACE_SHARE * float( n + 1 );
    imageStore( g_lightmapAtlas, t, vec4( sum.rgb / float( n + 1 ), valid ? 1.0 : 0.0 ) );
}
#endif // RT_RAYGEN_LIGHTMAP_BAKE

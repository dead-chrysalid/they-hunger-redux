// Copyright (c) 2021 Sultim Tsyrendashiev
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

#ifndef RAYGEN_COMMON_H_
#define RAYGEN_COMMON_H_

#extension GL_EXT_ray_tracing : require
#extension GL_EXT_control_flow_attributes : require



#include "ShaderCommonGLSLFunc.h"



#if !defined(DESC_SET_TLAS) || \
    !defined(DESC_SET_GLOBAL_UNIFORM) || \
    !defined(DESC_SET_VERTEX_DATA) || \
    !defined(DESC_SET_TEXTURES) || \
    !defined(DESC_SET_RANDOM) || \
    !defined(DESC_SET_LIGHT_SOURCES)
        #error Descriptor set indices must be set!
#endif

#define LIGHT_SAMPLE_METHOD_NONE 0
#define LIGHT_SAMPLE_METHOD_DIRECT 1
#define LIGHT_SAMPLE_METHOD_INDIR 2
#define LIGHT_SAMPLE_METHOD_GRADIENTS 3
#define LIGHT_SAMPLE_METHOD_INITIAL 4
#define LIGHT_SAMPLE_METHOD_VOLUME 5
#if !defined(LIGHT_SAMPLE_METHOD)
    #error Light sampling method must be defined
#endif



#include "Surface.inl"
#include "Light.h"
#include "LightGrid.h"
#include "Media.h"
#include "RayCone.h"

#define GET_TARGET_PDF targetPdfForLightSample
#include "Reservoir.h"

#define HITINFO_INL_PRIM
    #include "HitInfo.inl"
#undef HITINFO_INL_PRIM

#define HITINFO_INL_RFL
    #include "HitInfo.inl"
#undef HITINFO_INL_RFL

#define HITINFO_INL_INDIR
    #include "HitInfo.inl"
#undef HITINFO_INL_INDIR



layout(set = DESC_SET_TLAS, binding = BINDING_ACCELERATION_STRUCTURE_MAIN)   uniform accelerationStructureEXT topLevelAS;

#ifdef DESC_SET_CUBEMAPS
layout(set = DESC_SET_CUBEMAPS, binding = BINDING_CUBEMAPS) uniform samplerCube globalCubemaps[];
#endif

#ifdef DESC_SET_RENDER_CUBEMAP
layout(set = DESC_SET_RENDER_CUBEMAP, binding = BINDING_RENDER_CUBEMAP) uniform samplerCube renderCubemap;
#endif

#ifdef DESC_SET_PORTALS
layout(set = DESC_SET_PORTALS, binding = BINDING_PORTAL_INSTANCES) uniform readonly PortalInstances_BT
{
    ShPortalInstance g_portals[PORTAL_MAX_COUNT];
};
#endif


layout(location = PAYLOAD_INDEX_DEFAULT) rayPayloadEXT ShPayload g_payload;

#if LIGHT_SAMPLE_METHOD != LIGHT_SAMPLE_METHOD_NONE
layout(location = PAYLOAD_INDEX_SHADOW) rayPayloadEXT ShPayloadShadow g_payloadShadow;
#endif



uint getPrimaryVisibilityCullMask()
{
    return globalUniform.rayCullMaskWorld | INSTANCE_MASK_REFRACT | INSTANCE_MASK_FIRST_PERSON | INSTANCE_MASK_GRASS;
}

uint getReflectionRefractionCullMask(uint surfInstCustomIndex, uint geometryInstanceFlags, bool isRefraction)
{
    uint world = globalUniform.rayCullMaskWorld | INSTANCE_MASK_REFRACT | INSTANCE_MASK_GRASS;

    if( ( geometryInstanceFlags & GEOM_INST_FLAG_IGNORE_REFRACT_AFTER ) != 0 )
    {
        // ignore refract geometry if requested
        world = world & ( ~INSTANCE_MASK_REFRACT );

        // if it's also a first-person geometry, then ignore everything first-person
        if ((surfInstCustomIndex & INSTANCE_CUSTOM_INDEX_FLAG_FIRST_PERSON) != 0)
        {
            return world;
        }
    }

    if ((surfInstCustomIndex & INSTANCE_CUSTOM_INDEX_FLAG_FIRST_PERSON) != 0)
    {
        // ignore first-person viewer -- on first-person
        return world | INSTANCE_MASK_FIRST_PERSON;
    }
    
    return isRefraction ? 
        // no first-person viewer in refractions
        world | INSTANCE_MASK_FIRST_PERSON :
        // no first-person in reflections
        world | INSTANCE_MASK_FIRST_PERSON_VIEWER;
}

uint getShadowCullMask(uint surfInstCustomIndex)
{
    // tree crowns cast shadows through their low-detail proxies, but not onto crowns
    const uint world = globalUniform.rayCullMaskWorld_Shadow |
                       ( ( surfInstCustomIndex & INSTANCE_CUSTOM_INDEX_FLAG_CANOPY ) != 0 ? 0 : INSTANCE_MASK_SHADOW_PROXY );

    if ((surfInstCustomIndex & INSTANCE_CUSTOM_INDEX_FLAG_FIRST_PERSON) != 0)
    {
        // no first-person viewer shadows -- on first-person
        return world | INSTANCE_MASK_FIRST_PERSON;
    }
    else if ((surfInstCustomIndex & INSTANCE_CUSTOM_INDEX_FLAG_FIRST_PERSON_VIEWER) != 0)
    {
        // no first-person shadows -- on first-person viewer
        return world | INSTANCE_MASK_FIRST_PERSON_VIEWER;
    }
    else
    {
        // no first-person shadows -- on world
        return world | INSTANCE_MASK_FIRST_PERSON_VIEWER;
    }
}

uint getIndirectIlluminationCullMask(uint surfInstCustomIndex)
{
    const uint world = globalUniform.rayCullMaskWorld | INSTANCE_MASK_SHADOW_PROXY;
    
    if ((surfInstCustomIndex & INSTANCE_CUSTOM_INDEX_FLAG_FIRST_PERSON) != 0)
    {
        // no first-person viewer indirect illumination -- on first-person
        return world | INSTANCE_MASK_FIRST_PERSON;
    }
    else if ((surfInstCustomIndex & INSTANCE_CUSTOM_INDEX_FLAG_FIRST_PERSON_VIEWER) != 0)
    {
        // no first-person indirect illumination -- on first-person viewer
        return world | INSTANCE_MASK_FIRST_PERSON_VIEWER;
    }
    else
    {
        // no first-person indirect illumination -- on first-person viewer
        return world | INSTANCE_MASK_FIRST_PERSON_VIEWER;
    }
}



uint getAdditionalRayFlags()
{
#if LIGHT_SAMPLE_METHOD == LIGHT_SAMPLE_METHOD_VOLUME
    return 0;
#else
    return globalUniform.rayCullBackFaces != 0 ? gl_RayFlagsCullFrontFacingTrianglesEXT : 0;
#endif
}



bool doesPayloadContainHitInfo(const ShPayload p)
{
    if (p.instIdAndIndex == UINT32_MAX || p.geomAndPrimIndex == UINT32_MAX)
    {
        return false;
    }

    int instanceId, instanceCustomIndex;
    unpackInstanceIdAndCustomIndex(p.instIdAndIndex, instanceId, instanceCustomIndex);

    if ((instanceCustomIndex & INSTANCE_CUSTOM_INDEX_FLAG_SKY) != 0)
    {
        return false;
    }

    return true;
}

void resetPayload()
{
    g_payload.baryCoords = vec2(0.0);
    g_payload.instIdAndIndex = UINT32_MAX;
    g_payload.geomAndPrimIndex = UINT32_MAX;
}

ShPayload tracePrimaryRay(vec3 origin, vec3 direction)
{
    resetPayload();

    uint cullMask = getPrimaryVisibilityCullMask();

    traceRayEXT(
        topLevelAS,
        getAdditionalRayFlags(), 
        cullMask, 
        0, 0,     // sbtRecordOffset, sbtRecordStride
        SBT_INDEX_MISS_DEFAULT, 
        origin, globalUniform.primaryRayMinDist, direction, globalUniform.rayLength, 
        PAYLOAD_INDEX_DEFAULT);

    return g_payload; 
}

ShPayload traceReflectionRefractionRay(vec3 origin, vec3 direction, uint surfInstCustomIndex, uint geometryInstanceFlags, bool isRefraction)
{
    resetPayload();

    uint cullMask = getReflectionRefractionCullMask(surfInstCustomIndex, geometryInstanceFlags, isRefraction);

    traceRayEXT(
        topLevelAS,
        getAdditionalRayFlags(), 
        cullMask, 
        0, 0,     // sbtRecordOffset, sbtRecordStride
        SBT_INDEX_MISS_DEFAULT, 
        origin, 0.001, direction, globalUniform.rayLength, 
        PAYLOAD_INDEX_DEFAULT);

    return g_payload; 
}

ShPayload traceIndirectRay(uint surfInstCustomIndex, vec3 surfPosition, vec3 bounceDirection)
{
    resetPayload();

    uint cullMask = getIndirectIlluminationCullMask(surfInstCustomIndex);

    traceRayEXT(
        topLevelAS,
        getAdditionalRayFlags(), 
        cullMask, 
        0, 0,     // sbtRecordOffset, sbtRecordStride
        SBT_INDEX_MISS_DEFAULT, 
        surfPosition, 0.001, bounceDirection, globalUniform.rayLength, 
        PAYLOAD_INDEX_DEFAULT); 

    return g_payload;
}



#ifdef DESC_SET_CUBEMAPS
vec3 adjustSaturation( vec3 c, float saturation )
{
    float grey = getLuminance( c );
    return mix( vec3( grey ), c, saturation );
}

vec3 adjustSky( vec3 skyRaw )
{
    return adjustSaturation( skyRaw, globalUniform.skyColorSaturation ) *
           globalUniform.skyColorMultiplier;
}

float skyFxHash( vec3 p );
float skyFxNoise( vec2 x );
float skyFxFbm( vec2 p );
bool  skyProcEnabled();
vec3  proceduralSky( vec3 dir, const bool withStars );

vec3 getSkyAlbedo( vec3 direction )
{
    if( skyProcEnabled() )
    {
        return proceduralSky( direction, true );
    }
    #ifdef DESC_SET_RENDER_CUBEMAP
    if( globalUniform.skyType == SKY_TYPE_RASTERIZED_GEOMETRY )
    {
        return texture( renderCubemap, direction ).rgb;
    }
    else
    #endif
        if( globalUniform.skyType == SKY_TYPE_CUBEMAP )
    {
        direction = mat3( globalUniform.skyCubemapRotationTransform ) * direction;

        return texture( globalCubemaps[ nonuniformEXT( globalUniform.skyCubemapIndex ) ],
                        direction )
            .rgb;
    }
    else
    {
        return globalUniform.skyColorDefault.xyz;
    }
}

// Stylized sky layers over the original sky: drifting clouds, twinkling stars, sun / moon halo.
float skyFxHash( vec3 p )
{
    p = fract( p * 0.1031 );
    p += dot( p, p.zyx + 31.32 );
    return fract( ( p.x + p.y ) * p.z );
}

float skyFxNoise( vec2 x )
{
    const vec2 i = floor( x );
    vec2       f = fract( x );
    f            = f * f * ( 3.0 - 2.0 * f );
    const float a = skyFxHash( vec3( i, 0.0 ) );
    const float b = skyFxHash( vec3( i + vec2( 1, 0 ), 0.0 ) );
    const float c = skyFxHash( vec3( i + vec2( 0, 1 ), 0.0 ) );
    const float d = skyFxHash( vec3( i + vec2( 1, 1 ), 0.0 ) );
    return mix( mix( a, b, f.x ), mix( c, d, f.x ), f.y );
}

float skyFxFbm( vec2 p )
{
    float v = 0.0, a = 0.5;
    for( int i = 0; i < 5; i++ )
    {
        v += a * skyFxNoise( p );
        p = p * 2.03 + vec2( 17.1, 9.3 );
        a *= 0.5;
    }
    return v;
}

// Procedural sky (rt/data/skies.json, picked by the map's sky name). skyProc[]:
//  0 zenith.rgb, enabled      1 horizon.rgb, glow strength    2 glow.rgb, glow width
//  3 body color.rgb, size deg 4 body default dir.xyz, intensity
//  5 moon2 dir.xyz, size deg  6 cloud color.rgb, coverage     7 cloud lit.rgb, cloud scale
//  8 silhouette.rgb, height   9 water tint.rgb, water         10 body is moon, cloud speed, stars, silhouette style
//  11 moon2 intensity, horizon sharpness, cloud lit power, cloud brightness
//  12 brightness, star density, star size, star twinkle
//  13 moon2 color.rgb, body halo
//  14 cloud softness, cloud opacity, cloud altitude, cloud wind (deg)
//  15 cloud stretch, water ripple, water reflect, forest density
//  16 fog at horizon, fog overhead, fog fade (used by CmPrepareFinal)
bool skyProcEnabled()
{
    return globalUniform.skyProc[ 0 ].w > 0.5;
}

// the light the sky is built around: the map's sun (or moon), else the preset's
vec3 skyProcToBody()
{
    if( globalUniform.shaftSunExists != 0 )
    {
        return -normalize( vec3( globalUniform.shaftSunDirX, globalUniform.shaftSunDirY, globalUniform.shaftSunDirZ ) );
    }
    return normalize( globalUniform.skyProc[ 4 ].xyz );
}

// The cloud layer's shape. cs: scale, altitude, wind (deg), stretch. x: how much cloud, y: how thick
vec2 skyProcClouds( const vec3 dir, const vec4 cs, const float speed, const float coverage, const float softness )
{
    const float hh    = max( dir.z, 0.0 );
    // stretched along the wind: streaks rather than blobs
    const float wa    = radians( cs.z );
    const vec2  wdir  = vec2( cos( wa ), sin( wa ) );
    const vec2  pl0   = vec2( dir.x, dir.y ) / ( hh + max( cs.y, 0.01 ) ) * cs.x;
    const vec2  plane = vec2( dot( pl0, wdir ) * 0.45, dot( pl0, vec2( -wdir.y, wdir.x ) ) * 0.45 * max( cs.w, 0.1 ) );
    const vec2  wind  = vec2( 1.0, 0.0 ) * speed * globalUniform.time;
    const float n     = skyFxFbm( plane * 1.3 + wind ) * 0.7 + skyFxFbm( plane * 3.7 - wind * 1.6 ) * 0.3;
    const float cover = 1.0 - coverage;
    return vec2( smoothstep( cover * 0.8, cover * 0.8 + max( softness, 0.01 ), n ), smoothstep( 0.45, 0.85, n ) );
}

float skyProcRidge( float az, float freq, float seed )
{
    // periodic around the horizon: sample a circle in noise space
    const vec2 p = vec2( cos( az ), sin( az ) ) * freq + seed;
    float      v = 0.0, a = 0.5;
    vec2       q = p;
    for( int i = 0; i < 5; i++ )
    {
        v += a * ( 1.0 - abs( skyFxNoise( q ) * 2.0 - 1.0 ) );
        q = q * 2.07 + vec2( 3.1, 7.7 );
        a *= 0.5;
    }
    return v;
}

// the horizon line's height (sine of elevation) in an azimuth
float skyProcSilhouette( const float az )
{
    const vec4 P8 = globalUniform.skyProc[ 8 ];
    if( P8.w <= 0.0 )
    {
        return -1.0;
    }
    // rolling base hills
    const float hills = clamp( ( skyProcRidge( az, 1.6, 1.0 ) - 0.45 ) / 0.35, 0.0, 1.0 );
    if( globalUniform.skyProc[ 10 ].w > 0.5 )
    {
        // a forest line: conifer tips of random heights on low hills
        const float k    = az / 6.2831853 * floor( max( globalUniform.skyProc[ 15 ].w, 16.0 ) );
        const float cell = floor( k );
        const float f    = fract( k );
        const float tall = 0.45 + 0.55 * skyFxHash( vec3( cell, 3.0, 7.0 ) );
        const float tip  = tall * ( 1.0 - abs( f * 2.0 - 1.0 ) * 0.8 );
        return P8.w * ( 0.25 + 0.35 * hills + 0.4 * tip );
    }
    // mountains: ridges with sharper detail on top
    const float detail = skyProcRidge( az, 9.0, 5.0 );
    return P8.w * ( 0.12 + 0.88 * pow( hills, 1.4 ) * ( 0.75 + 0.35 * detail ) );
}

// a disc on the sky: sun (soft, hot) or moon (craters, a little phase)
vec3 skyProcDisc( const vec3 dir, const vec3 toBody, const float sizeDeg, const vec3 color, const float intensity, const bool moon, const float halo )
{
    const float r    = radians( max( sizeDeg, 0.01 ) ) * 0.5;
    const float c    = dot( dir, toBody );
    const float ang  = acos( clamp( c, -1.0, 1.0 ) );
    vec3        outC = vec3( 0.0 );
    if( moon )
    {
        if( ang < r )
        {
            // local disc coordinates
            const vec3  t0  = normalize( cross( toBody, abs( toBody.z ) < 0.9 ? vec3( 0, 0, 1 ) : vec3( 1, 0, 0 ) ) );
            const vec3  t1  = cross( toBody, t0 );
            const vec2  uv  = vec2( dot( dir, t0 ), dot( dir, t1 ) ) / sin( r );
            const float rr  = dot( uv, uv );
            const float lim = sqrt( max( 1.0 - rr, 0.0 ) );
            const float mare = smoothstep( 0.45, 0.75, skyFxFbm( uv * 2.2 + 4.0 ) );
            const float crater = smoothstep( 0.62, 0.7, skyFxNoise( uv * 9.0 + 11.0 ) ) * 0.25;
            const float phase  = smoothstep( -0.35, 0.15, uv.x + 0.25 * ( 1.0 - lim ) );
            outC = color * intensity * ( 0.55 + 0.45 * lim ) * ( 1.0 - 0.35 * mare - crater ) * mix( 0.08, 1.0, phase );
        }
        // halo
        outC += color * intensity * 0.04 * halo * exp( -max( ang - r, 0.0 ) / ( r * 3.0 ) );
    }
    else
    {
        const float disc = 1.0 - smoothstep( r * 0.85, r, ang );
        outC = color * intensity * ( disc + 0.25 * halo * exp( -max( ang - r, 0.0 ) / ( r * 2.5 ) ) );
    }
    return outC;
}

vec3 proceduralSkyNoWater( vec3 dir, const bool withStars, const bool reflected )
{
    const vec4 P[ 23 ] = globalUniform.skyProc;
    const vec3 up      = vec3( 0, 0, 1 );
    const float h      = dir.z;
    const vec3 toBody  = skyProcToBody();
    const float az     = atan( dir.y, dir.x );

    // gradient
    const float t  = pow( clamp( h, 0.0, 1.0 ), max( P[ 11 ].y, 0.05 ) );
    vec3        sky = mix( P[ 1 ].rgb, P[ 0 ].rgb, t );

    // glow around the light, strongest at the horizon
    {
        const vec2  dh = normalize( dir.xy + 1e-5 );
        const vec2  bh = normalize( toBody.xy + 1e-5 );
        const float facing = max( dot( dh, bh ), 0.0 );
        const float near   = max( dot( dir, toBody ), 0.0 );
        const float band   = exp( -max( h, 0.0 ) / max( P[ 2 ].w, 0.01 ) );
        sky += P[ 2 ].rgb * P[ 1 ].w * ( band * pow( facing, 3.0 ) * 0.8 + pow( near, 24.0 ) * 0.35 );
    }

    // stars, under everything else
    float cloud = 0.0;
    float starMask = 1.0;

    // clouds: a flat layer; the color mixes the layer's own with the light's where it faces it
    if( P[ 6 ].w > 0.0 && h > -0.02 )
    {
        const float hh    = max( h, 0.0 );
        vec2 layer = skyProcClouds( dir, vec4( P[ 7 ].w, P[ 14 ].z, P[ 14 ].w, P[ 15 ].x ), P[ 10 ].y, P[ 6 ].w, P[ 14 ].x );
        if( P[ 21 ].y > 0.0 )
        {
            // the clouds of the weather that goes
            layer = mix( layer, skyProcClouds( dir, P[ 20 ], P[ 21 ].x, P[ 6 ].w, P[ 14 ].x ), P[ 21 ].y );
        }
        cloud = layer.x * smoothstep( -0.02, 0.12, h ) * clamp( P[ 14 ].y, 0.0, 1.0 );
        // thin cloud edges and the side toward the light catch it
        const float thick = layer.y;
        const float lit   = pow( max( dot( dir, toBody ), 0.0 ), max( P[ 11 ].z, 1.0 ) ) * 0.85 +
                          pow( max( dot( normalize( dir.xy + 1e-5 ), normalize( toBody.xy + 1e-5 ) ), 0.0 ), 4.0 ) *
                              exp( -hh / 0.15 ) * 0.6;
        const vec3 body = P[ 6 ].rgb * mix( 1.25, 0.6, thick );
        const vec3 rim  = P[ 7 ].rgb * lit * ( 1.0 - thick * 0.7 ) * 1.6;
        sky             = mix( sky, ( body + rim ) * P[ 11 ].w, cloud );
        starMask        = 1.0 - cloud;
    }

    if( withStars && P[ 10 ].z > 0.0 && h > 0.0 )
    {
        const float thr  = 1.0 - clamp( 0.018 * P[ 12 ].y, 0.0001, 0.5 );
        const vec3  cell = floor( dir * 300.0 );
        const float r    = skyFxHash( cell );
        if( r > thr )
        {
            const float tw      = clamp( P[ 12 ].w, 0.0, 2.5 ) * 0.4;
            const float d       = length( dir * 300.0 - ( cell + 0.5 ) );
            const float twinkle = 1.0 - tw + tw * sin( globalUniform.time * ( 1.3 + 4.0 * fract( r * 37.0 ) ) + r * 80.0 );
            const float size    = ( 0.22 + 0.3 * fract( r * 113.0 ) ) * max( P[ 12 ].z, 0.05 );
            const float star    = smoothstep( size, 0.0, d ) * twinkle * smoothstep( 0.0, 0.15, h );
            const vec3  tint    = mix( vec3( 1.0, 0.85, 0.7 ), vec3( 0.75, 0.85, 1.0 ), fract( r * 71.0 ) );
            sky += tint * star * P[ 10 ].z * starMask * ( ( r - thr ) / ( 1.0 - thr ) * 2.5 + 0.4 );
        }
    }

    // the light's own disc, then a second moon; behind clouds, a little shows through
    {
        const vec3 disc = skyProcDisc( dir, toBody, P[ 3 ].w, P[ 3 ].rgb, P[ 4 ].w, P[ 10 ].x > 0.5, P[ 13 ].w );
        sky += disc * mix( 1.0, 0.12, cloud );
        if( P[ 5 ].w > 0.0 )
        {
            sky += skyProcDisc( dir, normalize( P[ 5 ].xyz ), P[ 5 ].w, P[ 13 ].rgb, P[ 11 ].x, true, P[ 13 ].w ) *
                   mix( 1.0, 0.12, cloud );
        }
    }

    // lightning: the clouds light up from inside around the strike, and a near one shows its bolt
    if( P[ 18 ].w > 0.0 || P[ 17 ].w > 0.0 )
    {
        const vec3  fdir  = normalize( P[ 18 ].xyz );
        const float flash = P[ 18 ].w * P[ 17 ].y;
        const float near  = max( dot( dir, fdir ), 0.0 );
        const float glow  = 0.15 + 0.85 * pow( near, 5.0 );
        sky += P[ 19 ].rgb * flash * glow * ( 0.2 + 0.8 * cloud ) * 0.12 * smoothstep( -0.05, 0.05, h );

        if( P[ 17 ].w > 0.0 && !reflected )
        {
            const float elF  = asin( clamp( fdir.z, -1.0, 1.0 ) );
            const float el   = asin( clamp( h, -1.0, 1.0 ) );
            const float azF  = atan( fdir.y, fdir.x );
            float       daz  = az - azF;
            daz              = daz - 6.2831853 * floor( ( daz + 3.1415927 ) / 6.2831853 );
            const float seed = P[ 19 ].w;
            float       bolt = 0.0;
            // the main channel, then two branches splitting off it
            for( int b = 0; b < 3; b++ )
            {
                const float start = b == 0 ? 0.0 : 0.2 + 0.25 * float( b ) + 0.1 * skyFxNoise( vec2( seed, b * 7.0 ) );
                const float top   = elF * ( 1.0 - start );
                const float stop  = b == 0 ? -0.01 : top - elF * ( 0.18 + 0.12 * skyFxNoise( vec2( b * 3.0, seed ) ) );
                if( el > top || el < stop )
                {
                    continue;
                }
                const float k   = ( elF - el ) / max( elF, 0.01 ); // 0 at the cloud, 1 at the ground
                float       off = 0.0, amp = 0.05, f = 2.5;
                for( int o = 0; o < 5; o++ )
                {
                    off += ( skyFxNoise( vec2( k * f, seed + float( o ) * 13.0 ) ) * 2.0 - 1.0 ) * amp;
                    f *= 2.2;
                    amp *= 0.5;
                }
                if( b > 0 )
                {
                    // the branch drifts off to one side of the channel
                    const float side = skyFxNoise( vec2( seed * 0.3, b ) ) > 0.5 ? 1.0 : -1.0;
                    off += side * ( k - start ) * 0.25 + ( skyFxNoise( vec2( k * 9.0, seed + b * 31.0 ) ) * 2.0 - 1.0 ) * 0.015;
                }
                const float x     = daz * cos( el ) - off;
                const float w     = ( b == 0 ? 0.0016 : 0.0009 ) * ( 1.3 - 0.5 * k );
                const float core  = exp( -abs( x ) / w );
                const float halo  = exp( -abs( x ) / ( w * 12.0 ) ) * 0.12;
                const float fadeB = b == 0 ? 1.0 : smoothstep( stop, top, el ) * 0.7;
                bolt += ( core + halo ) * fadeB;
            }
            sky += P[ 19 ].rgb * bolt * P[ 17 ].w * P[ 17 ].y * 1.5;
        }
    }

    // the horizon silhouette: mountains or a forest line, pitch black
    if( P[ 8 ].w > 0.0 && !reflected )
    {
        if( h < skyProcSilhouette( az ) )
        {
            return P[ 8 ].rgb;
        }
    }
    else if( !reflected && h < 0.0 )
    {
        return P[ 8 ].rgb;
    }
    return sky * max( P[ 12 ].x, 0.0 );
}

vec3 proceduralSky( vec3 dir, const bool withStars )
{
    dir = normalize( dir );
    const vec4 P9 = globalUniform.skyProc[ 9 ];
    if( P9.w > 0.5 && dir.z < 0.0 )
    {
        // still water at the horizon: the sky mirrored, rippled, darkened toward the viewer
        const float d    = -dir.z;
        const vec2  pl   = dir.xy / max( d, 0.02 );
        const vec2  rip  = ( vec2( skyFxNoise( pl * 6.0 + globalUniform.time * 0.3 ), skyFxNoise( pl * 6.0 + 17.0 - globalUniform.time * 0.25 ) ) - 0.5 ) *
                         0.02 * globalUniform.skyProc[ 15 ].y;
        vec3        rdir = normalize( vec3( dir.x + rip.x, dir.y + rip.y, d ) );
        const float fres = 0.04 + 0.96 * pow( 1.0 - d, 5.0 );
        // the silhouette stands on the water: its reflection is black too
        const vec4  P8   = globalUniform.skyProc[ 8 ];
        const vec3  refl = rdir.z < skyProcSilhouette( atan( rdir.y, rdir.x ) ) ? P8.rgb
                                                                              : proceduralSkyNoWater( rdir, withStars, true );
        return refl * P9.rgb * fres * globalUniform.skyProc[ 15 ].z + P8.rgb * ( 1.0 - fres );
    }
    return proceduralSkyNoWater( dir, withStars, false );
}

vec3 skyStylize( const vec3 dir, vec3 sky, const bool withStars )
{
    if( skyProcEnabled() )
    {
        return sky;
    }
    const bool anyFx = globalUniform.skyFxClouds > 0.0 || globalUniform.skyFxStars > 0.0 || globalUniform.skyFxGlow > 0.0;
    if( !anyFx )
    {
        return sky;
    }

    const vec3  up = normalize( globalUniform.worldUpVector.xyz );
    const float h  = dot( dir, up );

    // tangent basis for the cloud plane
    const vec3 t0 = normalize( abs( up.y ) < 0.9 ? cross( up, vec3( 0, 1, 0 ) ) : cross( up, vec3( 1, 0, 0 ) ) );
    const vec3 t1 = cross( up, t0 );

    const float skyLum = getLuminance( sky );
    // the skybox's own brightness, before the HDR multiplier
    const float rawLum = skyLum / max( globalUniform.skyColorMultiplier, 1e-4 );

    float cloud = 0.0;
    if( globalUniform.skyFxClouds > 0.0 && h > 0.0 )
    {
        // a flat layer: distant clouds bunch up at the horizon
        const vec2 plane = vec2( dot( dir, t0 ), dot( dir, t1 ) ) / ( h + 0.08 );
        const vec2 wind  = vec2( 1.0, 0.4 ) * globalUniform.skyFxCloudSpeed * globalUniform.time;
        const float n    = skyFxFbm( plane * 1.6 + wind ) * 0.7 + skyFxFbm( plane * 4.1 - wind * 1.7 ) * 0.3;
        const float cover = 1.0 - globalUniform.skyFxClouds;
        cloud = smoothstep( cover * 0.75, cover * 0.75 + 0.35, n ) * smoothstep( 0.0, 0.25, h );

        // clouds take the sky's own color: lit tops, darker bellies; a floor so that
        // they read against a black night sky too
        const float belly  = skyFxFbm( plane * 1.6 + wind + vec2( 0.15, 0.1 ) );
        const vec3  tint   = mix( vec3( 1.0 ), sky / max( skyLum, 1e-6 ), 0.6 );
        const float base   = max( skyLum, 0.04 * globalUniform.skyColorMultiplier );
        const vec3  cloudC = tint * base * mix( 2.2, 0.45, smoothstep( 0.35, 0.8, belly ) );
        sky                = mix( sky, cloudC, cloud * 0.9 );
    }

    if( withStars && globalUniform.skyFxStars > 0.0 && h > 0.02 )
    {
        // stars on a fine direction grid, only where the sky is dark
        const vec3  cell = floor( dir * 260.0 );
        const float r    = skyFxHash( cell );
        if( r > 0.985 )
        {
            const vec3  center   = ( cell + 0.5 ) / 260.0;
            const float d        = length( dir * 260.0 - ( cell + 0.5 ) );
            const float twinkle  = 0.55 + 0.45 * sin( globalUniform.time * ( 1.5 + 4.0 * fract( r * 37.0 ) ) + r * 80.0 );
            const float dark     = 1.0 - smoothstep( 0.03, 0.2, rawLum );
            const float size     = 0.25 + 0.35 * fract( r * 113.0 );
            const float star     = smoothstep( size, 0.0, d ) * twinkle * dark * ( 1.0 - cloud );
            sky += vec3( 0.9, 0.95, 1.0 ) * star * globalUniform.skyFxStars * 0.6 * globalUniform.skyColorMultiplier *
                   ( ( r - 0.985 ) / 0.015 * 2.0 + 0.5 );
        }
    }

    if( globalUniform.skyFxGlow > 0.0 && globalUniform.shaftSunExists != 0 )
    {
        const vec3  toSun = -normalize( vec3( globalUniform.shaftSunDirX, globalUniform.shaftSunDirY, globalUniform.shaftSunDirZ ) );
        const float c     = max( dot( dir, toSun ), 0.0 );
        const float halo  = pow( c, 48.0 ) * 0.6 + pow( c, 6.0 ) * 0.15;
        // through clouds the halo spreads into them
        sky += max( sky, vec3( 0.02 ) ) * halo * globalUniform.skyFxGlow * ( 1.0 + 2.0 * cloud ) * 8.0;
    }

    return sky;
}

vec3 getSky( vec3 direction )
{
    return skyStylize( direction, adjustSky( getSkyAlbedo( direction ) ), false );
}
#endif



#if LIGHT_SAMPLE_METHOD != LIGHT_SAMPLE_METHOD_NONE

#define SHADOW_RAY_EPS       0.01
#define RAY_ORIGIN_LEAK_BIAS 0.01    // offset a bit towards a viewer to prevent light leaks from the other side of polygons

bool traceShadowRayMasked( uint cullMask, vec3 start, vec3 end );

bool traceShadowRay(uint surfInstCustomIndex, vec3 start, vec3 end, bool ignoreFirstPersonViewer /* = false */)
{
    uint cullMask = getShadowCullMask(surfInstCustomIndex);

    if (ignoreFirstPersonViewer)
    {
        cullMask &= ~INSTANCE_MASK_FIRST_PERSON_VIEWER;
    }
    return traceShadowRayMasked( cullMask, start, end );
}

bool traceShadowRayMasked( uint cullMask, vec3 start, vec3 end )
{
    // prepare shadow payload
    g_payloadShadow.isShadowed = 1;  

    vec3 l = end - start;
    float maxDistance = length(l);
    l /= maxDistance;

    // any occluder is enough: stop at the first accepted hit instead of searching
    // for the closest one (which also runs the alpha test on every alpha triangle along the ray)
    traceRayEXT(
        topLevelAS,
        gl_RayFlagsSkipClosestHitShaderEXT | gl_RayFlagsTerminateOnFirstHitEXT | getAdditionalRayFlags(),
        cullMask, 
        0, 0, 	// sbtRecordOffset, sbtRecordStride
        SBT_INDEX_MISS_SHADOW, 		// shadow missIndex
        start, 0.001, l, maxDistance - SHADOW_RAY_EPS, 
        PAYLOAD_INDEX_SHADOW);

    return g_payloadShadow.isShadowed == 1;
}

float traceVisibility(const Surface surf, const vec3 lightPosition, uint lightIndex)
{
    const vec3 start = surf.position + surf.toViewerDir * RAY_ORIGIN_LEAK_BIAS;
    const vec3 end = lightPosition;

    const bool ignoreFirstPersonViewer = (globalUniform.lightIndexIgnoreFPVShadows == lightIndex);

    const bool isShadowed = traceShadowRay(surf.instCustomIndex, start, end, ignoreFirstPersonViewer);
    return float(!isShadowed);
}
#endif // LIGHT_SAMPLE_METHOD != LIGHT_SAMPLE_METHOD_NONE



void shade(const Surface surf, const LightSample light, float oneOverPdf, out vec3 diffuse, out vec3 specular)
{
    vec3 l = safeNormalize(light.position - surf.position);
    float nl = dot(surf.normal, l);

    if( ( surf.instCustomIndex & ( INSTANCE_CUSTOM_INDEX_FLAG_GRASS | INSTANCE_CUSTOM_INDEX_FLAG_CANOPY ) ) != 0 )
    {
        // grass / tree crowns: lit as a soft layer over the ground (wrapped), plus light coming through the
        // blades when it's behind them; no specular
        const float wrapped = max( ( nl + GRASS_WRAP ) / ( 1.0 + GRASS_WRAP ), 0.0 );
        float       through = pow( max( dot( -surf.toViewerDir, l ), 0.0 ), 3.0 ) * globalUniform.grassTranslucency;
        // grass: lit like the ground it stands on, so nothing from lights under that ground
        // (its normal is the terrain's); a light grazing the ground lights it only a little
        const float aboveGround = ( surf.instCustomIndex & INSTANCE_CUSTOM_INDEX_FLAG_GRASS ) != 0
                                      ? smoothstep( -0.1, 0.05, nl )
                                      : 1.0;
        through *= aboveGround;
        diffuse  = light.dw * ( wrapped * aboveGround + through ) * light.color * evalBRDFLambertian( 1.0 ) * oneOverPdf;
        specular = vec3( 0 );
        return;
    }

    if( nl <= 0 )
    {
        diffuse = specular = vec3(0);
        return;
    }

    diffuse  = light.dw * nl * light.color * evalBRDFLambertian(1.0);
    specular = light.dw * nl * light.color * evalBRDFSmithGGX(surf.normal, surf.toViewerDir, l, surf.roughness, surf.specularColor);

    diffuse  *= oneOverPdf;
    specular *= oneOverPdf;
}

#if LIGHT_SAMPLE_METHOD == LIGHT_SAMPLE_METHOD_VOLUME
// Approximation of Henyey-Greenstein's phase function
float phaseFunction_Schlick( const vec3 tolight, const vec3 toviewer, float assymetry )
{
    float costheta = dot( tolight, toviewer );
    float k = 1.55 * assymetry - 0.55 * assymetry * assymetry * assymetry;

#if SHIPPING_HACK
    k = min( k, 1.0 );
#endif

    return ( 1 - square( k ) ) / ( 4 * M_PI * square( 1 + k * costheta ) );
}
#endif

float targetPdfForLightSample(const LightSample light, const Surface surf)
{
#if LIGHT_SAMPLE_METHOD == LIGHT_SAMPLE_METHOD_VOLUME
    // participating media: no surface normal, weight by the phase function instead
    return getLuminance( light.color ) * light.dw *
           phaseFunction_Schlick( safeNormalize( light.position - surf.position ),
                                  surf.toViewerDir,
                                  globalUniform.volumeAsymmetry );
#endif
    vec3 d, s;
    shade(surf, light, 1.0, d, s);

    return getLuminance(d + s);
}

float targetPdfForLightSample(uint lightIndex, const Surface surf, const vec2 pointRnd)
{
    const LightSample light = sampleLight(lightSources[lightIndex], surf.position, pointRnd);
    return targetPdfForLightSample(light, surf);
}

Reservoir calcInitialReservoir(uint seed, uint salt, const Surface surf, const vec2 pointRnd)
{
    #define INITIAL_SAMPLES 8
    
    Reservoir regularReservoir = emptyReservoir();
    if (isInsideCell(surf.position))
    {
        vec3 gridWorldPos = jitterPositionForLightGrid(surf.position, rnd8_4(seed, salt++).xyz);
        int lightGridBase = cellToArrayIndex(worldToCell(gridWorldPos));

        for (int i = 0; i < INITIAL_SAMPLES; i++)
        {
            // uniform distribution as a coarse source pdf
            float rnd = rnd16(seed, salt++);
            int lightGridArrayIndex = lightGridBase + 
                clamp(int(rnd * LIGHT_GRID_CELL_SIZE), 0, LIGHT_GRID_CELL_SIZE - 1);
            Reservoir r = unpackReservoirFromLightGrid(initialLightsGrid[lightGridArrayIndex]);

            if (!isReservoirValid(r))
            {
                continue;
            }

            uint xi = r.selected;
            float oneOverSourcePdf_xi = r.weightSum * safePositiveRcp(r.selected_targetPdf);

            LightSample lightSample = sampleLight(lightSources[xi], surf.position, pointRnd);
            float targetPdf_xi = targetPdfForLightSample(lightSample, surf);
        #ifdef LIGHT_SKIP_NO_SCATTERING
            if ((lightSources[xi].lightType & LIGHT_FLAG_NO_SCATTERING) != 0)
            {
                targetPdf_xi = 0;
            }
        #endif

            float rndRis = rnd16(seed, salt++);
            updateReservoir(regularReservoir, xi, targetPdf_xi, oneOverSourcePdf_xi, rndRis);
        }
    }
    else
    {      
        for (int i = 0; i < INITIAL_SAMPLES; i++)
        {
            // uniform distribution as a coarse source pdf
            float rnd = rnd16(seed, salt++);
            uint xi = LIGHT_ARRAY_REGULAR_LIGHTS_OFFSET + clamp(uint(rnd * globalUniform.lightCount), 0, globalUniform.lightCount - 1);
            float oneOverSourcePdf_xi = globalUniform.lightCount;

            LightSample lightSample = sampleLight(lightSources[xi], surf.position, pointRnd);
            float targetPdf_xi = targetPdfForLightSample(lightSample, surf);
        #ifdef LIGHT_SKIP_NO_SCATTERING
            if ((lightSources[xi].lightType & LIGHT_FLAG_NO_SCATTERING) != 0)
            {
                targetPdf_xi = 0;
            }
        #endif

            float rndRis = rnd16(seed, salt++);
            updateReservoir(regularReservoir, xi, targetPdf_xi, oneOverSourcePdf_xi, rndRis);
        }
    }
    normalizeReservoir(regularReservoir, 1);


    Reservoir dirLightReservoir = emptyReservoir();
    if (globalUniform.directionalLightExists != 0)
    {
        uint xi = LIGHT_ARRAY_DIRECTIONAL_LIGHT_OFFSET;
        float oneOverSourcePdf_xi = 1;

        LightSample lightSample = sampleLight(lightSources[xi], surf.position, pointRnd);
        float targetPdf_xi = targetPdfForLightSample(lightSample, surf);

        float rndRis = rnd16(seed, salt++);
        updateReservoir(dirLightReservoir, xi, targetPdf_xi, oneOverSourcePdf_xi, rndRis);
    }
    normalizeReservoir(dirLightReservoir, 1);

    #if LIGHT_SAMPLE_METHOD == LIGHT_SAMPLE_METHOD_INITIAL
    if (isReservoirValid(dirLightReservoir))
    {
        LightSample lightSample = sampleLight(lightSources[dirLightReservoir.selected], surf.position, pointRnd);
        float v = traceVisibility(surf, lightSample.position, dirLightReservoir.selected);

        if (v < 0.5)
        {
            dirLightReservoir = emptyReservoir();
        }
    }
    #endif // LIGHT_SAMPLE_METHOD == LIGHT_SAMPLE_METHOD_INITIAL

    float rnd = rnd16(seed, salt++); 
    Reservoir combined;
    initCombinedReservoir(
        combined, 
        regularReservoir);
    updateCombinedReservoir(
        combined, 
        dirLightReservoir, rnd);
    normalizeReservoir(combined, 1);

    return combined;
}

bool testSurfaceForReuse(
    const ivec3 curChRenderArea, const ivec2 otherPix,
    float curDepth, float otherDepth,
    const vec3 curNormal, const vec3 otherNormal)
{
    const float DepthThreshold = 0.1;
    const float NormalThreshold = 0.5;

    return 
        testPixInRenderArea(otherPix, curChRenderArea) &&
        (abs(curDepth - otherDepth) / abs(curDepth) < DepthThreshold) &&
        (dot(curNormal, otherNormal) > NormalThreshold);
}

// Select light in screen-space for direct illumination
Reservoir selectLight_Direct(const ivec2 pix, uint seed, const Surface surf, const vec2 pointRnd)
{
    #define TEMPORAL_SAMPLES 1
    #define TEMPORAL_RADIUS 2
    #define SPATIAL_SAMPLES 8
    #define SPATIAL_RADIUS 30

    const ivec3 chRenderArea = getCheckerboardedRenderArea(pix); // assuming that pix is checkerboarded
    const float motionZ = texelFetch(framebufMotion_Sampler, pix, 0).z;
    const float depthCur = texelFetch(framebufDepthWorld_Sampler, pix, 0).r;
    const vec2 posPrev = getPrevScreenPos(framebufMotion_Sampler, pix);
    uint salt = RANDOM_SALT_LIGHT_CHOOSE_DIRECT_BASE;


    Reservoir initReservoir = imageLoadReservoirInitial(pix);
    
    Reservoir combined;
    initCombinedReservoir(
        combined, 
        initReservoir);


    // temporal
    for (int pixIndex = 0; pixIndex < TEMPORAL_SAMPLES; pixIndex++)
    {
        // TODO: need low discrepancy noise
        vec2 rndOffset = rnd8_4(seed, salt++).xy * 2.0 - 1.0;
        ivec2 pp = ivec2(floor(posPrev + rndOffset * TEMPORAL_RADIUS));

        {
            const float depthPrev = texelFetch(framebufDepthWorld_Prev_Sampler, pp, 0).r;
            const vec3 normalPrev = texelFetchNormal_Prev(pp);

            if (!testSurfaceForReuse(chRenderArea, pp, 
                                     depthCur, depthPrev - motionZ,
                                     surf.normal, normalPrev))
            {
                continue;
            }
        }

        Reservoir temporal = imageLoadReservoir_Prev(pp);
        // renormalize to prevent precision problems
        normalizeReservoir(temporal, initReservoir.M * 20);

        float temporalTargetPdf_curSurf = 0.0;
        if (temporal.selected != LIGHT_INDEX_NONE)
        {
            uint selected_curFrame = lightSources_Index_PrevToCur[temporal.selected];

            if (selected_curFrame != UINT32_MAX && selected_curFrame != LIGHT_INDEX_NONE)
            {
                temporalTargetPdf_curSurf = targetPdfForLightSample(selected_curFrame, surf, pointRnd);
                temporal.selected = selected_curFrame;
            }
        }

        float rnd = rnd16(seed, salt++);
        updateCombinedReservoir_newSurf(
            combined, 
            temporal, temporalTargetPdf_curSurf, rnd);
    } 

    for (int pixIndex = 0; pixIndex < SPATIAL_SAMPLES; pixIndex++)
    {
        // TODO: need low discrepancy noise
        vec2 rndOffset = rnd8_4(seed, salt++).xy * 2.0 - 1.0;
        ivec2 pp = pix + ivec2(rndOffset * SPATIAL_RADIUS);

        {
            const float depthOther = texelFetch(framebufDepthWorld_Sampler, pp, 0).r;
            const vec3 normalOther = texelFetchNormal(pp);

            if (!testSurfaceForReuse(chRenderArea, pp, 
                                     depthCur, depthOther,
                                     surf.normal, normalOther))
            {
                continue;
            }
        }

        Reservoir spatial = imageLoadReservoirInitial(pp);

        float rnd = rnd16(seed, salt++);
        updateCombinedReservoir(
            combined, 
            spatial, rnd);
    }


    if (combined.weightSum <= 0.0 || combined.selected == LIGHT_INDEX_NONE)
    {
        return emptyReservoir();
    }

    return combined;
}

Reservoir selectLight_Uniform(uint seed)
{
    float rnd = rnd16(seed, RANDOM_SALT_LIGHT_CHOOSE_DIRECT_BASE);

    uint lt = globalUniform.lightCount;
    lt += globalUniform.directionalLightExists != 0 ? 1 : 0;

    Reservoir r = emptyReservoir();

    r.selected = clamp(uint(rnd * lt), 0, lt - 1);
    r.selected_targetPdf = 1.0 / float(lt);
    r.weightSum = 1.0;
    r.M = 1;

    return r;
}

// Select light in world-space for light bounces
Reservoir selectLight_Indir(uint seed, const Surface surf, const vec2 pointRnd)
{
    return calcInitialReservoir(seed, RANDOM_SALT_LIGHT_CHOOSE_INDIRECT_BASE, surf, pointRnd);
}

vec2 getLightPointRnd(uint seed)
{
    return rnd16_2(seed, RANDOM_SALT_LIGHT_POINT) * 0.99;
}

#if LIGHT_SAMPLE_METHOD != LIGHT_SAMPLE_METHOD_NONE
bool isDirectIlluminationValid(int bounceIndex)
{
    bool v = true;
    v = v && (bounceIndex < globalUniform.maxBounceShadowsLights || globalUniform.maxBounceShadowsLights == 0);
    v = v && (globalUniform.lightCount + globalUniform.directionalLightExists > 0);
    
    return v;
}

void traceDirectIllumination( const Surface   surf,
                              const Reservoir reservoir,
                              const vec2      pointRnd,
                              int             bounceIndex,
                              out float       out_distance,
                              out vec3        out_diffuse,
                              out vec3        out_specular
    #if LIGHT_SAMPLE_METHOD == LIGHT_SAMPLE_METHOD_VOLUME
                              , inout vec3 out_lightdirection
    #endif
                              )
{    
    const LightSample light = sampleLight(lightSources[reservoir.selected], surf.position, pointRnd);
    shade(surf, light, calcSelectedSampleWeight(reservoir), out_diffuse, out_specular);
    
    if (getLuminance(out_diffuse + out_specular) <= 0.0)
    {
        out_diffuse = out_specular = vec3(0.0);
        return;
    }

    if (bounceIndex < globalUniform.maxBounceShadowsLights)
    {
        float visibility = traceVisibility(surf, light.position, reservoir.selected);

        out_diffuse  *= visibility;
        out_specular *= visibility;

    #if LIGHT_SAMPLE_METHOD == LIGHT_SAMPLE_METHOD_DIRECT
        out_distance = length(light.position - surf.position);
    #endif
    #if LIGHT_SAMPLE_METHOD == LIGHT_SAMPLE_METHOD_VOLUME
        out_lightdirection = safeNormalize( surf.position - light.position );
    #endif
    }
}
#endif // LIGHT_SAMPLE_METHOD != LIGHT_SAMPLE_METHOD_NONE


#if LIGHT_SAMPLE_METHOD == LIGHT_SAMPLE_METHOD_DIRECT
Reservoir processDirectIllumination(uint seed, const ivec2 pix, const Surface surf, out float out_distance, out vec3 out_diffuse, out vec3 out_specular)
{
    out_diffuse = out_specular = vec3(0.0);
    out_distance = MAX_RAY_LENGTH;

    if (!isDirectIlluminationValid(0))
    {
        return emptyReservoir();
    }
    const vec2 pointRnd = getLightPointRnd(seed);
    
    const Reservoir reservoir = selectLight_Direct(pix, seed, surf, pointRnd);
    if (!isReservoirValid(reservoir))
    {
        return emptyReservoir();
    } 

    traceDirectIllumination(surf, reservoir, pointRnd, 0, out_distance, out_diffuse, out_specular);
    return reservoir;
}
#endif

#if (LIGHT_SAMPLE_METHOD == LIGHT_SAMPLE_METHOD_INDIR) || (LIGHT_SAMPLE_METHOD == LIGHT_SAMPLE_METHOD_VOLUME)
vec3 processDirectIllumination( uint          seed,
                                const Surface surf,
                                int           bounceIndex
    #if LIGHT_SAMPLE_METHOD == LIGHT_SAMPLE_METHOD_VOLUME
                                , inout vec3 out_lightdirection 
    #endif
                                )
{
    if (!isDirectIlluminationValid(bounceIndex))
    {
        return vec3(0.0);
    }
    const vec2 pointRnd = getLightPointRnd(seed);
    
    const Reservoir reservoir = selectLight_Indir(seed, surf, pointRnd);
    if (!isReservoirValid(reservoir))
    {
        return vec3(0.0);
    } 

    vec3 out_diffuse;
    vec3 unusedv; float unusedf;
    traceDirectIllumination(
        surf, reservoir, pointRnd, bounceIndex, unusedf, out_diffuse, unusedv
    #if LIGHT_SAMPLE_METHOD == LIGHT_SAMPLE_METHOD_VOLUME
        , out_lightdirection
    #endif
    );

    #if SHIPPING_HACK
    if( reservoir.selected != LIGHT_ARRAY_DIRECTIONAL_LIGHT_OFFSET )
    {
        out_diffuse = clamp( out_diffuse, vec3( 0 ), vec3( 20 ) );
    }
    #endif

    return out_diffuse;
}
#endif

#if LIGHT_SAMPLE_METHOD == LIGHT_SAMPLE_METHOD_GRADIENTS
void processDirectIllumination(uint seed, const Surface surf, const Reservoir reservoir, out vec3 out_diffuse, out vec3 out_specular)
{
    out_diffuse = out_specular = vec3(0.0);

    if (!isDirectIlluminationValid(0))
    {
        return;
    }
    const vec2 pointRnd = getLightPointRnd(seed);

    if (!isReservoirValid(reservoir))
    {
        return;
    } 
    
    float unusedf;
    traceDirectIllumination(surf, reservoir, pointRnd, 0, unusedf, out_diffuse, out_specular);
}
#endif

#endif // RAYGEN_COMMON_H_
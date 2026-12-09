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

#ifdef DESC_SET_VERTEX_DATA
#ifdef DESC_SET_GLOBAL_UNIFORM
#ifdef DESC_SET_TEXTURES



#ifndef HITINFO_RETRO_HELPERS
#define HITINFO_RETRO_HELPERS
// Sharp texels: hard texel edges when magnified, an antialiased edge about one pixel wide,
// plain filtering when minified (footprint >= 1 texel). Needs a linear sampler.
vec2 retroSharpUv( uint textureIndex, vec2 uv, vec2 footprintUv )
{
    const vec2 size = vec2( textureSize( globalTextures[ nonuniformEXT( textureIndex ) ], 0 ) );
    const vec2 t    = uv * size;
    const vec2 seam = floor( t + 0.5 );
    const vec2 w    = max( footprintUv * size, vec2( 0.0001 ) );
    const vec2 d    = clamp( ( t - seam ) / w, -0.5, 0.5 );
    return ( seam + d ) / size;
}

bool retroTexels()
{
    return ( globalUniform.retroFlags & RETRO_FLAG_TEXELS ) != 0;
}

// surfaces that keep their PBR maps in the retro look
bool retroKeepsPbr( uint geomFlags, uint pbrOverrideFlags )
{
    const uint keep = GEOM_INST_FLAG_GLASS_IF_SMOOTH | GEOM_INST_FLAG_MIRROR_IF_SMOOTH |
                      GEOM_INST_FLAG_MEDIA_TYPE_ACID | GEOM_INST_FLAG_THIN_MEDIA |
                      GEOM_INST_FLAG_REFRACT | GEOM_INST_FLAG_REFLECT | GEOM_INST_FLAG_PORTAL |
                      GEOM_INST_FLAG_MEDIA_TYPE_WATER | GEOM_INST_FLAG_MEDIA_TYPE_GLASS;
    return ( geomFlags & keep ) != 0 || ( pbrOverrideFlags & 4 ) != 0;
}

// world-space derivatives of the position by the layer 0 texture coordinates
bool getTriangleUvAxes( const ShTriangle tr, out vec3 dPdu, out vec3 dPdv )
{
    const vec3  e1  = tr.positions[ 1 ] - tr.positions[ 0 ];
    const vec3  e2  = tr.positions[ 2 ] - tr.positions[ 0 ];
    const vec2  t1  = tr.layerTexCoord[ 0 ][ 1 ] - tr.layerTexCoord[ 0 ][ 0 ];
    const vec2  t2  = tr.layerTexCoord[ 0 ][ 2 ] - tr.layerTexCoord[ 0 ][ 0 ];
    const float det = t1.x * t2.y - t2.x * t1.y;
    if( abs( det ) < 0.0000001 )
    {
        return false;
    }
    dPdu = ( e1 * t2.y - e2 * t1.y ) / det;
    dPdv = ( e2 * t1.x - e1 * t2.x ) / det;
    return true;
}

#if defined( HITINFO_INL_PRIM )
// Pixel relief: albedo luminance as height, each texel a raised / sunken tile whose border
// slopes toward its neighbors. Only for magnified texels (fades out at 1 texel per pixel).
vec3 retroTexelNormal( const ShTriangle tr, const vec3 n, const vec2 uv, const vec2 dx, const vec2 dy, inout vec3 albedo )
{
    const uint tex = tr.layerColorTextures[ 0 ];
    if( tex == MATERIAL_NO_TEXTURE || globalUniform.retroTexelNormalStrength <= 0.0 )
    {
        return n;
    }
    const ivec2 size = textureSize( globalTextures[ nonuniformEXT( tex ) ], 0 );
    const vec2  t    = uv * vec2( size );
    const vec2  foot = max( abs( dx ), abs( dy ) ) * vec2( size );
    const float fade = 1.0 - smoothstep( 0.5, 1.5, max( foot.x, foot.y ) );
    if( fade <= 0.0 )
    {
        return n;
    }

    const ivec2 c = ivec2( floor( t ) );
    #define RETRO_H( ox, oy ) \
        getLuminance( texelFetch( globalTextures[ nonuniformEXT( tex ) ], \
                                  ( c + ivec2( ox, oy ) ) - size * ivec2( floor( vec2( c + ivec2( ox, oy ) ) / vec2( size ) ) ), 0 ).rgb )
    const float hc = RETRO_H( 0, 0 );
    const float hl = RETRO_H( -1, 0 );
    const float hr = RETRO_H( 1, 0 );
    const float hd = RETRO_H( 0, -1 );
    const float hu = RETRO_H( 0, 1 );
    #undef RETRO_H

    // slope within 'w' of a border, toward the neighbor's height
    const float w = 0.3;
    const vec2  f = fract( t );
    float dhdu = ( hc - hl ) * max( 0.0, 1.0 - f.x / w ) + ( hr - hc ) * max( 0.0, 1.0 - ( 1.0 - f.x ) / w );
    float dhdv = ( hc - hd ) * max( 0.0, 1.0 - f.y / w ) + ( hu - hc ) * max( 0.0, 1.0 - ( 1.0 - f.y ) / w );

    const vec3 bitangent = cross( n, tr.tangent.xyz ) * tr.tangent.w;
    const float k = globalUniform.retroTexelNormalStrength * fade;
    const vec3 result = safeNormalize( n - k * ( dhdu * tr.tangent.xyz + dhdv * bitangent ) );

    // noise-free part: sloped texel borders are darker, independent of the lighting
    albedo *= 1.0 - globalUniform.retroTexelShade * fade * clamp( 1.0 - dot( result, n ), 0.0, 1.0 ) * 4.0;
    return result;
}
#endif


#if defined( HITINFO_INL_PRIM )
// Rounded edges: within globalUniform.retroBevelRadius of a crease, the normal turns toward
// the neighbor face, reaching the halfway normal at the edge itself.
vec3 applyEdgeBevel( const ShTriangle tr, const vec3 n, const vec3 P, out float cavity )
{
    cavity        = 1.0;
    const float R = min( globalUniform.retroBevelRadius, 12.0 );
    if( R <= 0.0 || tr.bevelFlags == 0 )
    {
        return n;
    }
    const vec3 e1 = tr.positions[ 1 ] - tr.positions[ 0 ];
    const vec3 e2 = tr.positions[ 2 ] - tr.positions[ 0 ];

    vec3 result = n;
    for( int k = 0; k < 2; k++ )
    {
        if( ( tr.bevelFlags & ( 1u << k ) ) == 0 )
        {
            continue;
        }
        const vec4  sg  = tr.bevelSegments[ k ];
        if( any( isnan( sg ) ) || any( isinf( sg ) ) )
        {
            continue;
        }
        const vec3  A   = tr.positions[ 0 ] + sg.x * e1 + sg.y * e2;
        const vec3  B   = tr.positions[ 0 ] + sg.z * e1 + sg.w * e2;
        const vec3  AB  = B - A;
        const float u   = clamp( dot( P - A, AB ) / max( dot( AB, AB ), 0.0001 ), 0.0, 1.0 );
        const float d   = length( P - ( A + u * AB ) );
        const bool  convex = ( tr.bevelFlags & ( 1u << ( 2 + k ) ) ) != 0;
        {
            const float c = 1.0 - smoothstep( 0.0, 2.0 * R, d );
            cavity *= convex ? ( 1.0 + 0.8 * globalUniform.retroCavity * c * c )
                             : ( 1.0 - globalUniform.retroCavity * c );
        }
        if( d < R )
        {
            // round profile: the normal turns linearly from the face normal (d = R)
            // to the halfway normal at the edge itself
            const float t       = 1.0 - d / R;
            const vec3  halfway = safeNormalize( n + tr.bevelNormals[ k ] );
            const float amount  = t * ( convex ? 1.0 : 0.7 );
            result = safeNormalize( mix( result, halfway, amount ) );
        }
    }
    return result;
}
#endif

#endif // HITINFO_RETRO_HELPERS


#if defined( HITINFO_INL_PRIM )
vec3 processAlbedoGrad(         
    uint geometryInstanceFlags, 
    const vec2 texCoords[ 4 ], const uint layerColorTextures[ 4 ], const uint layerColors[ 4 ], 
    const vec2 dPdx[ 4 ], const vec2 dPdy[ 4 ] )

#elif defined( HITINFO_INL_RFL )
vec3 processAlbedoRayConeDeriv( 
    uint geometryInstanceFlags, 
    const vec2 texCoords[ 4 ], const uint layerColorTextures[ 4 ], const uint layerColors[ 4 ], 
    const DerivativeSet derivSet )

#elif defined( HITINFO_INL_INDIR )
vec3 processAlbedo(             
    uint geometryInstanceFlags, 
    const vec2 texCoords[ 4 ], const uint layerColorTextures[ 4 ], const uint layerColors[ 4 ], 
    float lod )
#endif
{
    #if GEOM_INST_FLAG_BLENDING_LAYER_COUNT != 4
        #error
    #endif
    #if MATERIAL_MAX_ALBEDO_LAYERS > GEOM_INST_FLAG_BLENDING_LAYER_COUNT
        #error
    #endif

    vec3 dst                 = vec3( 1.0 );
    bool hasAnyAlbedoTexture = false;

    [[unroll]] for( int i = 0; i < MATERIAL_MAX_ALBEDO_LAYERS; i++ )
    {
        if( i == 1 )
        {
            if( ( geometryInstanceFlags & GEOM_INST_FLAG_EXISTS_LAYER1 ) == 0 )
            {
                continue;
            }
        }
        else if( i == 2 )
        {
            if( ( geometryInstanceFlags & GEOM_INST_FLAG_EXISTS_LAYER2 ) == 0 )
            {
                continue;
            }
        }
        else if( i == 3 )
        {
            if( ( geometryInstanceFlags & GEOM_INST_FLAG_EXISTS_LAYER3 ) == 0 )
            {
                continue;
            }
        }

    #if defined( HITINFO_INL_CLASSIC_SHADING )
        if( !classicShading_PRIM() )
        {
            if( i == MATERIAL_LIGHTMAP_LAYER_INDEX )
            {
                // ignore lightmap layer, if using RT illumination
                continue;
            }
        }
    #endif

        if( layerColorTextures[ i ] != MATERIAL_NO_TEXTURE )
        {
            const vec4 src = unpackUintColor( layerColors[ i ] ) *
    #if defined( HITINFO_INL_PRIM )
                getTextureSampleGrad( layerColorTextures[ i ],
                                      retroTexels() ? retroSharpUv( layerColorTextures[ i ], texCoords[ i ], max( abs( dPdx[ i ] ), abs( dPdy[ i ] ) ) )
                                                    : texCoords[ i ],
                                      dPdx[ i ], dPdy[ i ] );
    #elif defined( HITINFO_INL_RFL )
                getTextureSampleDerivU( layerColorTextures[ i ],
                                        retroTexels() ? retroSharpUv( layerColorTextures[ i ], texCoords[ i ], vec2( derivSet.u[ i ] ) )
                                                      : texCoords[ i ],
                                        derivSet.u[ i ] );
    #elif defined( HITINFO_INL_INDIR )
                getTextureSampleLod( layerColorTextures[ i ], texCoords[ i ], lod );
    #endif

            uint layerBlendType = 
                ( geometryInstanceFlags >> ( MATERIAL_BLENDING_TYPE_BIT_COUNT * i ) ) 
                    & MATERIAL_BLENDING_TYPE_BIT_MASK;

            bool opq = ( layerBlendType == MATERIAL_BLENDING_TYPE_OPAQUE );
            bool alp = ( layerBlendType == MATERIAL_BLENDING_TYPE_ALPHA );
            bool add = ( layerBlendType == MATERIAL_BLENDING_TYPE_ADD );
            bool shd = ( layerBlendType == MATERIAL_BLENDING_TYPE_SHADE );

            // simple fix for layerColorTextures that have alpha-tested blending for the first layer
            // (just makes "opq" instead of "alp" for that partuicular case);
            // without this fix, alpha-tested geometry will have white color around borders
            opq = opq || ( alp && i == 0 );
            alp = alp && !opq;

            dst = float(opq) * (src.rgb) +
                  float(alp) * (src.rgb * src.a + dst * (1 - src.a)) + 
                  float(add) * (src.rgb + dst) +
                  float(shd) * (src.rgb * dst * 2);

            hasAnyAlbedoTexture = true;
        }
    }

    // if no albedo textures, use primary color
    dst = mix( unpackUintColor( layerColors[ 0 ] ).rgb, dst, float( hasAnyAlbedoTexture ) );

    return clamp( dst, vec3( 0 ), vec3( 1 ) );
}



#undef HITINFO_IS_PRIM
#if defined( HITINFO_INL_PRIM )
    #define HITINFO_IS_PRIM true
#else
    #define HITINFO_IS_PRIM false
#endif

#ifndef HITINFO_SURFACE_DETAIL_HELPERS
#define HITINFO_SURFACE_DETAIL_HELPERS

// texture coordinates (layer 0) per world unit, assuming uniform mapping scale
float getUvPerWorldUnit( const ShTriangle tr )
{
    const vec3 e1 = tr.positions[ 1 ] - tr.positions[ 0 ];
    const vec3 e2 = tr.positions[ 2 ] - tr.positions[ 0 ];
    const vec2 t1 = tr.layerTexCoord[ 0 ][ 1 ] - tr.layerTexCoord[ 0 ][ 0 ];
    const vec2 t2 = tr.layerTexCoord[ 0 ][ 2 ] - tr.layerTexCoord[ 0 ][ 0 ];

    const float worldArea = length( cross( e1, e2 ) );
    const float uvArea    = abs( t1.x * t2.y - t2.x * t1.y );

    return sqrt( uvArea / max( worldArea, 0.000001 ) );
}

// d(uv) / d(depth into the surface along the view ray), depth in world units;
// exact for the triangle's mapping, so it doesn't depend on the tangent convention
vec2 getParallaxUvPerDepth( const ShTriangle tr, const vec3 toViewer, out float cosView )
{
    const vec3 e1 = tr.positions[ 1 ] - tr.positions[ 0 ];
    const vec3 e2 = tr.positions[ 2 ] - tr.positions[ 0 ];
    const vec2 t1 = tr.layerTexCoord[ 0 ][ 1 ] - tr.layerTexCoord[ 0 ][ 0 ];
    const vec2 t2 = tr.layerTexCoord[ 0 ][ 2 ] - tr.layerTexCoord[ 0 ][ 0 ];

    vec3 n = safeNormalize( cross( e1, e2 ) );
    if( dot( n, toViewer ) < 0 )
    {
        n = -n;
    }

    const float det = t1.x * t2.y - t2.x * t1.y;
    if( abs( det ) < 0.0000001 )
    {
        cosView = 1.0;
        return vec2( 0 );
    }
    // world-space derivatives of the position by u and v
    const vec3 dPdu = ( e1 * t2.y - e2 * t1.y ) / det;
    const vec3 dPdv = ( e2 * t1.x - e1 * t2.x ) / det;

    // gradients of u and v in the triangle's plane
    const vec3 gu = cross( dPdv, n ) / dot( dPdu, cross( dPdv, n ) );
    const vec3 gv = cross( n, dPdu ) / dot( dPdv, cross( n, dPdu ) );

    // clamp grazing angles to limit the offset
    cosView = max( dot( toViewer, n ), 0.2 );

    // moving 1 unit deeper along the view ray: in-plane shift is -(V - n*cos) / cos
    const vec3 inPlane = -( toViewer - n * dot( toViewer, n ) ) / cosView;
    return vec2( dot( inPlane, gu ), dot( inPlane, gv ) );
}

// Parallax occlusion mapping: height in the alpha channel (1 - top, 0 - deepest)
vec2 applyParallaxOcclusion( uint heightTexture,
                             vec2 uv,
                             const vec2 dTdx,
                             const vec2 dTdy,
                             const vec2 uvPerDepth,
                             float depth,
                             float cosView )
{
    const vec2  maxOffset  = uvPerDepth * depth;
    const int   stepCount  = int( mix( 32.0, 8.0, cosView ) );
    const float layerDepth = 1.0 / float( stepCount );

    float curDepth   = 0.0;
    float prevDiff   = 0.0;
    float curSurface = 1.0 - getTextureSampleGrad( heightTexture, uv, dTdx, dTdy ).a;

    for( int i = 0; i < 32 && i < stepCount && curDepth < curSurface; i++ )
    {
        prevDiff = curSurface - curDepth;
        curDepth += layerDepth;
        curSurface = 1.0 - getTextureSampleGrad( heightTexture, uv + maxOffset * curDepth, dTdx, dTdy ).a;
    }

    // linear interpolation between the last two layers
    const float afterDiff = curDepth - curSurface;
    const float t         = afterDiff / max( afterDiff + prevDiff, 0.00001 );
    const float hitDepth  = clamp( curDepth - t * layerDepth, 0.0, 1.0 );

    return uv + maxOffset * hitDepth;
}

#endif // HITINFO_SURFACE_DETAIL_HELPERS

#if defined( HITINFO_INL_PRIM ) && !defined( HITINFO_PERTURB_NORMAL_DEFINED )
#define HITINFO_PERTURB_NORMAL_DEFINED
// base normal map + detail normal map at uv, for primary rays
vec3 perturbNormalGrad( const ShTriangle tr,
                        const vec3       n,
                        const vec2       uv,
                        const vec2       dx,
                        const vec2       dy,
                        float            detailK )
{
    const vec3 bitangent = cross( n, tr.tangent.xyz ) * tr.tangent.w;
    vec3       result    = n;

    if( tr.normalTexture != MATERIAL_NO_TEXTURE )
    {
        // slightly less details in normal maps for better denoising
        const float suppressDetails = 1.5;

        vec2 nrm = getTextureSampleGrad( tr.normalTexture, uv, dx * suppressDetails, dy * suppressDetails ).xy;
        nrm      = nrm * 2.0 - vec2( 1.0 );
        // two-channel normal map: reconstruct z
        const float nrmZ = sqrt( clamp( 1.0 - dot( nrm, nrm ), 0.0, 1.0 ) );

        const vec3 newNormal = safeNormalize( tr.tangent.xyz * nrm.x + bitangent * nrm.y + n * nrmZ );
        result = safeNormalize( mix( n, newNormal, globalUniform.normalMapStrength ) );
    }

    if( detailK > 0.0 && tr.detailNormalTexture != MATERIAL_NO_TEXTURE )
    {
        const vec2 dn = getTextureSampleGrad( tr.detailNormalTexture, uv * detailK, dx * detailK, dy * detailK ).xy * 2.0 - vec2( 1.0 );
        result = safeNormalize( result + ( tr.tangent.xyz * dn.x + bitangent * dn.y ) * tr.detailStrength );
    }

    return result;
}
#endif

#if defined( HITINFO_INL_INDIR )
vec3 getHitInfoAlbedoOnly( ShPayload pl )
{
    int instanceId, instCustomIndex;
    int geomIndex, primIndex;

    unpackInstanceIdAndCustomIndex( pl.instIdAndIndex, instanceId, instCustomIndex );
    unpackGeometryAndPrimitiveIndex( pl.geomAndPrimIndex, geomIndex, primIndex );

    const ShTriangle tr = getTriangle( instanceId, instCustomIndex, geomIndex, primIndex );

    const vec2 inBaryCoords = pl.baryCoords;
    const vec3 baryCoords   = vec3( 1.0f - inBaryCoords.x - inBaryCoords.y, inBaryCoords.x, inBaryCoords.y );

    const vec2 texCoords[] = {
        tr.layerTexCoord[ 0 ] * baryCoords,
        tr.layerTexCoord[ 1 ] * baryCoords,
        tr.layerTexCoord[ 2 ] * baryCoords,
        tr.layerTexCoord[ 3 ] * baryCoords,
    };

    return processAlbedo( tr.geometryInstanceFlags, texCoords, tr.layerColorTextures, tr.layerColors, 0 );
}
#endif // HITINFO_INL_INDIR


#if defined( HITINFO_INL_PRIM )
// "Ray Traced Reflections in 'Wolfenstein: Youngblood'", Jiho Choi, Jim Kjellin, Patrik Willbo, Dmitry Zhdan
float getBounceLOD(float roughness, float viewDist, float hitDist, float screenWidth, float bounceMipBias)
{    
    const float range = 300.0 * pow((1.0 - roughness) * 0.9 + 0.1, 4.0);

    vec2 f = vec2(viewDist, hitDist);
    f = clamp(f / range, vec2(0.0), vec2(1.0));
    f = sqrt(f);

    float mip = max(log2(3840.0 / screenWidth), 0.0);

    mip += f.x * 10.0;
    mip += f.y * 10.0;

    return mip + bounceMipBias;
}
#endif // HITINFO_INL_PRIM


#if defined(HITINFO_INL_PRIM)
// Fast, Minimum Storage Ray-Triangle Intersection, Moller, Trumbore
vec3 intersectRayTriangle(const mat3 positions, const vec3 orig, const vec3 dir)
{
    const vec3 edge1 = positions[1] - positions[0];
    const vec3 edge2 = positions[2] - positions[0];

    const vec3 pvec = cross(dir, edge2);

    const float det = dot(edge1, pvec);
    const float invDet = 1.0 / det;

    const vec3 tvec = orig - positions[0];
    const vec3 qvec = cross(tvec, edge1);

    const float u = dot(tvec, pvec) * invDet;
    const float v = dot(dir, qvec) * invDet;

    return vec3(1 - u - v, u, v);
}
#endif // HITINFO_INL_PRIM


#if defined(HITINFO_INL_PRIM)

ShHitInfo getHitInfoPrimaryRay(
    const ShPayload pl, 
    const vec3 rayOrigin, const vec3 rayDirAX, const vec3 rayDirAY, 
    out vec2 motion, out float motionDepthLinear, 
    out vec2 gradDepth, out float depthNDC, out float depthLinear,
    out vec3 emission)

#elif defined(HITINFO_INL_RFL)

ShHitInfo getHitInfoWithRayCone_ReflectionRefraction(
    const ShPayload pl, const RayCone rayCone,
    const vec3 rayOrigin, const vec3 rayDir, const vec3 viewDir,
    in out vec3 virtualPosForMotion,
    out float rayLen,
    out vec2 motion, out float motionDepthLinear,
    out vec3 emission)

#elif defined(HITINFO_INL_INDIR)

ShHitInfo getHitInfoBounce(
    const ShPayload pl, const vec3 rayOrigin, float originRoughness, float bounceMipBias,
    out vec3 emission)

#endif
{
    ShHitInfo h;

    int instanceId, instCustomIndex;
    int geomIndex, primIndex;

    unpackInstanceIdAndCustomIndex(pl.instIdAndIndex, instanceId, instCustomIndex);
    unpackGeometryAndPrimitiveIndex(pl.geomAndPrimIndex, geomIndex, primIndex);

    ShTriangle tr = getTriangle(instanceId, instCustomIndex, geomIndex, primIndex);

    // retro look: albedo only, except glass / mirrors / water and opted-in textures
    if( ( globalUniform.retroFlags & RETRO_FLAG_ALBEDO_ONLY ) != 0 &&
        !retroKeepsPbr( tr.geometryInstanceFlags, tr.pbrOverrideFlags ) )
    {
        tr.occlusionRougnessMetallicTexture = MATERIAL_NO_TEXTURE;
        tr.normalTexture                    = MATERIAL_NO_TEXTURE;
        tr.detailInvSize                    = 0.0;
        tr.parallaxDepth                    = 0.0;
        tr.pbrOverrideFlags                 = 0;
        tr.roughnessDefault                 = globalUniform.retroRoughness;
        tr.metallicDefault                  = 0.0;
    }

    const vec2 inBaryCoords = pl.baryCoords;
    const vec3 baryCoords = vec3(1.0f - inBaryCoords.x - inBaryCoords.y, inBaryCoords.x, inBaryCoords.y);

    vec2 texCoords[] = {
        tr.layerTexCoord[ 0 ] * baryCoords,
        tr.layerTexCoord[ 1 ] * baryCoords,
        tr.layerTexCoord[ 2 ] * baryCoords,
        tr.layerTexCoord[ 3 ] * baryCoords,
    };

    h.hitPosition = tr.positions * baryCoords;

    if( ( tr.geometryInstanceFlags & GEOM_INST_FLAG_EXACT_NORMALS ) == 0 )
    {
        h.normal = normalize( tr.normals * baryCoords );
    }
    else
    {
        h.normal = safeNormalize(
            cross( tr.positions[ 1 ] - tr.positions[ 0 ], tr.positions[ 2 ] - tr.positions[ 0 ] ) );

        // always face ray origin
        if( dot( h.normal, h.hitPosition - rayOrigin ) > 0 )
        {
            h.normal *= -1;
        }
    }


#if defined(HITINFO_INL_PRIM)
    // Tracing Ray Differentials, Igehy
    // instead of casting new rays, check intersections on the same triangle
    const vec3 baryCoordsAX = intersectRayTriangle(tr.positions, rayOrigin, rayDirAX);
    const vec3 baryCoordsAY = intersectRayTriangle(tr.positions, rayOrigin, rayDirAY);

    const vec4 viewSpacePosCur   = globalUniform.view     * vec4(h.hitPosition, 1.0);
    const vec4 viewSpacePosPrev  = globalUniform.viewPrev * vec4(tr.prevPositions * baryCoords, 1.0);
    const vec4 viewSpacePosAX    = globalUniform.view     * vec4(tr.positions     * baryCoordsAX, 1.0);
    const vec4 viewSpacePosAY    = globalUniform.view     * vec4(tr.positions     * baryCoordsAY, 1.0);

    const vec4 clipSpacePosCur   = globalUniform.projection     * viewSpacePosCur;
    const vec4 clipSpacePosPrev  = globalUniform.projectionPrev * viewSpacePosPrev;

    const float clipSpaceDepth   = clipSpacePosCur[2];
    const float clipSpaceDepthAX = dot(globalUniform.projection[2], viewSpacePosAX);
    const float clipSpaceDepthAY = dot(globalUniform.projection[2], viewSpacePosAY);

    const vec3 ndcCur            = clipSpacePosCur.xyz  / clipSpacePosCur.w;
    const vec3 ndcPrev           = clipSpacePosPrev.xyz / clipSpacePosPrev.w;

    const vec2 screenSpaceCur    = ndcCur.xy  * 0.5 + 0.5;
    const vec2 screenSpacePrev   = ndcPrev.xy * 0.5 + 0.5;
#endif // HITINFO_INL_PRIM


#if defined(HITINFO_INL_RFL) 
    rayLen = length(h.hitPosition - rayOrigin);
#endif 


#if defined(HITINFO_INL_RFL)
    virtualPosForMotion += viewDir * rayLen;

    const vec4 viewSpacePosCur   = globalUniform.view     * vec4(virtualPosForMotion, 1.0);
    const vec4 viewSpacePosPrev  = globalUniform.viewPrev * vec4(virtualPosForMotion, 1.0);
    const vec4 clipSpacePosCur   = globalUniform.projection     * viewSpacePosCur;
    const vec4 clipSpacePosPrev  = globalUniform.projectionPrev * viewSpacePosPrev;
    const vec3 ndcCur            = clipSpacePosCur.xyz  / clipSpacePosCur.w;
    const vec3 ndcPrev           = clipSpacePosPrev.xyz / clipSpacePosPrev.w;
    const vec2 screenSpaceCur    = ndcCur.xy  * 0.5 + 0.5;
    const vec2 screenSpacePrev   = ndcPrev.xy * 0.5 + 0.5;

    const float clipSpaceDepth   = clipSpacePosCur[2];
#endif // HITINFO_INL_RFL


#if defined(HITINFO_INL_PRIM)
    depthNDC = ndcCur.z;
    depthLinear = length(viewSpacePosCur.xyz);
#endif


#if defined(HITINFO_INL_PRIM) || defined(HITINFO_INL_RFL)
    // difference in screen-space
    motion = (screenSpacePrev - screenSpaceCur);
#endif


#if defined(HITINFO_INL_PRIM)
    motionDepthLinear = length(viewSpacePosPrev.xyz) - depthLinear;
#elif defined(HITINFO_INL_RFL)
    motionDepthLinear = length(viewSpacePosPrev.xyz) - length(viewSpacePosCur.xyz);
#endif 


#if defined(HITINFO_INL_PRIM) 
    // gradient of clip-space depth with respect to clip-space coordinates
    gradDepth = vec2(clipSpaceDepthAX - clipSpaceDepth, clipSpaceDepthAY - clipSpaceDepth);
#elif defined(HITINFO_INL_RFL)
    // don't touch gradDepth for reflections / refractions
#endif


#if defined( HITINFO_INL_PRIM )
    // pixel's footprint in texture space
    const vec2 dTdx[] = {
        ( tr.layerTexCoord[ 0 ] * baryCoordsAX - texCoords[ 0 ] ),
        ( tr.layerTexCoord[ 1 ] * baryCoordsAX - texCoords[ 1 ] ),
        ( tr.layerTexCoord[ 2 ] * baryCoordsAX - texCoords[ 2 ] ),
        ( tr.layerTexCoord[ 3 ] * baryCoordsAX - texCoords[ 3 ] ),
    };

    const vec2 dTdy[] = {
        ( tr.layerTexCoord[ 0 ] * baryCoordsAY - texCoords[ 0 ] ),
        ( tr.layerTexCoord[ 1 ] * baryCoordsAY - texCoords[ 1 ] ),
        ( tr.layerTexCoord[ 2 ] * baryCoordsAY - texCoords[ 2 ] ),
        ( tr.layerTexCoord[ 3 ] * baryCoordsAY - texCoords[ 3 ] ),
    };

    if( tr.parallaxDepth > 0.0 && tr.occlusionRougnessMetallicTexture != MATERIAL_NO_TEXTURE )
    {
        float      cosView;
        const vec2 uvPerDepth =
            getParallaxUvPerDepth( tr, safeNormalize( rayOrigin - h.hitPosition ), cosView );

        texCoords[ 0 ] = applyParallaxOcclusion( tr.occlusionRougnessMetallicTexture,
                                                 texCoords[ 0 ],
                                                 dTdx[ 0 ],
                                                 dTdy[ 0 ],
                                                 uvPerDepth,
                                                 tr.parallaxDepth,
                                                 cosView );
    }

    h.albedo = processAlbedoGrad( tr.geometryInstanceFlags, 
                                  texCoords,
                                  tr.layerColorTextures, 
                                  tr.layerColors, 
                                  dTdx, dTdy );
#endif // HITINFO_INL_PRIM 


#if defined(HITINFO_INL_RFL)
    DerivativeSet derivSet = getTriangleUVDerivativesFromRayCone(tr, h.normal, rayCone, rayDir);

    h.albedo = processAlbedoRayConeDeriv( tr.geometryInstanceFlags,
                                          texCoords,
                                          tr.layerColorTextures,
                                          tr.layerColors,
                                          derivSet );
#endif // HITINFO_INL_RFL


#if defined(HITINFO_INL_INDIR)
    const float viewDist = length(h.hitPosition - globalUniform.cameraPosition.xyz);
    const float hitDistance = length(h.hitPosition - rayOrigin);

    const float lod = getBounceLOD(originRoughness, viewDist, hitDistance, globalUniform.renderWidth, bounceMipBias);

    h.albedo = processAlbedo(tr.geometryInstanceFlags, texCoords, tr.layerColorTextures, tr.layerColors, lod);
#endif // HITINFO_INL_INDIR


    if( tr.occlusionRougnessMetallicTexture != MATERIAL_NO_TEXTURE )
    {
        const vec3 orm =
    #if defined( HITINFO_INL_PRIM )
            getTextureSampleGrad( tr.occlusionRougnessMetallicTexture, texCoords[ 0 ], dTdx[ 0 ], dTdy[ 0 ] ).xyz;
    #elif defined( HITINFO_INL_RFL )
            getTextureSampleDerivSet( tr.occlusionRougnessMetallicTexture, texCoords[ 0 ], derivSet, 0 ).xyz;
    #elif defined( HITINFO_INL_INDIR )
            getTextureSampleLod( tr.occlusionRougnessMetallicTexture, texCoords[ 0 ], lod ).xyz;
    #endif

        h.roughness = orm[ 1 ];
        h.metallic  = orm[ 2 ];

        // explicit material values: scale the texture so its average is the given value
        if( ( tr.pbrOverrideFlags & 1 ) != 0 )
        {
            const float avg = getTextureSampleLod( tr.occlusionRougnessMetallicTexture, vec2( 0.5 ), 20.0 ).g;
            h.roughness     = clamp( tr.roughnessDefault * orm[ 1 ] / max( avg, 0.01 ), 0.0, 1.0 );
        }
        if( ( tr.pbrOverrideFlags & 2 ) != 0 )
        {
            h.metallic = tr.metallicDefault;
        }
    }
    else
    {
        h.roughness = tr.roughnessDefault;
        h.metallic  = tr.metallicDefault;
    }
    h.roughness = max( h.roughness, max( globalUniform.minRoughness, MIN_GGX_ROUGHNESS ) );


    if( tr.emissiveTexture != MATERIAL_NO_TEXTURE )
    {
        emission =
    #if defined( HITINFO_INL_PRIM )
            getTextureSampleGrad( tr.emissiveTexture,
                                  retroTexels() ? retroSharpUv( tr.emissiveTexture, texCoords[ 0 ], max( abs( dTdx[ 0 ] ), abs( dTdy[ 0 ] ) ) )
                                                : texCoords[ 0 ],
                                  dTdx[ 0 ], dTdy[ 0 ] ).rgb;
    #elif defined( HITINFO_INL_RFL )
            getTextureSampleDerivSet( tr.emissiveTexture, texCoords[ 0 ], derivSet, 0 ).rgb;
    #elif defined( HITINFO_INL_INDIR )
            getTextureSampleLod( tr.emissiveTexture, texCoords[ 0 ], lod ).rgb;
    #endif
    }
    else
    {
        emission = h.albedo * tr.emissiveMult;
    }


#if defined(HITINFO_INL_INDIR)
    // ignore precise normals for indirect
#else
    const vec3 geomNormal = h.normal;

    // primary rays: see perturbNormalGrad below
    if (tr.normalTexture != MATERIAL_NO_TEXTURE && !HITINFO_IS_PRIM)
    {
        // slightly less details in normal maps for better denoising
        const float suppressDetails = 1.5;

        vec2 nrm =
    #if defined( HITINFO_INL_PRIM )
            getTextureSampleGrad( tr.normalTexture, texCoords[ 0 ], dTdx[ 0 ] * suppressDetails, dTdy[ 0 ] * suppressDetails )
    #elif defined( HITINFO_INL_RFL )
            getTextureSampleDerivSet( tr.normalTexture, texCoords[ 0 ], derivSet, 0 )
    #endif
            .xy;
        nrm.xy = nrm.xy * 2.0 - vec2( 1.0 );
        // two-channel normal map: reconstruct z
        const float nrmZ = sqrt( clamp( 1.0 - dot( nrm, nrm ), 0.0, 1.0 ) );

        const vec3 bitangent = cross(h.normal, tr.tangent.xyz) * tr.tangent.w;
        const vec3 newNormal = safeNormalize(tr.tangent.xyz * nrm.x + bitangent * nrm.y + h.normal * nrmZ);

        h.normal = safeNormalize(mix(h.normal, newNormal, globalUniform.normalMapStrength));
    }

    // detail material: tiled in world units over the base texture coordinates
    if( tr.detailInvSize > 0.0 && tr.detailStrength > 0.0 )
    {
        const float k        = tr.detailInvSize / max( getUvPerWorldUnit( tr ), 0.000001 );
        const vec2  detailUv = texCoords[ 0 ] * k;

    #if defined( HITINFO_INL_PRIM )
        #define DETAIL_SAMPLE( tex ) getTextureSampleGrad( tex, detailUv, dTdx[ 0 ] * k, dTdy[ 0 ] * k )
    #elif defined( HITINFO_INL_RFL )
        #define DETAIL_SAMPLE( tex ) getTextureSampleDerivU( tex, detailUv, derivSet.u[ 0 ] * k )
    #endif
        // the last mip is the average: any detail texture becomes neutral on average
        #define DETAIL_AVERAGE( tex ) getTextureSampleLod( tex, vec2( 0.5 ), 20.0 )

        const float s = tr.detailStrength;

        if( tr.detailTexture != MATERIAL_NO_TEXTURE )
        {
            const vec3 d   = DETAIL_SAMPLE( tr.detailTexture ).rgb;
            const vec3 avg = max( DETAIL_AVERAGE( tr.detailTexture ).rgb, vec3( 0.01 ) );
            h.albedo       = clamp( h.albedo * mix( vec3( 1.0 ), d / avg, s ), vec3( 0 ), vec3( 1 ) );
        }

        if( tr.detailOrmTexture != MATERIAL_NO_TEXTURE )
        {
            const float r   = DETAIL_SAMPLE( tr.detailOrmTexture ).g;
            const float avg = DETAIL_AVERAGE( tr.detailOrmTexture ).g;
            h.roughness     = clamp( h.roughness + ( r - avg ) * s,
                                 max( globalUniform.minRoughness, MIN_GGX_ROUGHNESS ),
                                 1.0 );
        }

        if( tr.detailNormalTexture != MATERIAL_NO_TEXTURE && !HITINFO_IS_PRIM )
        {
            const vec2 dn        = DETAIL_SAMPLE( tr.detailNormalTexture ).xy * 2.0 - vec2( 1.0 );
            const vec3 bitangent = cross( h.normal, tr.tangent.xyz ) * tr.tangent.w;
            h.normal = safeNormalize( h.normal + ( tr.tangent.xyz * dn.x + bitangent * dn.y ) * s );
        }

        #undef DETAIL_SAMPLE
        #undef DETAIL_AVERAGE
    }

    #if defined( HITINFO_INL_PRIM )
    {
        const float detailK = ( tr.detailInvSize > 0.0 && tr.detailStrength > 0.0 )
                                  ? tr.detailInvSize / max( getUvPerWorldUnit( tr ), 0.000001 )
                                  : 0.0;
        const bool anyNormalMap =
            tr.normalTexture != MATERIAL_NO_TEXTURE ||
            ( detailK > 0.0 && tr.detailNormalTexture != MATERIAL_NO_TEXTURE );

        float      cavity;
        const vec3 bevelNormal = applyEdgeBevel( tr, geomNormal, h.hitPosition, cavity );
        h.normal               = bevelNormal;
        h.albedo *= cavity;

        if( anyNormalMap )
        {
            const vec2 uv = texCoords[ 0 ];
            h.normal = perturbNormalGrad( tr, bevelNormal, uv, dTdx[ 0 ], dTdy[ 0 ], detailK );

            // specular anti-aliasing (Kaplanyan et al. 2016): normal variation within
            // the pixel footprint widens the lobe instead of becoming per-pixel noise
            const vec3  nx = perturbNormalGrad( tr, bevelNormal, uv + dTdx[ 0 ], dTdx[ 0 ], dTdy[ 0 ], detailK );
            const vec3  ny = perturbNormalGrad( tr, bevelNormal, uv + dTdy[ 0 ], dTdx[ 0 ], dTdy[ 0 ], detailK );
            const vec3  dndx     = nx - h.normal;
            const vec3  dndy     = ny - h.normal;
            const float variance = 0.25 * ( dot( dndx, dndx ) + dot( dndy, dndy ) );
            const float kernel   = min( 2.0 * variance, 0.18 );
            h.roughness = sqrt( clamp( h.roughness * h.roughness + kernel, 0.0, 1.0 ) );
        }
        else if( ( globalUniform.retroFlags & RETRO_FLAG_ALBEDO_ONLY ) != 0 )
        {
            h.normal = retroTexelNormal( tr, bevelNormal, texCoords[ 0 ], dTdx[ 0 ], dTdy[ 0 ], h.albedo );
        }
        if( ( globalUniform.debugShowFlags & 2048u ) != 0 )
        {
            // debug: which crease slots a triangle has (with the normals view, 1024)
            float dmin = 1000.0;
            for( int k = 0; k < 2; k++ )
            {
                if( ( tr.bevelFlags & ( 1u << k ) ) == 0 ) continue;
                const vec3 e1 = tr.positions[ 1 ] - tr.positions[ 0 ];
                const vec3 e2 = tr.positions[ 2 ] - tr.positions[ 0 ];
                const vec4 sg = tr.bevelSegments[ k ];
                const vec3 A  = tr.positions[ 0 ] + sg.x * e1 + sg.y * e2;
                const vec3 B  = tr.positions[ 0 ] + sg.z * e1 + sg.w * e2;
                const vec3 AB = B - A;
                const float u = clamp( dot( h.hitPosition - A, AB ) / max( dot( AB, AB ), 0.0001 ), 0.0, 1.0 );
                dmin = min( dmin, length( h.hitPosition - ( A + u * AB ) ) );
            }
            h.normal = normalize( vec3( clamp( 1.0 - dmin / 32.0, 0.0, 1.0 ) * 2.0 - 1.0, tr.bevelFlags != 0 ? 1.0 : -1.0, 0.3 ) );
        }
    }
    #endif
#endif // HITINFO_INL_INDIR

#if defined( HITINFO_INL_CLASSIC_SHADING )
    if( classicShading_PRIM() )
    {
        h.albedo *= (
            unpackUintColor(tr.vertexColors[0]).rgb * baryCoords[0] +
            unpackUintColor(tr.vertexColors[1]).rgb * baryCoords[1] +
            unpackUintColor(tr.vertexColors[2]).rgb * baryCoords[2] 
        );
    }
#endif

#if defined( HITINFO_INL_PRIM )
    // texel-snapped lighting: shade at the texel center of the base texture (magnified texels only);
    // depth and motion were computed from the exact position above
    if( ( globalUniform.retroFlags & RETRO_FLAG_TEXEL_LIGHTING ) != 0 &&
        tr.layerColorTextures[ 0 ] != MATERIAL_NO_TEXTURE )
    {
        const vec2 size = vec2( textureSize( globalTextures[ nonuniformEXT( tr.layerColorTextures[ 0 ] ) ], 0 ) );
        const vec2 foot = max( abs( dTdx[ 0 ] ), abs( dTdy[ 0 ] ) ) * size;
        vec3       dPdu, dPdv;
        if( max( foot.x, foot.y ) < 1.0 && getTriangleUvAxes( tr, dPdu, dPdv ) )
        {
            const vec2 t     = texCoords[ 0 ] * size;
            const vec2 delta = ( ( floor( t ) + 0.5 ) - t ) / size;
            h.hitPosition += dPdu * delta.x + dPdv * delta.y;
        }
    }
#endif

    h.instCustomIndex = instCustomIndex;
    h.geometryInstanceFlags = tr.geometryInstanceFlags;
    h.portalIndex = tr.portalIndex;

    return h;
}

#endif // DESC_SET_TEXTURES
#endif // DESC_SET_GLOBAL_UNIFORM
#endif // DESC_SET_VERTEX_DATA
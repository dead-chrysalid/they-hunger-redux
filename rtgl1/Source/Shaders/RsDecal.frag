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

#version 460

#define FRAMEBUF_IGNORE_ATTACHMENTS
#define DESC_SET_GLOBAL_UNIFORM 0
#define DESC_SET_FRAMEBUFFERS   1
#define DESC_SET_TEXTURES       2
#define DESC_SET_DECALS         3
#include "ShaderCommonGLSLFunc.h"
#include "Random.h"

layout( location = 0 ) flat in uint instanceIndex;

layout( location = 0 ) out vec4 out_albedo;
layout( location = 1 ) out uint out_normal;

void main()
{
    const ivec2 pix = getCheckerboardPix( ivec2( gl_FragCoord.xy ) );

    const ShDecalInstance decal = decalInstances[ instanceIndex ];

    const vec3 worldPosition = texelFetch( framebufSurfacePosition_Sampler, pix, 0 ).xyz;
    const mat4 worldToLocal  = inverse( decal.transform ); // TODO: on CPU
    const vec4 localPosition = worldToLocal * vec4( worldPosition, 1.0 );

    // if not inside [-0.5, 0.5] box
    if( any( greaterThan( abs( localPosition.xyz ), vec3( 0.5 ) ) ) )
    {
        discard;
    }

    // Z points from surface to outside
    const vec2 texCoord = localPosition.xy + 0.5;

    {
        out_albedo = getTextureSample( decal.textureAlbedoAlpha, texCoord );

        // recolored decal: the target color on average, the texture's own detail on top
        if( decal.colorOverride != 0 && decal.textureAlbedoAlpha != MATERIAL_NO_TEXTURE )
        {
            const vec3  lumW   = vec3( 0.2126, 0.7152, 0.0722 );
            // the average of the visible texels only: the transparent ones would darken it and
            // over-brighten sparse decals (footprints)
            const vec4  avgA   = getTextureSampleLod( decal.textureAlbedoAlpha, vec2( 0.5 ), 20.0 );
            const vec3  avg    = avgA.rgb / max( avgA.a, 0.05 );
            const float detail = clamp( dot( out_albedo.rgb, lumW ) / max( dot( avg, lumW ), 0.01 ), 0.3, 1.25 );
            out_albedo.rgb     = clamp( unpackUintColor( decal.colorOverride ).rgb * detail, vec3( 0 ), vec3( 1 ) );
        }
    }

    // liquid: blood pools have a glossy, mirror-like rim (a meniscus that catches highlights)
    // and a duller, satin middle. Distance to the edge comes from a blurred alpha.
    float wetRim = 0.0;
    vec2  wetGrad = vec2( 0.0 );
    if( decal.wetness > 0.0 && out_albedo.a > 0.01 )
    {
        const float lod   = 2.0;
        const float d     = 0.035;
        const float blurC = getTextureSampleLod( decal.textureAlbedoAlpha, texCoord, lod ).a;
        wetGrad = vec2( getTextureSampleLod( decal.textureAlbedoAlpha, texCoord + vec2( d, 0 ), lod ).a -
                            getTextureSampleLod( decal.textureAlbedoAlpha, texCoord - vec2( d, 0 ), lod ).a,
                        getTextureSampleLod( decal.textureAlbedoAlpha, texCoord + vec2( 0, d ), lod ).a -
                            getTextureSampleLod( decal.textureAlbedoAlpha, texCoord - vec2( 0, d ), lod ).a );
        wetRim = out_albedo.a * ( 1.0 - smoothstep( 0.5, 0.92, blurC ) );

        const float film = clamp( out_albedo.a * decal.wetness, 0.0, 1.0 );
        const float rim  = clamp( wetRim * decal.wetness, 0.0, 1.0 );
        vec2 mr = imageLoad( framebufMetallicRoughness, pix ).xy;
        // middle: satin, half mirror; rim: full mirror
        mr.x = mix( mix( mr.x, 0.5, film ), 1.0, rim );
        mr.y = mix( mix( mr.y, 0.3, film ), 0.02, rim );
        imageStore( framebufMetallicRoughness, pix, vec4( mr, 0.0, 0.0 ) );
    }

    if( decal.textureNormal != MATERIAL_NO_TEXTURE )
    {
        const vec3 underlyingNormal = texelFetchNormal( pix );

        mat3 basis = getONB( underlyingNormal );

        vec2 nmap = getTextureSample( decal.textureNormal, texCoord ).xy;
        nmap.xy   = nmap.xy * 2.0 - vec2( 1.0 );

        out_normal =
            encodeNormal( safeNormalize( basis[ 0 ] * nmap.x + basis[ 1 ] * nmap.y + basis[ 2 ] ) );
    }
    else if( wetRim > 0.01 && dot( wetGrad, wetGrad ) > 1e-6 )
    {
        // the rim bulges: tilt the normal outward (down the alpha slope) along the decal's axes
        const vec3 n     = texelFetchNormal( pix );
        const vec3 axisX = normalize( vec3( decal.transform[ 0 ] ) );
        const vec3 axisY = normalize( vec3( decal.transform[ 1 ] ) );
        const vec3 out2d = -( axisX * wetGrad.x + axisY * wetGrad.y );
        out_normal = encodeNormal( safeNormalize( n + out2d * ( 2.5 * wetRim * decal.wetness ) ) );
    }
    else
    {
        out_normal = texelFetchEncNormal( pix );
    }
}
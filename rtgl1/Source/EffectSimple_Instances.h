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

#pragma once

#include "EffectSimple.h"
#include <cstring>
#include "JsonParser.h"

namespace RTGL1
{

struct EffectRadialBlur_PushConst
{
	float directionX;
	float directionY;
};

struct EffectRadialBlur final : public EffectSimple<EffectRadialBlur_PushConst>
{
    RTGL1_EFFECT_SIMPLE_INHERIT_CONSTRUCTOR(EffectRadialBlur, "EffectRadialBlur")

        bool Setup(const CommonnlyUsedEffectArguments &args, const RgPostEffectRadialBlur *params)
    {
        if (params == nullptr)
        {
            return SetupNull();
        }

		return EffectSimple::Setup(args, params->isActive, params->transitionDurationIn, params->transitionDurationOut);
	}

	FramebufferImageIndex Apply( const CommonnlyUsedEffectArguments& args,
		FramebufferImageIndex inputFramebuf )
	{
		GetPush().directionX = 1.0f;
		GetPush().directionY = 0.0f;
		const FramebufferImageIndex horizontal = EffectSimple::Apply( args, inputFramebuf );
		GetPush().directionX = 0.0f;
		GetPush().directionY = 1.0f;
		return EffectSimple::Apply( args, horizontal );
	}
};


// ------------------ //


struct EffectRain_PushConst
{
    float intensity;  // 0..1
    float streakLength; // streak length scale
    float brightness;
    float windX;      // horizontal drift of the drops, units a second
    float windY;
    float splashes;   // 0..1 drops bursting on open ground
    float kind;       // 0 heavy, 1 soft rain, 2 drizzle
    float fall;       // units a second
};

// rain over the upscaled image: streaks at a few depths around the camera, stopped by the scene
// and by roofs (the rain grid in the global uniform); see EfRain.comp
struct EffectRain final : public EffectSimple< EffectRain_PushConst >
{
    RTGL1_EFFECT_SIMPLE_INHERIT_CONSTRUCTOR( EffectRain, "EffectRain" )

    bool Setup( const CommonnlyUsedEffectArguments& args, float rain, float length, float brightness, float windX, float windY,
                float splashes, float kind, float fall )
    {
        GetPush().kind       = kind;
        GetPush().fall       = fall;
        GetPush().intensity  = rain;
        GetPush().streakLength = length;
        GetPush().brightness = brightness;
        GetPush().windX      = windX;
        GetPush().windY      = windY;
        GetPush().splashes   = splashes;
        return EffectSimple::Setup( args, rain > 0.0f, 1.0f, 1.0f );
    }
};

struct EffectVhs_PushConst
{
    float intensity, scanlines, lineCount, noise, noiseEdge, noiseSize, tracking, jitter, distortion,
        chroma, bleed, desaturate, brightness, pulse, seed, blur, headSwitch, dim, dropouts;
    uint32_t trackingPack, vignettePack, centerPack, tearPack; // two halfs each
    float    ringing, flagging, roll, hum;
};
static_assert( sizeof( EffectVhs_PushConst ) + 12 <= 128, "VHS push constants exceed 128 bytes" );

inline uint32_t VhsHalf( float f )
{
    uint32_t x;
    memcpy( &x, &f, 4 );
    const uint32_t sign = ( x >> 16 ) & 0x8000;
    const int      e    = int( ( x >> 23 ) & 0xff ) - 127 + 15;
    if( e <= 0 )
        return sign;
    if( e >= 31 )
        return sign | 0x7c00;
    return sign | ( uint32_t( e ) << 10 ) | ( ( x & 0x7fffff ) >> 13 );
}
inline uint32_t VhsHalf2( float a, float b )
{
    return VhsHalf( a ) | ( VhsHalf( b ) << 16 );
}

struct EffectVhs final : public EffectSimple< EffectVhs_PushConst >
{
    RTGL1_EFFECT_SIMPLE_INHERIT_CONSTRUCTOR( EffectVhs, "EffectVhs" )

    bool Setup( const CommonnlyUsedEffectArguments& args, const RgPostEffectVhs* params )
    {
        if( params == nullptr || !params->isActive || ( params->intensity <= 0.0f && params->dim <= 0.0f ) )
        {
            return SetupNull();
        }
        auto& p          = GetPush();
        p.blur           = params->blur;
        p.headSwitch     = params->headSwitch;
        p.centerPack     = VhsHalf2( params->center, params->centerRadius );
        p.dim            = params->dim;
        p.dropouts       = params->dropouts;
        p.tearPack       = VhsHalf2( params->tear, params->tearSpeed );
        p.ringing        = params->ringing;
        p.flagging       = params->flagging;
        p.roll           = params->roll;
        p.hum            = params->hum;
        p.intensity      = std::clamp( params->intensity, 0.0f, 1.0f );
        p.scanlines      = params->scanlines;
        p.lineCount      = params->lineCount;
        p.noise          = params->noise;
        p.noiseEdge      = params->noiseEdge;
        p.noiseSize      = params->noiseSize;
        p.tracking       = params->tracking;
        p.trackingPack   = VhsHalf2( params->trackingSpeed, params->trackingHeight );
        p.jitter         = params->jitter;
        p.distortion     = params->distortion;
        p.chroma         = params->chroma;
        p.bleed          = params->bleed;
        p.vignettePack   = VhsHalf2( params->vignette, params->vignetteRadius );
        p.desaturate     = params->desaturate;
        p.brightness     = params->brightness;
        p.pulse          = params->pulse;
        p.seed           = params->seed;
        return EffectSimple::Setup( args, true, 0.0f, 0.0f );
    }
};


// ------------------ //


struct EffectHorror_PushConst
{
    float hitAge[ 4 ];
    float hitCode[ 4 ];
    float hitStrength[ 4 ];
    float bloodOpacity, dripSpeed, breathless, exhaustion, danger, dangerRate, heal, healAge, bloodSize, beat;
};

struct EffectHorror final : public EffectSimple< EffectHorror_PushConst >
{
    RTGL1_EFFECT_SIMPLE_INHERIT_CONSTRUCTOR( EffectHorror, "EffectHorror" )

    bool Setup( const CommonnlyUsedEffectArguments& args, const RgPostEffectHorror* params )
    {
        if( params == nullptr || !params->isActive )
        {
            return SetupNull();
        }
        bool any = params->breathless > 0.0f || params->exhaustion > 0.0f || params->danger > 0.0f ||
                   params->heal > 0.0f;
        auto& p = GetPush();
        for( int i = 0; i < 4; i++ )
        {
            p.hitAge[ i ]      = params->hitAge[ i ];
            p.hitCode[ i ]     = params->hitCode[ i ];
            p.hitStrength[ i ] = params->hitStrength[ i ];
            any                = any || ( params->hitAge[ i ] >= 0.0f && params->hitStrength[ i ] > 0.0f );
        }
        if( !any )
        {
            return SetupNull();
        }
        p.bloodOpacity = params->bloodOpacity;
        p.dripSpeed    = params->dripSpeed;
        p.breathless   = params->breathless;
        p.exhaustion   = params->exhaustion;
        p.danger       = params->danger;
        p.dangerRate   = params->dangerRate;
        p.heal         = params->heal;
        p.healAge      = params->healAge;
        p.bloodSize    = params->bloodSize;
        p.beat         = params->beat;
        return EffectSimple::Setup( args, true, 0.0f, 0.0f );
    }
};


// ------------------ //


struct EffectChromaticAberration_PushConst
{
    float intensity;
};

struct EffectChromaticAberration final : public EffectSimple<EffectChromaticAberration_PushConst>
{
    RTGL1_EFFECT_SIMPLE_INHERIT_CONSTRUCTOR(EffectChromaticAberration, "EffectChromaticAberration")

    bool Setup(const CommonnlyUsedEffectArguments &args, const RgPostEffectChromaticAberration *params)
    {
        if (params == nullptr || params->intensity <= 0.0f)
        {
            return SetupNull();
        }

        GetPush().intensity = params->intensity;
        return EffectSimple::Setup(args, params->isActive, params->transitionDurationIn, params->transitionDurationOut);
    }
};


// ------------------ //


struct EffectDepthOfField_PushConst
{
    float focusDistance;
    float focusRange;
    float nearStrength;
    float farStrength;
    float maxBlurPixels;
    float sampleCount;
};

struct EffectDepthOfField final : public EffectSimple< EffectDepthOfField_PushConst >
{
    RTGL1_EFFECT_SIMPLE_INHERIT_CONSTRUCTOR( EffectDepthOfField, "EffectDepthOfField" )

    bool Setup( const CommonnlyUsedEffectArguments& args, const SceneMeta& params )
    {
        const bool enabled = params.dofEnabled.value_or( false );
        const float radius = std::clamp( params.dofMaxBlurPixels.value_or( 12.0f ), 0.0f, 32.0f );
        if( !enabled || radius <= 0.0f ) return SetupNull();

        GetPush().focusDistance =
            std::clamp( params.dofFocusDistance.value_or( 256.0f ), 0.001f, 1000000.0f );
        GetPush().focusRange =
            std::clamp( params.dofFocusRange.value_or( 128.0f ), 0.001f, 1000000.0f );
        GetPush().nearStrength =
            std::clamp( params.dofNearStrength.value_or( 1.0f ), 0.0f, 1.0f );
        GetPush().farStrength =
            std::clamp( params.dofFarStrength.value_or( 1.0f ), 0.0f, 1.0f );
        GetPush().maxBlurPixels = radius;
        GetPush().sampleCount =
            std::clamp( params.dofSampleCount.value_or( 16.0f ), 4.0f, 24.0f );
        return EffectSimple::Setup( args, true, 0.0f, 0.0f );
    }
};


// ------------------ //


struct EffectFilmLook_PushConst
{
    uint32_t colorGradeEnabled;
    uint32_t filmGrainEnabled;
    float saturation;
    float vibrance;
    float temperature;
    float tint;
    float redHueCenter;
    float redHueWidth;
    float redHueSoftness;
    float redHueShift;
    float redSaturation;
    float redExposure;
    float redMinSaturation;
    float redMinLuminance;
    float redMaxLuminance;
    float grainIntensity;
    float grainMean;
    float grainVariance;
    float grainSignalToNoise;
    float grainSize;
    float grainColorAmount;
    float grainAnimationSpeed;
};

struct EffectFilmLook final : public EffectSimple< EffectFilmLook_PushConst >
{
    RTGL1_EFFECT_SIMPLE_INHERIT_CONSTRUCTOR( EffectFilmLook, "EffectFilmLook" )

    bool Setup( const CommonnlyUsedEffectArguments& args, const SceneMeta& params )
    {
        const bool grade = params.colorGradeEnabled.value_or( false );
        const bool grain = params.filmGrainEnabled.value_or( false ) &&
                           params.filmGrainIntensity.value_or( 0.5f ) > 0.0f;
        if( !grade && !grain ) return SetupNull();

        auto& p = GetPush();
        p.colorGradeEnabled = grade;
        p.filmGrainEnabled = grain;
        p.saturation = std::clamp( params.colorGradeSaturation.value_or( 0.0f ), -1.0f, 1.0f );
        p.vibrance = std::clamp( params.colorGradeVibrance.value_or( 0.0f ), -1.0f, 1.0f );
        p.temperature = std::clamp( params.colorGradeTemperature.value_or( 0.0f ), -1.0f, 1.0f );
        p.tint = std::clamp( params.colorGradeTint.value_or( 0.0f ), -1.0f, 1.0f );
        p.redHueCenter = params.colorGradeRedHueCenter.value_or( 0.0f ) / 360.0f;
        p.redHueWidth = std::clamp( params.colorGradeRedHueWidth.value_or( 8.0f ), 0.0f, 180.0f ) / 360.0f;
        p.redHueSoftness = std::clamp( params.colorGradeRedHueSoftness.value_or( 12.0f ), 0.0f, 180.0f ) / 360.0f;
        p.redHueShift = std::clamp( params.colorGradeRedHueShift.value_or( 0.0f ), -180.0f, 180.0f ) / 360.0f;
        p.redSaturation = std::clamp( params.colorGradeRedSaturation.value_or( 0.0f ), -1.0f, 2.0f );
        p.redExposure = std::clamp( params.colorGradeRedExposure.value_or( 0.0f ), -4.0f, 4.0f );
        p.redMinSaturation = std::clamp( params.colorGradeRedMinSaturation.value_or( 0.25f ), 0.0f, 1.0f );
        p.redMinLuminance = std::clamp( params.colorGradeRedMinLuminance.value_or( 0.0f ), 0.0f, 1.0f );
        p.redMaxLuminance = std::clamp( params.colorGradeRedMaxLuminance.value_or( 1.0f ), 0.0f, 1.0f );
        if( p.redMinLuminance > p.redMaxLuminance )
            std::swap( p.redMinLuminance, p.redMaxLuminance );
        p.grainIntensity = std::clamp( params.filmGrainIntensity.value_or( 0.5f ), 0.0f, 1.0f );
        p.grainMean = std::clamp( params.filmGrainMean.value_or( 0.5f ), 0.0f, 1.0f );
        p.grainVariance = std::clamp( params.filmGrainVariance.value_or( 0.5f ), 0.0f, 1.0f );
        p.grainSignalToNoise = std::clamp( params.filmGrainSignalToNoise.value_or( 6.0f ), 0.0f, 16.0f );
        p.grainSize = std::clamp( params.filmGrainSize.value_or( 1.0f ), 0.5f, 8.0f );
        p.grainColorAmount = std::clamp( params.filmGrainColorAmount.value_or( 0.0f ), 0.0f, 1.0f );
        p.grainAnimationSpeed = std::clamp( params.filmGrainAnimationSpeed.value_or( 1.0f ), 0.0f, 4.0f );
        return EffectSimple::Setup( args, true, 0.0f, 0.0f );
    }
};


// ------------------ //


// Display-space part of the film look: params are in the global uniform (look*).
struct EffectRetroLook_PushConst
{
    uint32_t unused;
};

struct EffectRetroLook final : public EffectSimple< EffectRetroLook_PushConst >
{
    RTGL1_EFFECT_SIMPLE_INHERIT_CONSTRUCTOR( EffectRetroLook, "EffectRetroLook" )

    bool Setup( const CommonnlyUsedEffectArguments& args,
                const RgDrawFrameTonemappingParams::RgLookParams& look )
    {
        const bool any = look.enable &&
                         ( look.blackLift > 0 || look.whiteClip < 1 || look.fade > 0 ||
                           look.vignette > 0 || look.posterize > 0 || look.grain > 0 ||
                           look.weave > 0 || look.flicker > 0 );
        if( !any ) return SetupNull();
        return EffectSimple::Setup( args, true, 0.0f, 0.0f );
    }
};


// ------------------ //


struct EffectInverseBW_PushConst
{
    uint32_t preserveRed;
};

struct EffectInverseBW final : public EffectSimple<EffectInverseBW_PushConst>
{
    RTGL1_EFFECT_SIMPLE_INHERIT_CONSTRUCTOR(EffectInverseBW, "EffectInverseBW")

    bool Setup(const CommonnlyUsedEffectArguments &args, const RgPostEffectInverseBlackAndWhite *params)
    {
        if (params == nullptr)
        {
            return SetupNull();
        }

        GetPush().preserveRed = params->preserveRed;
        return EffectSimple::Setup(args, params->isActive, params->transitionDurationIn, params->transitionDurationOut);
    }
};


// ------------------ //


struct EffectDistortedSides_PushConst
{};

struct EffectDistortedSides final : public EffectSimple<EffectDistortedSides_PushConst>
{
    RTGL1_EFFECT_SIMPLE_INHERIT_CONSTRUCTOR(EffectDistortedSides, "EffectDistortedSides")

    bool Setup(const CommonnlyUsedEffectArguments &args, const RgPostEffectDistortedSides *params)
    {
        if (params == nullptr)
        {
            return SetupNull();
        }

        return EffectSimple::Setup(args, params->isActive, params->transitionDurationIn, params->transitionDurationOut);
    }
};


// ------------------ //


struct EffectColorTint_PushConst
{
    float intensity;
    float r, g, b;
};

struct EffectColorTint final : public EffectSimple<EffectColorTint_PushConst>
{
    RTGL1_EFFECT_SIMPLE_INHERIT_CONSTRUCTOR(EffectColorTint, "EffectColorTint")

    bool Setup(const CommonnlyUsedEffectArguments &args, const RgPostEffectColorTint *params)
    {
        if (params == nullptr)
        {
            return SetupNull();
        }

        GetPush().intensity = params->intensity;
        GetPush().r = params->color.data[0];
        GetPush().g = params->color.data[1];
        GetPush().b = params->color.data[2];
        return EffectSimple::Setup(args, params->isActive, params->transitionDurationIn, params->transitionDurationOut);
    }
};


// ------------------ //


struct EffectTeleport_PushConst
{
};

struct EffectTeleport final : public EffectSimple< EffectTeleport_PushConst >
{
    RTGL1_EFFECT_SIMPLE_INHERIT_CONSTRUCTOR(EffectTeleport, "EffectTeleport")

    bool Setup(const CommonnlyUsedEffectArguments &args, const RgPostEffectTeleport *params)
    {
        if (params == nullptr)
        {
            return SetupNull();
        }
        
        return EffectSimple::Setup(args, params->isActive, params->transitionDurationIn, params->transitionDurationOut);
    }
};


// ------------------ //


struct EffectHueShift_PushConst
{};

struct EffectHueShift final : public EffectSimple<EffectHueShift_PushConst>
{
    RTGL1_EFFECT_SIMPLE_INHERIT_CONSTRUCTOR(EffectHueShift, "EffectHueShift")

        bool Setup(const CommonnlyUsedEffectArguments &args, const RgPostEffectHueShift *params)
    {
        if (params == nullptr)
        {
            return SetupNull();
        }

        return EffectSimple::Setup(args, params->isActive, params->transitionDurationIn, params->transitionDurationOut);
    }
};


// ------------------ //


struct EffectCRT_PushConst
{};

struct EffectCrtDemodulateEncode final : public EffectSimple<EffectCRT_PushConst>
{
    RTGL1_EFFECT_SIMPLE_INHERIT_CONSTRUCTOR(EffectCrtDemodulateEncode, "EffectCrtDemodulateEncode")

    bool Setup(const CommonnlyUsedEffectArguments &args)
    {
        return EffectSimple::Setup(args, true, 0, 0);
    }
};

struct EffectCrtDecode final : public EffectSimple<EffectCRT_PushConst>
{
    RTGL1_EFFECT_SIMPLE_INHERIT_CONSTRUCTOR(EffectCrtDecode, "EffectCrtDecode")

    bool Setup(const CommonnlyUsedEffectArguments &args)
    {
        return EffectSimple::Setup(args, true, 0, 0);
    }
};


// ------------------ //


struct EffectWaves_PushConst
{
    float amplitude;
    float speed;
    float multX;
};

struct EffectWaves final : public EffectSimple<EffectWaves_PushConst>
{
    RTGL1_EFFECT_SIMPLE_INHERIT_CONSTRUCTOR(EffectWaves, "EffectWaves")

    bool Setup(const CommonnlyUsedEffectArguments &args, const RgPostEffectWaves *params)
    {
        if (params == nullptr || params->amplitude <= 0.0f)
        {
            return SetupNull();
        }

        GetPush() = EffectWaves_PushConst{
            .amplitude = params->amplitude,
            .speed = params->speed,
            .multX = params->xMultiplier,
        };

        return EffectSimple::Setup(args, params->isActive, params->transitionDurationIn, params->transitionDurationOut);
    }
};

}

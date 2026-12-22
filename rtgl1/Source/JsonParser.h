// Copyright (c) 2020-2021 Sultim Tsyrendashiev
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

#include "Common.h"

#include <array>
#include <filesystem>
#include <string>
#include <optional>
#include <vector>

namespace RTGL1
{

struct LibraryConfig
{
    constexpr static int Version{ 0 };
    constexpr static int RequiredVersion{ 0 };

    bool developerMode    = false;
    bool developerWindow  = true;
    bool vulkanValidation = false;
    bool dlssValidation   = false;
    bool fpsMonitor       = false;
};



// Authored texture values. Optional fields are important: absence means
// "inherit" for a per-map entry and "renderer default" for a global entry.
struct TextureMetaConfig
{
    constexpr static int Version{ 0 };
    constexpr static int RequiredVersion{ 0 };

    std::string textureName = {};

    std::optional< bool > forceIgnore;
    std::optional< bool > forceIgnoreIfRasterized;

    std::optional< bool > forceAlphaTest;
    std::optional< bool > forceTranslucent;
    std::optional< bool > forceOpaque;

    std::optional< bool > forceGenerateNormals;
    std::optional< bool > forceExactNormals;

    std::optional< bool > isMirror;
    std::optional< bool > isWater;
    std::optional< bool > isWaterIfTranslucent;
    std::optional< bool > isGlass;
    std::optional< bool > isGlassIfTranslucent;
    std::optional< bool > isAcid;

    std::optional< bool > isGlassIfSmooth;
    std::optional< bool > isMirrorIfSmooth;

    std::optional< bool > isThinMedia;

    std::optional< float > metallicDefault;
    std::optional< float > roughnessDefault;
    std::optional< float > emissiveMult;

    std::optional< float >                    attachedLightIntensity;
    std::optional< std::array< uint8_t, 3 > > attachedLightColor;
    std::optional< bool >                     attachedLightEvenOnDynamic;

    // "@name" entry whose fields apply before this entry's own
    std::optional< std::string > preset;
    // world units; height is in the alpha channel of the _orm texture (1 - top, 0 - deepest)
    std::optional< float > parallaxDepth;
    // material (e.g. "detail/concrete") whose albedo / _orm / _n are tiled over the surface
    std::optional< std::string > detailMaterial;
    // world units per detail tile
    std::optional< float > detailSize;
    std::optional< float > detailStrength;
    // static map geometry: faces sharing a vertex position within this angle (degrees)
    // get a smooth normal there; 0 - flat
    std::optional< float > smoothNormalsAngle;
    // keep _orm / _n maps in the retro (albedo-only) look
    std::optional< bool > retroKeepPbr;
    // retro look: keep only the parallax (the _orm height); normal map and roughness stay retro
    std::optional< bool > retroParallax;
};

struct TextureMeta
{
    bool forceIgnore             = false;
    bool forceIgnoreIfRasterized = false;
    bool forceAlphaTest          = false;
    bool forceTranslucent        = false;
    bool forceOpaque             = false;
    bool forceGenerateNormals    = false;
    bool forceExactNormals       = false;
    bool isMirror                = false;
    bool isWater                 = false;
    bool isWaterIfTranslucent    = false;
    bool isGlass                 = false;
    bool isGlassIfTranslucent    = false;
    bool isAcid                  = false;
    bool isGlassIfSmooth         = false;
    bool isMirrorIfSmooth        = false;
    bool isThinMedia             = false;
    float metallicDefault        = 0.0f;
    float roughnessDefault       = 1.0f;
    float emissiveMult           = 0.0f;
    float attachedLightIntensity = 0.0f;
    std::array< uint8_t, 3 > attachedLightColor{ { 255, 255, 255 } };
    bool attachedLightEvenOnDynamic = false;
    std::string preset;
    float parallaxDepth  = 0.0f;
    std::string detailMaterial;
    float detailSize     = 32.0f;
    float detailStrength = 1.0f;
    float smoothNormalsAngle = 40.0f;
    bool  retroKeepPbr       = false;
    bool  retroParallax      = false;
    // true, if any applied entry (or its preset) sets the value explicitly
    bool metallicExplicit  = false;
    bool roughnessExplicit = false;
};

struct TextureMetaArray
{
    constexpr static int Version{ 0 };
    constexpr static int RequiredVersion{ 0 };

    std::vector< TextureMetaConfig > array;
};



struct SceneMeta
{
    constexpr static int Version{ 0 };
    constexpr static int RequiredVersion{ 0 };

    std::string sceneName = {};

    std::optional< float > sky;
    std::optional< std::array< float, 3 > > forceSkyPlainColor;

    std::optional< float > scatter;
    std::optional< float > volumeFar;
    std::optional< float > volumeAssymetry;
    std::optional< float > volumeLightMultiplier;

    std::optional< std::array< float, 3 > > volumeAmbient;
    std::optional< std::array< float, 3 > > volumeUnderwaterColor;

    std::optional< bool > tonemapDisableEyeAdaptation;
    std::optional< float > tonemapEv100Min;
    std::optional< float > tonemapEv100Max;
    std::optional< float > tonemapWhitePoint;
    std::optional< std::array< float, 3 > > tonemapSaturation;
    std::optional< std::array< float, 3 > > tonemapCrosstalk;

    std::optional< float > bloomIntensity;
    std::optional< float > bloomInputThreshold;
    std::optional< float > bloomEmissionMultiplier;
    std::optional< float > bloomLensDirtIntensity;

    std::optional< bool > colorGradeEnabled;
    std::optional< float > colorGradeSaturation;
    std::optional< float > colorGradeVibrance;
    std::optional< float > colorGradeTemperature;
    std::optional< float > colorGradeTint;
    std::optional< float > colorGradeRedHueCenter;
    std::optional< float > colorGradeRedHueWidth;
    std::optional< float > colorGradeRedHueSoftness;
    std::optional< float > colorGradeRedHueShift;
    std::optional< float > colorGradeRedSaturation;
    std::optional< float > colorGradeRedExposure;
    std::optional< float > colorGradeRedMinSaturation;
    std::optional< float > colorGradeRedMinLuminance;
    std::optional< float > colorGradeRedMaxLuminance;

    std::optional< bool > filmGrainEnabled;
    std::optional< float > filmGrainIntensity;
    std::optional< float > filmGrainMean;
    std::optional< float > filmGrainVariance;
    std::optional< float > filmGrainSignalToNoise;
    std::optional< float > filmGrainSize;
    std::optional< float > filmGrainColorAmount;
    std::optional< float > filmGrainAnimationSpeed;

    std::optional< bool > dofEnabled;
    std::optional< float > dofFocusDistance;
    std::optional< float > dofFocusRange;
    std::optional< float > dofNearStrength;
    std::optional< float > dofFarStrength;
    std::optional< float > dofMaxBlurPixels;
    std::optional< float > dofSampleCount;

    std::optional< float > chromaticAberrationIntensity;

    // how much emissive surfaces light the baked lightmap directly (hybrid renderer)
    std::optional< float > lightmapEmission;
};

struct SceneMetaArray
{
    constexpr static int Version{ 0 };
    constexpr static int RequiredVersion{ 0 };

    std::optional< SceneMeta > defaults;
    std::vector< SceneMeta > array;
};



struct EditorAtmosphere
{
    std::optional< float > sky;
    std::optional< std::array< float, 3 > > forceSkyPlainColor;

    std::optional< float > scatter;
    std::optional< float > volumeFar;
    std::optional< float > volumeAssymetry;
    std::optional< float > volumeLightMultiplier;

    std::optional< std::array< float, 3 > > volumeAmbient;
    std::optional< std::array< float, 3 > > volumeUnderwaterColor;
};



struct PrimitiveExtraInfo
{
    int isGlass         = 0;
    int isMirror        = 0;
    int isWater         = 0;
    int isSkyVisibility = 0;
    int isAcid          = 0;
    int isThinMedia     = 0;
};

struct EditorGltfLight
{
    std::string rt_editor_id;
    std::string name;
    std::string type;
    std::array< float, 3 > position{ 0, 0, 0 };
    std::array< float, 3 > direction{ 0, 0, -1 };
    std::array< uint8_t, 3 > color{ 255, 255, 255 };
    float intensity{ 100.0f };
    float innerConeAngle{ 0.0f };
    float outerConeAngle{ 0.7853982f };
    float rt_source_radius{ 0.05f };
    float rt_angular_diameter_degrees{ 0.5f };
    int lightstyle{ 0 };
    bool isVolumetric{ false };
    // 1: fill light, -1: never, 0: auto (by distance from geometry)
    int ambient{ 0 };
};

struct EditorGltfData
{
    bool rt_suppress_original_lights{ false };
    std::vector< EditorGltfLight > rt_editor_lights;
};



namespace json_parser
{
    namespace detail
    {
        auto ReadTextureMetaArray( const std::filesystem::path& path )
            -> std::optional< TextureMetaArray >;

        auto ReadSceneMetaArray( const std::filesystem::path& path )
            -> std::optional< SceneMetaArray >;

        auto ReadLibraryConfig( const std::filesystem::path& path )
            -> std::optional< LibraryConfig >;

        auto ReadLightExtraInfo( const std::string_view& data ) -> RgLightExtraInfo;

        auto ReadPrimitiveExtraInfo( const std::string_view& data ) -> PrimitiveExtraInfo;

        auto ReadEditorGltfData( const std::filesystem::path& path )
            -> std::optional< EditorGltfData >;
    }



    template< typename T >
    auto ReadFileAs( const std::filesystem::path& path ) = delete;

    template<>
    inline auto ReadFileAs< TextureMetaArray >( const std::filesystem::path& path )
    {
        return detail::ReadTextureMetaArray( path );
    }

    template<>
    inline auto ReadFileAs< SceneMetaArray >( const std::filesystem::path& path )
    {
        return detail::ReadSceneMetaArray( path );
    }

    template<>
    inline auto ReadFileAs< LibraryConfig >( const std::filesystem::path& path )
    {
        return detail::ReadLibraryConfig( path );
    }



    template< typename T >
    auto ReadStringAs( const std::string_view& str ) = delete;

    template<>
    inline auto ReadStringAs< RgLightExtraInfo >( const std::string_view& data )
    {
        return detail::ReadLightExtraInfo( data );
    }

    template<>
    inline auto ReadStringAs< PrimitiveExtraInfo >( const std::string_view& data )
    {
        return detail::ReadPrimitiveExtraInfo( data );
    }



    std::string MakeJsonString( const RgLightExtraInfo& info );
    std::string MakeEditorLightClipboard( const EditorGltfLight& light );
    auto ReadEditorLightClipboard( std::string_view data )
        -> std::optional< EditorGltfLight >;
    std::string MakeEditorAtmosphereClipboard( const EditorAtmosphere& atmosphere );
    auto ReadEditorAtmosphereClipboard( std::string_view data )
        -> std::optional< EditorAtmosphere >;

    inline auto ReadEditorGltf( const std::filesystem::path& path )
    {
        return detail::ReadEditorGltfData( path );
    }
}

}

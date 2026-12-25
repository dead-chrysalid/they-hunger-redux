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

#include "JsonParser.h"
#include "Vegetation.h"
#include "SkyPresets.h"

#include "Common.h"

#include <glaze/glaze.hpp>
#include <glaze/api/impl.hpp>
#include <glaze/api/std/deque.hpp>
#include <glaze/api/std/unordered_set.hpp>
#include <glaze/api/std/span.hpp>
#include <glaze/file/file_ops.hpp>

#include <filesystem>
#include <fstream>
#include <cctype>
#include <optional>


// clang-format off
#define JSON_TYPE( Type )                           \
template<>                                          \
struct glz::meta< Type >                            \
{                                                   \
    using T = Type;                                 \
    static constexpr std::string_view name = #Type; \
    static constexpr auto value = glz::object(   

#define JSON_TYPE_END                         ); }
// clang-format on



struct Version
{
    int version = -1;
};
// clang-format off
JSON_TYPE( Version )

    "version", &T::version

JSON_TYPE_END;
// clang-format on



namespace
{
// The pinned Glaze version can propagate an enclosing array's whitespace state
// into object members. It then rejects otherwise valid whitespace (or JSONC
// comments) between ':' and a member value. Normalize only the in-memory parse
// copy; the token-aware editor document still preserves the original bytes.
std::string NormalizeObjectValueSpacing( std::string_view input )
{
    std::string result;
    result.reserve( input.size() );
    bool inString = false;
    bool escaped = false;
    bool inLineComment = false;
    bool inBlockComment = false;

    for( size_t i = 0; i < input.size(); )
    {
        const char c = input[ i ];
        result.push_back( c );
        ++i;

        if( inLineComment )
        {
            inLineComment = c != '\n';
            continue;
        }
        if( inBlockComment )
        {
            if( c == '*' && i < input.size() && input[ i ] == '/' )
            {
                result.push_back( input[ i++ ] );
                inBlockComment = false;
            }
            continue;
        }
        if( inString )
        {
            if( escaped )
                escaped = false;
            else if( c == '\\' )
                escaped = true;
            else if( c == '"' )
                inString = false;
            continue;
        }

        if( c == '"' )
        {
            inString = true;
            continue;
        }
        if( c == '/' && i < input.size() && input[ i ] == '/' )
        {
            result.push_back( input[ i++ ] );
            inLineComment = true;
            continue;
        }
        if( c == '/' && i < input.size() && input[ i ] == '*' )
        {
            result.push_back( input[ i++ ] );
            inBlockComment = true;
            continue;
        }
        if( c != ':' )
            continue;

        for( ;; )
        {
            while( i < input.size() && std::isspace( static_cast< unsigned char >( input[ i ] ) ) )
                ++i;

            if( i + 1 < input.size() && input[ i ] == '/' && input[ i + 1 ] == '/' )
            {
                i += 2;
                while( i < input.size() && input[ i ] != '\n' )
                    ++i;
                continue;
            }
            if( i + 1 < input.size() && input[ i ] == '/' && input[ i + 1 ] == '*' )
            {
                i += 2;
                while( i + 1 < input.size() && !( input[ i ] == '*' && input[ i + 1 ] == '/' ) )
                    ++i;
                i = std::min( i + 2, input.size() );
                continue;
            }
            break;
        }
    }

    return result;
}

template< typename T, bool NoException = false >
T ReadJson( const std::string& buffer )
{
    constexpr auto options = glz::opts{
        .error_on_unknown_keys = false,
        .no_except             = NoException,
    };

    T value{};
    glz::read< options >( value, buffer );

    return value;
};

template< typename T >
    requires( T::Version,
              std::is_same_v< decltype( T::Version ), const int >,
              T::RequiredVersion,
              std::is_same_v< decltype( T::RequiredVersion ), const int > )
std::optional< T > LoadFileAs( const std::filesystem::path& path )
{
    if( !std::filesystem::exists( path ) )
    {
        return std::nullopt;
    }

    std::stringstream buffer;
    {
        std::ifstream file( path );

        if( file.is_open() )
        {
            buffer << file.rdbuf();
        }
        else
        {
            return std::nullopt;
        }
    }

    using namespace RTGL1;

    try
    {
        const std::string normalized = NormalizeObjectValueSpacing( buffer.str() );
        auto [ version ] = ReadJson< Version, true >( normalized );

        if( version < 0 )
        {
            debug::Warning(
                "Json read fail on {}: Invalid version, or \"version\" field is not set",
                path.string() );
            return std::nullopt;
        }

        if( version < T::RequiredVersion )
        {
            debug::Warning( "Json data is too old {}: Minimum version is {}, but got {}",
                            path.string(),
                            T::RequiredVersion,
                            version );
            return std::nullopt;
        }

        return ReadJson< T >( normalized );
    }
    catch( std::exception& e )
    {
        debug::Warning( "Json read fail on {}:\n{}", path.string(), e.what() );
        return std::nullopt;
    }
}

}



// clang-format off
JSON_TYPE( RTGL1::TextureMetaConfig )
      "textureName", &T::textureName
    , "forceIgnore", &T::forceIgnore
    , "forceIgnoreIfRasterized", &T::forceIgnoreIfRasterized
    , "forceAlphaTest", &T::forceAlphaTest
    , "forceTranslucent", &T::forceTranslucent
    , "forceOpaque", &T::forceOpaque
    , "forceGenerateNormals", &T::forceGenerateNormals
    , "forceExactNormals", &T::forceExactNormals
    , "isMirror", &T::isMirror
    , "isWater", &T::isWater
    , "isWaterIfTranslucent", &T::isWaterIfTranslucent
    , "isGlass", &T::isGlass
    , "isGlassIfTranslucent", &T::isGlassIfTranslucent
    , "isAcid", &T::isAcid
    , "isGlassIfSmooth", &T::isGlassIfSmooth
    , "isMirrorIfSmooth", &T::isMirrorIfSmooth
    , "isThinMedia", &T::isThinMedia
    , "metallicDefault", &T::metallicDefault
    , "roughnessDefault", &T::roughnessDefault
    , "emissiveMult", &T::emissiveMult
    , "lightIntensity", &T::attachedLightIntensity
    , "lightColor", &T::attachedLightColor
    , "lightEvenOnDynamic", &T::attachedLightEvenOnDynamic
    , "preset", &T::preset
    , "parallaxDepth", &T::parallaxDepth
    , "detailMaterial", &T::detailMaterial
    , "detailSize", &T::detailSize
    , "detailStrength", &T::detailStrength
    , "smoothNormalsAngle", &T::smoothNormalsAngle
    , "retroKeepPbr", &T::retroKeepPbr
    , "retroParallax", &T::retroParallax
JSON_TYPE_END;
JSON_TYPE( RTGL1::TextureMetaArray )
    "array", &T::array
JSON_TYPE_END;
// clang-format on

auto RTGL1::json_parser::detail::ReadTextureMetaArray( const std::filesystem::path& path )
    -> std::optional< TextureMetaArray >
{
    return LoadFileAs< TextureMetaArray >( path );
}



// clang-format off
JSON_TYPE( RTGL1::SceneMeta )
      "sceneName", &T::sceneName
    , "sky", &T::sky
    , "forceSkyPlainColor", &T::forceSkyPlainColor
    , "scatter", &T::scatter
    , "volumeFar", &T::volumeFar
    , "volumeAssymetry", &T::volumeAssymetry
    , "volumeLightMultiplier", &T::volumeLightMultiplier
    , "volumeAmbient", &T::volumeAmbient
    , "volumeUnderwaterColor", &T::volumeUnderwaterColor
    , "tonemapDisableEyeAdaptation", &T::tonemapDisableEyeAdaptation
    , "tonemapEv100Min", &T::tonemapEv100Min
    , "tonemapEv100Max", &T::tonemapEv100Max
    , "tonemapWhitePoint", &T::tonemapWhitePoint
    , "tonemapSaturation", &T::tonemapSaturation
    , "tonemapCrosstalk", &T::tonemapCrosstalk
    , "bloomIntensity", &T::bloomIntensity
    , "bloomInputThreshold", &T::bloomInputThreshold
    , "bloomEmissionMultiplier", &T::bloomEmissionMultiplier
    , "bloomLensDirtIntensity", &T::bloomLensDirtIntensity
    , "colorGradeEnabled", &T::colorGradeEnabled
    , "colorGradeSaturation", &T::colorGradeSaturation
    , "colorGradeVibrance", &T::colorGradeVibrance
    , "colorGradeTemperature", &T::colorGradeTemperature
    , "colorGradeTint", &T::colorGradeTint
    , "colorGradeRedHueCenter", &T::colorGradeRedHueCenter
    , "colorGradeRedHueWidth", &T::colorGradeRedHueWidth
    , "colorGradeRedHueSoftness", &T::colorGradeRedHueSoftness
    , "colorGradeRedHueShift", &T::colorGradeRedHueShift
    , "colorGradeRedSaturation", &T::colorGradeRedSaturation
    , "colorGradeRedExposure", &T::colorGradeRedExposure
    , "colorGradeRedMinSaturation", &T::colorGradeRedMinSaturation
    , "colorGradeRedMinLuminance", &T::colorGradeRedMinLuminance
    , "colorGradeRedMaxLuminance", &T::colorGradeRedMaxLuminance
    , "filmGrainEnabled", &T::filmGrainEnabled
    , "filmGrainIntensity", &T::filmGrainIntensity
    , "filmGrainMean", &T::filmGrainMean
    , "filmGrainVariance", &T::filmGrainVariance
    , "filmGrainSignalToNoise", &T::filmGrainSignalToNoise
    , "filmGrainSize", &T::filmGrainSize
    , "filmGrainColorAmount", &T::filmGrainColorAmount
    , "filmGrainAnimationSpeed", &T::filmGrainAnimationSpeed
    , "dofEnabled", &T::dofEnabled
    , "dofFocusDistance", &T::dofFocusDistance
    , "dofFocusRange", &T::dofFocusRange
    , "dofNearStrength", &T::dofNearStrength
    , "dofFarStrength", &T::dofFarStrength
    , "dofMaxBlurPixels", &T::dofMaxBlurPixels
    , "dofSampleCount", &T::dofSampleCount
    , "chromaticAberrationIntensity", &T::chromaticAberrationIntensity
    , "lightmapEmission", &T::lightmapEmission
JSON_TYPE_END;
JSON_TYPE( RTGL1::SceneMetaArray )
      "defaults", &T::defaults
    , "array", &T::array
JSON_TYPE_END;
JSON_TYPE( RTGL1::EditorAtmosphere )
      "sky", &T::sky
    , "forceSkyPlainColor", &T::forceSkyPlainColor
    , "scatter", &T::scatter
    , "volumeFar", &T::volumeFar
    , "volumeAssymetry", &T::volumeAssymetry
    , "volumeLightMultiplier", &T::volumeLightMultiplier
    , "volumeAmbient", &T::volumeAmbient
    , "volumeUnderwaterColor", &T::volumeUnderwaterColor
JSON_TYPE_END;
// clang-format on

// clang-format off
JSON_TYPE( RTGL1::VegetationGrassMaterial )
      "texture", &T::texture
    , "density", &T::density
    , "height", &T::height
JSON_TYPE_END;
JSON_TYPE( RTGL1::VegetationModelRef )
      "model", &T::model
    , "weight", &T::weight
    , "scaleMin", &T::scaleMin
    , "scaleMax", &T::scaleMax
JSON_TYPE_END;
JSON_TYPE( RTGL1::VegetationModelSet )
      "name", &T::name
    , "models", &T::models
JSON_TYPE_END;
JSON_TYPE( RTGL1::VegetationMapSettings )
      "map", &T::map
    , "grass", &T::grass
    , "grassDensity", &T::grassDensity
    , "grassHeight", &T::grassHeight
    , "grassCoverage", &T::grassCoverage
    , "forest", &T::forest
    , "trees", &T::trees
    , "treeStyle", &T::treeStyle
    , "treeSet", &T::treeSet
    , "forestSet", &T::forestSet
    , "forestSpacing", &T::forestSpacing
    , "forestFrom", &T::forestFrom
JSON_TYPE_END;
JSON_TYPE( RTGL1::VegetationConfig )
      "grass", &T::grass
    , "grassWind", &T::grassWind
    , "grassWindChunk", &T::grassWindChunk
    , "grassWindRadius", &T::grassWindRadius
    , "grassDensity", &T::grassDensity
    , "grassHeight", &T::grassHeight
    , "grassCoverage", &T::grassCoverage
    , "grassNoiseScale", &T::grassNoiseScale
    , "grassMaxBlades", &T::grassMaxBlades
    , "forest", &T::forest
    , "forestTextures", &T::forestTextures
    , "forestDepth", &T::forestDepth
    , "forestSpacing", &T::forestSpacing
    , "forestHeight", &T::forestHeight
    , "forestFoliageTextures", &T::forestFoliageTextures
    , "forestHideWalls", &T::forestHideWalls
    , "forestWallCard", &T::forestWallCard
    , "forestWallCardProfile", &T::forestWallCardProfile
    , "forestWallTextures", &T::forestWallTextures
    , "forestBarkTextures", &T::forestBarkTextures
    , "trees", &T::trees
    , "treeHeight", &T::treeHeight
    , "treeStyle", &T::treeStyle
    , "modelSets", &T::modelSets
    , "treeSet", &T::treeSet
    , "forestSet", &T::forestSet
    , "treeVariant", &T::treeVariant
    , "treeShadowVariant", &T::treeShadowVariant
    , "editorSets", &T::editorSets
    , "forestVariant", &T::forestVariant
    , "treeSnap", &T::treeSnap
    , "treeMinSpacing", &T::treeMinSpacing
    , "modelVertexBudget", &T::modelVertexBudget
    , "forestModelRows", &T::forestModelRows
    , "forestOffset", &T::forestOffset
    , "forestClumps", &T::forestClumps
    , "forestClumpSize", &T::forestClumpSize
    , "grassMaterials", &T::grassMaterials
    , "maps", &T::maps
JSON_TYPE_END;
JSON_TYPE( RTGL1::VegetationForestWall )
      "p", &T::p
    , "n", &T::n
    , "noBand", &T::noBand
    , "st", &T::st
    , "model", &T::model
    , "heightScale", &T::heightScale
JSON_TYPE_END;
JSON_TYPE( RTGL1::VegetationMover )
      "model", &T::model
    , "origin", &T::origin
JSON_TYPE_END;
JSON_TYPE( RTGL1::VegetationTreeSeed )
      "origin", &T::origin
    , "kind", &T::kind
    , "scale", &T::scale
JSON_TYPE_END;
JSON_TYPE( RTGL1::VegetationGroundFace )
      "model", &T::model
    , "texture", &T::texture
    , "p", &T::p
JSON_TYPE_END;
JSON_TYPE( RTGL1::VegetationSeeds )
      "movers", &T::movers
    , "covers", &T::covers
    , "forestWalls", &T::forestWalls
    , "trees", &T::trees
    , "ground", &T::ground
JSON_TYPE_END;
JSON_TYPE( RTGL1::TreePlacement )
      "model", &T::model
    , "p", &T::p
    , "yaw", &T::yaw
    , "scale", &T::scale
    , "r", &T::r
    , "h", &T::h
JSON_TYPE_END;
JSON_TYPE( RTGL1::WeatherZoneSun )
      "color", &T::color
    , "intensity", &T::intensity
    , "pitch", &T::pitch
    , "yaw", &T::yaw
JSON_TYPE_END;
JSON_TYPE( RTGL1::WeatherZoneBox )
      "min", &T::min
    , "max", &T::max
JSON_TYPE_END;
JSON_TYPE( RTGL1::WeatherZone )
      "name", &T::name
    , "weather", &T::weather
    , "sky", &T::sky
    , "blend", &T::blend
    , "sun", &T::sun
    , "boxes", &T::boxes
JSON_TYPE_END;
JSON_TYPE( RTGL1::WeatherZoneLink )
      "a", &T::a
    , "b", &T::b
    , "at", &T::at
JSON_TYPE_END;
JSON_TYPE( RTGL1::WeatherZonesFile )
      "version", &T::version
    , "zones", &T::zones
    , "links", &T::links
JSON_TYPE_END;
JSON_TYPE( RTGL1::TreesFile )
      "trees", &T::trees
    , "forestErase", &T::forestErase
    , "more", &T::more
JSON_TYPE_END;
JSON_TYPE( RTGL1::SkyPreset )
      "name", &T::name
    , "skies", &T::skies
    , "zenith", &T::zenith
    , "horizon", &T::horizon
    , "horizonSharpness", &T::horizonSharpness
    , "glow", &T::glow
    , "glowStrength", &T::glowStrength
    , "glowWidth", &T::glowWidth
    , "bodyColor", &T::bodyColor
    , "bodySize", &T::bodySize
    , "bodyIntensity", &T::bodyIntensity
    , "moon", &T::moon
    , "bodyDir", &T::bodyDir
    , "moon2Dir", &T::moon2Dir
    , "moon2Size", &T::moon2Size
    , "moon2Intensity", &T::moon2Intensity
    , "clouds", &T::clouds
    , "cloudScale", &T::cloudScale
    , "cloudSpeed", &T::cloudSpeed
    , "cloudLitPower", &T::cloudLitPower
    , "cloudBrightness", &T::cloudBrightness
    , "cloudColor", &T::cloudColor
    , "cloudLit", &T::cloudLit
    , "stars", &T::stars
    , "silhouette", &T::silhouette
    , "silhouetteHeight", &T::silhouetteHeight
    , "silhouetteColor", &T::silhouetteColor
    , "water", &T::water
    , "waterTint", &T::waterTint
    , "brightness", &T::brightness
    , "bodyHalo", &T::bodyHalo
    , "moon2Color", &T::moon2Color
    , "cloudSoftness", &T::cloudSoftness
    , "cloudOpacity", &T::cloudOpacity
    , "cloudAltitude", &T::cloudAltitude
    , "cloudWind", &T::cloudWind
    , "cloudStretch", &T::cloudStretch
    , "starDensity", &T::starDensity
    , "starSize", &T::starSize
    , "starTwinkle", &T::starTwinkle
    , "forestDensity", &T::forestDensity
    , "waterRipple", &T::waterRipple
    , "waterReflect", &T::waterReflect
    , "fogHorizon", &T::fogHorizon
    , "fogZenith", &T::fogZenith
    , "fogFade", &T::fogFade
    , "rain", &T::rain
    , "rainLength", &T::rainLength
    , "rainBrightness", &T::rainBrightness
    , "lightning", &T::lightning
    , "lightningBrightness", &T::lightningBrightness
    , "lightningColor", &T::lightningColor
    , "stormWind", &T::stormWind
    , "rainWetness", &T::rainWetness
    , "rainSplashes", &T::rainSplashes
    , "rainRipples", &T::rainRipples
    , "rainHaze", &T::rainHaze
    , "rainKind", &T::rainKind
    , "rainAngle", &T::rainAngle
    , "skyMode", &T::skyMode
    , "skyIntensity", &T::skyIntensity
    , "sunTint", &T::sunTint
    , "sunStrength", &T::sunStrength
    , "fogDensity", &T::fogDensity
    , "fogReach", &T::fogReach
    , "fogAmbient", &T::fogAmbient
    , "fogSkyLight", &T::fogSkyLight
    , "fogLight", &T::fogLight
    , "fogGlow", &T::fogGlow
    , "fogSunShafts", &T::fogSunShafts
    , "fogPatchiness", &T::fogPatchiness
    , "fogPatchSize", &T::fogPatchSize
    , "fogDrift", &T::fogDrift
    , "fogGround", &T::fogGround
    , "fogGroundHeight", &T::fogGroundHeight
    , "fogIndoor", &T::fogIndoor
    , "fogIndoorAmbient", &T::fogIndoorAmbient
    , "fogIndoorGlow", &T::fogIndoorGlow
JSON_TYPE_END;
JSON_TYPE( RTGL1::MapWeather )
      "weather", &T::weather
    , "adjust", &T::adjust
JSON_TYPE_END;
JSON_TYPE( RTGL1::WeatherFile )
      "defaultWeather", &T::defaultWeather
    , "skies", &T::skies
    , "maps", &T::maps
    , "weathers", &T::weathers
JSON_TYPE_END;
namespace
{
struct WeatherFileOut
{
    int                                         version = 0;
    std::string                                 defaultWeather;
    std::map< std::string, std::string >        skies;
    std::map< std::string, RTGL1::MapWeather >  maps;
    std::vector< RTGL1::SkyPreset >             weathers;
};
}
JSON_TYPE( WeatherFileOut )
      "version", &T::version
    , "defaultWeather", &T::defaultWeather
    , "skies", &T::skies
    , "maps", &T::maps
    , "weathers", &T::weathers
JSON_TYPE_END;
JSON_TYPE( RTGL1::SkiesFile )
      "presets", &T::presets
JSON_TYPE_END;
namespace
{
struct SkiesFileOut
{
    int                             version = 0;
    std::vector< RTGL1::SkyPreset > presets;
};
}
JSON_TYPE( SkiesFileOut )
      "version", &T::version
    , "presets", &T::presets
JSON_TYPE_END;
// clang-format on

std::optional< RTGL1::SkiesFile > RTGL1::ReadSkiesFile( const std::filesystem::path& path )
{
    return LoadFileAs< SkiesFile >( path );
}

bool RTGL1::WriteSkiesFile( const std::filesystem::path& path, const SkiesFile& file )
{
    try
    {
        std::string out;
        glz::write< glz::opts{
            .error_on_unknown_keys = false,
            .no_except             = false,
            .prettify              = true,
            .indentation_width     = 2,
        } >( SkiesFileOut{ .version = SkiesFile::Version, .presets = file.presets }, out );
        const auto tmp = std::filesystem::path( path ).concat( ".tmp" );
        {
            std::ofstream f( tmp, std::ios::binary | std::ios::trunc );
            if( !f )
            {
                return false;
            }
            f << out;
        }
        std::filesystem::rename( tmp, path );
        return true;
    }
    catch( const std::exception& e )
    {
        debug::Warning( "Failed to write {}: {}", path.string(), e.what() );
        return false;
    }
}

std::optional< RTGL1::WeatherFile > RTGL1::ReadWeatherFile( const std::filesystem::path& path )
{
    return LoadFileAs< WeatherFile >( path );
}

bool RTGL1::WriteWeatherFile( const std::filesystem::path& path, const WeatherFile& file )
{
    try
    {
        WeatherFileOut o{ .version        = WeatherFile::Version,
                          .defaultWeather = file.defaultWeather,
                          .skies          = file.skies,
                          .maps           = file.maps,
                          .weathers       = file.weathers };
        for( auto& w : o.weathers )
        {
            w.skies.clear(); // picked in "skies" / "maps" instead
        }
        std::string out;
        glz::write< glz::opts{
            .error_on_unknown_keys = false,
            .no_except             = false,
            .prettify              = true,
            .indentation_width     = 2,
        } >( o, out );
        const auto tmp = std::filesystem::path( path ).concat( ".tmp" );
        {
            std::ofstream f( tmp, std::ios::binary | std::ios::trunc );
            if( !f )
            {
                return false;
            }
            f << out;
        }
        std::filesystem::rename( tmp, path );
        return true;
    }
    catch( const std::exception& e )
    {
        debug::Warning( "Failed to write {}: {}", path.string(), e.what() );
        return false;
    }
}

RTGL1::WeatherFile RTGL1::WeatherFromSkies( const SkiesFile& skies )
{
    WeatherFile w;
    for( const auto& p : skies.presets )
    {
        for( const auto& s : p.skies )
        {
            std::string l = s;
            for( char& c : l )
            {
                c = char( std::tolower( uint8_t( c ) ) );
            }
            if( l.starts_with( "map:" ) )
            {
                w.maps[ l.substr( 4 ) ].weather = p.name;
            }
            else
            {
                w.skies[ l ] = p.name;
            }
        }
        w.weathers.push_back( p );
        w.weathers.back().skies.clear();
    }
    return w;
}

void RTGL1::ApplyWeatherAdjust( SkyPreset& w, const std::map< std::string, std::vector< float > >& adjust )
{
    for( const auto& [ key, v ] : adjust )
    {
        if( v.empty() )
        {
            continue;
        }
#define WF_F( n ) if( key == #n ) { w.n = v[ 0 ]; continue; }
#define WF_C( n ) if( key == #n && v.size() >= 3 ) { w.n = { v[ 0 ], v[ 1 ], v[ 2 ] }; continue; }
#define WF_B( n ) if( key == #n ) { w.n = v[ 0 ] > 0.5f; continue; }
        WEATHER_FLOAT_FIELDS( WF_F )
        WEATHER_COLOR_FIELDS( WF_C )
        WEATHER_BOOL_FIELDS( WF_B )
#undef WF_F
#undef WF_C
#undef WF_B
    }
}

std::optional< std::vector< float > > RTGL1::GetWeatherField( const SkyPreset& w, std::string_view key )
{
#define WF_F( n ) if( key == #n ) { return std::vector< float >{ w.n }; }
#define WF_C( n ) if( key == #n ) { return std::vector< float >{ w.n[ 0 ], w.n[ 1 ], w.n[ 2 ] }; }
#define WF_B( n ) if( key == #n ) { return std::vector< float >{ w.n ? 1.0f : 0.0f }; }
    WEATHER_FLOAT_FIELDS( WF_F )
    WEATHER_COLOR_FIELDS( WF_C )
    WEATHER_BOOL_FIELDS( WF_B )
#undef WF_F
#undef WF_C
#undef WF_B
    return std::nullopt;
}

std::optional< RTGL1::WeatherZonesFile > RTGL1::ReadWeatherZonesFile( const std::filesystem::path& path )
{
    return LoadFileAs< WeatherZonesFile >( path );
}

bool RTGL1::WriteWeatherZonesFile( const std::filesystem::path& path, const WeatherZonesFile& file )
{
    std::string out;
    try
    {
        glz::write< glz::opts{ .no_except = false, .prettify = true, .indentation_width = 1 } >( file, out );
    }
    catch( const std::exception& e )
    {
        debug::Warning( "Failed to write {}: {}", path.string(), e.what() );
        return false;
    }
    std::error_code ec;
    std::filesystem::create_directories( path.parent_path(), ec );
    const auto tmp = std::filesystem::path( path ).concat( ".tmp" );
    {
        std::ofstream f( tmp, std::ios::binary | std::ios::trunc );
        if( !f || !f.write( out.data(), std::streamsize( out.size() ) ) )
        {
            return false;
        }
    }
    std::filesystem::rename( tmp, path, ec );
    return !ec;
}

std::optional< RTGL1::TreesFile > RTGL1::ReadTreesFile( const std::filesystem::path& path )
{
    return LoadFileAs< TreesFile >( path );
}

bool RTGL1::WriteTreesFile( const std::filesystem::path& path, const TreesFile& file )
{
    // one tree per line: readable diffs, and small enough for the game to parse by hand
    std::string out = "{\n  \"version\": 1,\n  \"trees\": [\n";
    for( size_t i = 0; i < file.trees.size(); i++ )
    {
        const TreePlacement& t = file.trees[ i ];
        char line[ 512 ];
        std::snprintf( line,
                       sizeof( line ),
                       "    { \"model\": \"%s\", \"p\": [ %.2f, %.2f, %.2f ], \"yaw\": %.1f, \"scale\": %.3f, "
                       "\"r\": %.1f, \"h\": %.1f }%s\n",
                       t.model.c_str(),
                       t.p[ 0 ],
                       t.p[ 1 ],
                       t.p[ 2 ],
                       t.yaw,
                       t.scale,
                       t.r,
                       t.h,
                       i + 1 < file.trees.size() ? "," : "" );
        out += line;
    }
    out += "  ]";
    // forest band trees removed in the editor: plain arrays after the trees (the game's own
    // reader only looks at the tree objects)
    if( !file.forestErase.empty() )
    {
        out += ",\n  \"forestErase\": [\n";
        for( size_t i = 0; i < file.forestErase.size(); i++ )
        {
            char line[ 128 ];
            std::snprintf( line, sizeof( line ), "    [ %.2f, %.2f, %.2f ]%s\n", file.forestErase[ i ][ 0 ], file.forestErase[ i ][ 1 ],
                           file.forestErase[ i ][ 2 ], i + 1 < file.forestErase.size() ? "," : "" );
            out += line;
        }
        out += "  ]";
    }
    out += "\n}\n";
    try
    {
        std::filesystem::create_directories( path.parent_path() );
        const auto tmp = std::filesystem::path( path ).concat( ".tmp" );
        {
            std::ofstream f( tmp, std::ios::binary | std::ios::trunc );
            if( !f )
            {
                return false;
            }
            f << out;
            if( !f )
            {
                return false;
            }
        }
        std::filesystem::rename( tmp, path );
        return true;
    }
    catch( const std::exception& e )
    {
        debug::Warning( "Can't write {}: {}", path.string(), e.what() );
        return false;
    }
}

std::optional< RTGL1::VegetationSeeds > RTGL1::ReadVegetationSeeds( const std::filesystem::path& path )
{
    return LoadFileAs< VegetationSeeds >( path );
}

std::optional< RTGL1::VegetationConfig > RTGL1::ReadVegetationConfig( const std::filesystem::path& path )
{
    return LoadFileAs< VegetationConfig >( path );
}

auto RTGL1::json_parser::detail::ReadSceneMetaArray( const std::filesystem::path& path )
    -> std::optional< SceneMetaArray >
{
    return LoadFileAs< SceneMetaArray >( path );
}



// clang-format off
JSON_TYPE( RTGL1::LibraryConfig )
      "developerMode", &T::developerMode
    , "developerWindow", &T::developerWindow
    , "vulkanValidation", &T::vulkanValidation
    , "dlssValidation", &T::dlssValidation
    , "fpsMonitor", &T::fpsMonitor
JSON_TYPE_END;
// clang-format on

auto RTGL1::json_parser::detail::ReadLibraryConfig( const std::filesystem::path& path )
    -> std::optional< LibraryConfig >
{
    return LoadFileAs< LibraryConfig >( path );
}



struct LightExtraInfoJson
{
    int  lightstyle{ 0 };
    bool isVolumetric{ false };
    int  ambient{ 0 };
};

// clang-format off
JSON_TYPE( LightExtraInfoJson )
      "lightstyle",   &T::lightstyle
    , "isVolumetric", &T::isVolumetric
    , "ambient",      &T::ambient
JSON_TYPE_END;
JSON_TYPE( RgLightExtraInfo )
      "lightstyle",   &T::lightstyle
    , "isVolumetric", &T::isVolumetric
    , "ambient",      &T::ambient
JSON_TYPE_END;
// clang-format on

auto RTGL1::json_parser::detail::ReadLightExtraInfo( const std::string_view& data )
    -> RgLightExtraInfo
{
    try
    {
        if( !data.empty() )
        {
            try
            {
                auto value = LightExtraInfoJson{};

                glz::read< glz::opts{
                    .error_on_unknown_keys = false,
                    .no_except             = false,
                } >( value, data.data() );

                return RgLightExtraInfo{
                    .exists       = true,
                    .lightstyle   = value.lightstyle,
                    .isVolumetric = value.isVolumetric,
                    .ambient      = value.ambient,
                };
            }
            catch( const std::exception& )
            {
                // Older scene exports stored RgBool32 as JSON 0/1. Keep those
                // files readable while treating JSON booleans as canonical.
                auto legacy = RgLightExtraInfo{
                    .exists       = true,
                    .lightstyle   = 0,
                    .isVolumetric = 0,
                };

                glz::read< glz::opts{
                    .error_on_unknown_keys = false,
                    .no_except             = false,
                } >( legacy, data.data() );

                return legacy;
            }
        }
    }
    catch( std::exception& e )
    {
        debug::Warning( "Json read fail on RgLightExtraInfo:\n{}", e.what() );
    }

    return RgLightExtraInfo{
        .exists = false,
    };
}



// clang-format off
JSON_TYPE( RTGL1::PrimitiveExtraInfo )
      "isGlass", &T::isGlass
    , "isMirror", &T::isMirror
    , "isWater", &T::isWater
    , "isSkyVisibility", &T::isSkyVisibility
    , "isAcid", &T::isAcid
    , "isThinMedia", &T::isThinMedia
JSON_TYPE_END;
// clang-format on

auto RTGL1::json_parser::detail::ReadPrimitiveExtraInfo( const std::string_view& data )
    -> PrimitiveExtraInfo
{
    try
    {
        if( !data.empty() )
        {
            auto value = PrimitiveExtraInfo{};

            glz::read< glz::opts{
                .error_on_unknown_keys = false,
                .no_except             = false,
            } >( value, data.data() );

            return value;
        }
    }
    catch( std::exception& e )
    {
        debug::Warning( "Json read fail on PrimitiveExtraInfo:\n{}", e.what() );
    }

    return PrimitiveExtraInfo{};
}

std::string RTGL1::json_parser::MakeJsonString( const RgLightExtraInfo& info )
{
    try
    {
        if( info.exists )
        {
            std::string str;
            const auto value = LightExtraInfoJson{
                .lightstyle   = info.lightstyle,
                .isVolumetric = info.isVolumetric != 0,
                .ambient      = info.ambient,
            };

            glz::write< glz::opts{
                .error_on_unknown_keys = false,
                .no_except             = false,
                .prettify              = true,
                .indentation_width     = 4,
            } >( value, str );

            return str;
        }
    }
    catch( std::exception& e )
    {
        debug::Warning( "Json write fail on RgLightExtraInfo:\n{}", e.what() );
    }

    return {};
}

// clang-format off
JSON_TYPE( RTGL1::EditorGltfLight )
      "rt_editor_id", &T::rt_editor_id
    , "name", &T::name
    , "type", &T::type
    , "position", &T::position
    , "direction", &T::direction
    , "color", &T::color
    , "intensity", &T::intensity
    , "innerConeAngle", &T::innerConeAngle
    , "outerConeAngle", &T::outerConeAngle
    , "rt_source_radius", &T::rt_source_radius
    , "rt_angular_diameter_degrees", &T::rt_angular_diameter_degrees
    , "lightstyle", &T::lightstyle
    , "isVolumetric", &T::isVolumetric
    , "ambient", &T::ambient
JSON_TYPE_END;
JSON_TYPE( RTGL1::EditorGltfData )
      "rt_suppress_original_lights", &T::rt_suppress_original_lights
    , "rt_editor_lights", &T::rt_editor_lights
JSON_TYPE_END;
struct EditorLightClipboard
{
    std::string format;
    int version{};
    RTGL1::EditorGltfLight light;
};
JSON_TYPE( EditorLightClipboard )
      "format", &T::format
    , "version", &T::version
    , "light", &T::light
JSON_TYPE_END;
struct EditorAtmosphereClipboard
{
    std::string format;
    int version{};
    RTGL1::EditorAtmosphere atmosphere;
};
JSON_TYPE( EditorAtmosphereClipboard )
      "format", &T::format
    , "version", &T::version
    , "atmosphere", &T::atmosphere
JSON_TYPE_END;
struct EditorGltfRoot
{
    RTGL1::EditorGltfData extras;
    bool rt_suppress_original_lights{ false };
    std::vector< RTGL1::EditorGltfLight > rt_editor_lights;
};
JSON_TYPE( EditorGltfRoot )
      "extras", &T::extras
    , "rt_suppress_original_lights", &T::rt_suppress_original_lights
    , "rt_editor_lights", &T::rt_editor_lights
JSON_TYPE_END;
// clang-format on

auto RTGL1::json_parser::detail::ReadEditorGltfData( const std::filesystem::path& path )
    -> std::optional< EditorGltfData >
{
    std::ifstream file( path );
    if( !file )
    {
        return std::nullopt;
    }
    std::stringstream stream;
    stream << file.rdbuf();
    try
    {
        EditorGltfRoot root =
            ReadJson< EditorGltfRoot >( NormalizeObjectValueSpacing( stream.str() ) );
        if( root.extras.rt_suppress_original_lights )
            return root.extras;
        // Read the short-lived pre-extras format for migration, but all new
        // saves use legal glTF root extras.
        return EditorGltfData{
            .rt_suppress_original_lights = root.rt_suppress_original_lights,
            .rt_editor_lights = std::move( root.rt_editor_lights ),
        };
    }
    catch( const std::exception& e )
    {
        debug::Warning( "Editor glTF metadata read failed for {}: {}", path.string(), e.what() );
        return std::nullopt;
    }
}

std::string RTGL1::json_parser::MakeEditorLightClipboard( const EditorGltfLight& light )
{
    try
    {
        const auto clipboard = EditorLightClipboard{
            .format = "they-still-hunger-live-editor-light",
            .version = 1,
            .light = light,
        };
        std::string result;
        glz::write< glz::opts{
            .error_on_unknown_keys = false,
            .no_except             = false,
            .prettify              = true,
            .indentation_width     = 2,
        } >( clipboard, result );
        return result;
    }
    catch( const std::exception& e )
    {
        debug::Warning( "Editor light clipboard write failed: {}", e.what() );
        return {};
    }
}

auto RTGL1::json_parser::ReadEditorLightClipboard( std::string_view data )
    -> std::optional< EditorGltfLight >
{
    try
    {
        const EditorLightClipboard clipboard =
            ReadJson< EditorLightClipboard >( NormalizeObjectValueSpacing( data ) );
        if( clipboard.format != "they-still-hunger-live-editor-light" ||
            clipboard.version != 1 )
        {
            return std::nullopt;
        }
        return clipboard.light;
    }
    catch( const std::exception& )
    {
        // The system clipboard commonly contains unrelated text. Treat it as
        // a normal format mismatch rather than emitting a renderer warning.
        return std::nullopt;
    }
}

std::string RTGL1::json_parser::MakeEditorAtmosphereClipboard(
    const EditorAtmosphere& atmosphere )
{
    try
    {
        const auto clipboard = EditorAtmosphereClipboard{
            .format = "they-still-hunger-live-editor-atmosphere",
            .version = 1,
            .atmosphere = atmosphere,
        };
        std::string result;
        glz::write< glz::opts{
            .error_on_unknown_keys = false,
            .no_except             = false,
            .prettify              = true,
            .indentation_width     = 2,
        } >( clipboard, result );
        return result;
    }
    catch( const std::exception& e )
    {
        debug::Warning( "Editor atmosphere clipboard write failed: {}", e.what() );
        return {};
    }
}

auto RTGL1::json_parser::ReadEditorAtmosphereClipboard( std::string_view data )
    -> std::optional< EditorAtmosphere >
{
    try
    {
        const EditorAtmosphereClipboard clipboard =
            ReadJson< EditorAtmosphereClipboard >( NormalizeObjectValueSpacing( data ) );
        if( clipboard.format != "they-still-hunger-live-editor-atmosphere" ||
            clipboard.version != 1 )
        {
            return std::nullopt;
        }
        return clipboard.atmosphere;
    }
    catch( const std::exception& )
    {
        // The system clipboard commonly contains unrelated text. Treat it as
        // a normal format mismatch rather than emitting a renderer warning.
        return std::nullopt;
    }
}

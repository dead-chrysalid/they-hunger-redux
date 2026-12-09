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
};

// clang-format off
JSON_TYPE( LightExtraInfoJson )
      "lightstyle",   &T::lightstyle
    , "isVolumetric", &T::isVolumetric
JSON_TYPE_END;
JSON_TYPE( RgLightExtraInfo )
      "lightstyle",   &T::lightstyle
    , "isVolumetric", &T::isVolumetric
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

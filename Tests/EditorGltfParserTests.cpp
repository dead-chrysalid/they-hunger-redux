// Copyright (c) 2026 They Still Hunger contributors
// SPDX-License-Identifier: MIT

#include "JsonParser.h"

#include <cassert>
#include <chrono>
#include <fstream>
#include <iostream>

namespace RTGL1::debug::detail
{
DebugPrintFn g_print{};
RgMessageSeverityFlags g_printSeverity{ 0 };
}

namespace
{
bool VerifyParsedFile( const std::filesystem::path& path, bool verifyRegressionValues )
{
    const auto parsed = RTGL1::json_parser::ReadEditorGltf( path );
    if( !parsed )
    {
        std::cerr << "Failed to parse " << path << '\n';
        return false;
    }

    if( verifyRegressionValues )
    {
        if( !parsed->rt_suppress_original_lights || parsed->rt_editor_lights.size() != 1 )
        {
            std::cerr << "Parsed regression document has unexpected ownership or light count\n";
            return false;
        }

        const auto& light = parsed->rt_editor_lights.front();
        if( light.rt_editor_id != "18446744073709551615" || light.name != "https://light" ||
            light.color[ 0 ] != 255 || light.color[ 1 ] != 220 || light.color[ 2 ] != 128 )
        {
            std::cerr << "Parsed regression light values do not round-trip\n";
            return false;
        }
    }

    return true;
}
}

int main( int argc, char** argv )
{
    RTGL1::debug::detail::g_printSeverity = RG_MESSAGE_SEVERITY_WARNING;
    RTGL1::debug::detail::g_print = []( std::string_view message, RgMessageSeverityFlags ) {
        std::cerr << message << '\n';
    };

    const auto booleanExtra =
        RTGL1::json_parser::ReadStringAs< RgLightExtraInfo >(
            R"({"lightstyle":8,"isVolumetric":true})" );
    const auto numericExtra =
        RTGL1::json_parser::ReadStringAs< RgLightExtraInfo >(
            R"({"lightstyle":9,"isVolumetric":1})" );
    if( !booleanExtra.exists || booleanExtra.lightstyle != 8 || !booleanExtra.isVolumetric ||
        !numericExtra.exists || numericExtra.lightstyle != 9 || !numericExtra.isVolumetric )
        return 1;

    const auto serializedExtra = RTGL1::json_parser::MakeJsonString( booleanExtra );
    if( serializedExtra.find( "\"isVolumetric\": true" ) == std::string::npos )
        return 1;

    const RTGL1::EditorGltfLight clipboardSource{
        .rt_editor_id = "42",
        .name = "Cross-map light",
        .type = "spot",
        .position = { 1.0f, 2.0f, 3.0f },
        .direction = { 0.0f, 1.0f, 0.0f },
        .color = { 255, 128, 64 },
        .intensity = 1200.0f,
        .innerConeAngle = 0.25f,
        .outerConeAngle = 0.5f,
        .rt_source_radius = 3.0f,
        .rt_angular_diameter_degrees = 0.75f,
        .lightstyle = 8,
        .isVolumetric = true,
    };
    const std::string clipboardJson =
        RTGL1::json_parser::MakeEditorLightClipboard( clipboardSource );
    const auto clipboardRoundTrip =
        RTGL1::json_parser::ReadEditorLightClipboard( clipboardJson );
    if( !clipboardRoundTrip || clipboardRoundTrip->name != clipboardSource.name ||
        clipboardRoundTrip->type != clipboardSource.type ||
        clipboardRoundTrip->position != clipboardSource.position ||
        clipboardRoundTrip->color != clipboardSource.color ||
        clipboardRoundTrip->lightstyle != clipboardSource.lightstyle ||
        !clipboardRoundTrip->isVolumetric ||
        RTGL1::json_parser::ReadEditorLightClipboard( "ordinary clipboard text" ) )
        return 1;

    const RTGL1::EditorAtmosphere atmosphereSource{
        .sky = 2.5f,
        .forceSkyPlainColor = std::array{ 0.1f, 0.2f, 0.3f },
        .scatter = 0.015f,
        .volumeFar = 4096.0f,
        .volumeAssymetry = 0.3f,
        .volumeLightMultiplier = 1.75f,
        .volumeAmbient = std::array{ 0.04f, 0.05f, 0.06f },
        .volumeUnderwaterColor = std::nullopt,
    };
    const std::string atmosphereJson =
        RTGL1::json_parser::MakeEditorAtmosphereClipboard( atmosphereSource );
    const auto atmosphereRoundTrip =
        RTGL1::json_parser::ReadEditorAtmosphereClipboard( atmosphereJson );
    if( !atmosphereRoundTrip || atmosphereRoundTrip->sky != atmosphereSource.sky ||
        atmosphereRoundTrip->forceSkyPlainColor != atmosphereSource.forceSkyPlainColor ||
        atmosphereRoundTrip->scatter != atmosphereSource.scatter ||
        atmosphereRoundTrip->volumeFar != atmosphereSource.volumeFar ||
        atmosphereRoundTrip->volumeAssymetry != atmosphereSource.volumeAssymetry ||
        atmosphereRoundTrip->volumeLightMultiplier != atmosphereSource.volumeLightMultiplier ||
        atmosphereRoundTrip->volumeAmbient != atmosphereSource.volumeAmbient ||
        atmosphereRoundTrip->volumeUnderwaterColor ||
        atmosphereJson.find( "tonemap" ) != std::string::npos ||
        RTGL1::json_parser::ReadEditorAtmosphereClipboard( clipboardJson ) ||
        RTGL1::json_parser::ReadEditorAtmosphereClipboard( "ordinary clipboard text" ) )
        return 1;

    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto path = std::filesystem::temp_directory_path() /
                      ( "rtgl-editor-gltf-parser-" + std::to_string( stamp ) + ".gltf" );

    {
        std::ofstream file( path, std::ios::binary | std::ios::trunc );
        file << R"({
  "asset": { "version": "2.0" },
  "unknownRootProperty": { "preserve": true },
  "extras": {
    "rt_suppress_original_lights": true,
    "rt_editor_lights": [
      {
        "rt_editor_id": /* JSONC between key and value */ "18446744073709551615",
        "name": "https://light",
        "type": "point",
        "position": [19.999998, -176.99998, -851],
        "direction": [0, 0, -1],
        "color": [255, 220, 128],
        "intensity": 100
      }
    ]
  }
})";
    }

    const bool regressionPassed = VerifyParsedFile( path, true );

    std::error_code ignored;
    std::filesystem::remove( path, ignored );

    if( !regressionPassed )
        return 1;

    const auto scenesPath = std::filesystem::temp_directory_path() /
                            ( "rtgl-editor-scenes-parser-" + std::to_string( stamp ) + ".json" );
    {
        std::ofstream file( scenesPath, std::ios::binary | std::ios::trunc );
        file << R"({
  "version": 0,
  "defaults": {
    "colorGradeEnabled": true,
    "colorGradeSaturation": -0.45,
    "filmGrainEnabled": true,
    "filmGrainIntensity": 0.5,
    "dofEnabled": false,
    "dofFocusDistance": 256,
    "chromaticAberrationIntensity": 0.1
  },
  "array": [
    {
      "sceneName":"tone_test",
      "tonemapDisableEyeAdaptation": true,
      "tonemapEv100Min": 1.5,
      "tonemapEv100Max": 8.25,
      "tonemapWhitePoint": 12,
      "tonemapSaturation": [-0.1, 0, 0.2],
      "tonemapCrosstalk": [0.75, 1, 1],
      "bloomIntensity": 0.8,
      "bloomInputThreshold": 3,
      "bloomEmissionMultiplier": 20,
      "bloomLensDirtIntensity": 1.5
    }
  ]
})";
    }
    const auto scenes = RTGL1::json_parser::ReadFileAs< RTGL1::SceneMetaArray >( scenesPath );
    std::filesystem::remove( scenesPath, ignored );
    if( !scenes || !scenes->defaults || scenes->array.size() != 1 )
        return 1;
    const auto& defaults = *scenes->defaults;
    if( !defaults.colorGradeEnabled || !*defaults.colorGradeEnabled ||
        defaults.colorGradeSaturation != -0.45f || !defaults.filmGrainEnabled ||
        !*defaults.filmGrainEnabled || defaults.filmGrainIntensity != 0.5f ||
        !defaults.dofEnabled || *defaults.dofEnabled || defaults.dofFocusDistance != 256.0f ||
        defaults.chromaticAberrationIntensity != 0.1f )
        return 1;
    const auto& tone = scenes->array.front();
    if( tone.sceneName != "tone_test" || !tone.tonemapDisableEyeAdaptation ||
        !*tone.tonemapDisableEyeAdaptation || tone.tonemapEv100Min != 1.5f ||
        tone.tonemapEv100Max != 8.25f || tone.tonemapWhitePoint != 12.0f ||
        !tone.tonemapSaturation || ( *tone.tonemapSaturation )[ 2 ] != 0.2f ||
        !tone.tonemapCrosstalk || ( *tone.tonemapCrosstalk )[ 0 ] != 0.75f ||
        tone.bloomIntensity != 0.8f || tone.bloomInputThreshold != 3.0f ||
        tone.bloomEmissionMultiplier != 20.0f || tone.bloomLensDirtIntensity != 1.5f )
        return 1;

    const auto texturesPath = std::filesystem::temp_directory_path() /
                              ( "rtgl-editor-textures-parser-" + std::to_string( stamp ) +
                                ".json" );
    {
        std::ofstream file( texturesPath, std::ios::binary | std::ios::trunc );
        file << R"({
  "version": 0,
  "array": [
    {
      "textureName": "#maps/-0glassbrick.mip",
      "isGlass": true
    }
  ]
})";
    }
    const auto textures =
        RTGL1::json_parser::ReadFileAs< RTGL1::TextureMetaArray >( texturesPath );
    std::filesystem::remove( texturesPath, ignored );
    if( !textures || textures->array.size() != 1 ||
        textures->array.front().textureName != "#maps/-0glassbrick.mip" ||
        !textures->array.front().isGlass || !*textures->array.front().isGlass )
        return 1;

    if( argc > 1 && !VerifyParsedFile( argv[ 1 ], false ) )
        return 1;

    std::cout << "editor glTF parser regression passed\n";
    return 0;
}

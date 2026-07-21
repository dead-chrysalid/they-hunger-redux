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

    if( argc > 1 && !VerifyParsedFile( argv[ 1 ], false ) )
        return 1;

    std::cout << "editor glTF parser regression passed\n";
    return 0;
}

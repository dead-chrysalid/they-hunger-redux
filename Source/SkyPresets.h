#pragma once

#include <array>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace RTGL1
{

// rt/data/skies.json: procedural skies, picked by the map's sky name (worldspawn "skyname")
struct SkyPreset
{
    std::string                name     = {};
    std::vector< std::string > skies    = {}; // sky names that use this preset (case-insensitive)

    float                  brightness       = 1.0f; // multiplies the whole sky
    std::array< float, 3 > zenith           = { 0.02f, 0.03f, 0.05f };
    std::array< float, 3 > horizon          = { 0.06f, 0.07f, 0.09f };
    float                  horizonSharpness = 0.5f; // gradient exponent: lower keeps the horizon color higher up
    std::array< float, 3 > glow             = { 1.0f, 0.5f, 0.2f };
    float                  glowStrength     = 0.0f; // around the light, strongest at the horizon
    float                  glowWidth        = 0.2f;

    // the map's sun / moon (its directional light), or bodyDir if the map has none
    std::array< float, 3 > bodyColor     = { 1.0f, 0.9f, 0.7f };
    float                  bodySize      = 2.0f; // degrees
    float                  bodyIntensity = 4.0f;
    float                  bodyHalo      = 1.0f; // glow around the disc
    bool                   moon          = false;
    std::array< float, 3 > bodyDir       = { 0.5f, 0.3f, 0.3f };
    // a second, fixed moon (dawn); size 0: none
    std::array< float, 3 > moon2Dir       = { 0.0f, 0.4f, 0.9f };
    float                  moon2Size      = 0.0f;
    float                  moon2Intensity = 2.0f;
    std::array< float, 3 > moon2Color     = { 0.95f, 0.97f, 1.0f };

    // clouds: their own color, mixed with cloudLit where they face the light
    float                  clouds          = 0.0f; // coverage 0..1
    float                  cloudScale      = 1.0f;
    float                  cloudSpeed      = 0.005f;
    float                  cloudLitPower   = 6.0f;
    float                  cloudBrightness = 1.0f;
    std::array< float, 3 > cloudColor      = { 0.1f, 0.1f, 0.1f };
    std::array< float, 3 > cloudLit        = { 1.0f, 0.8f, 0.6f };
    float                  cloudSoftness   = 0.3f;  // edge width in noise units
    float                  cloudOpacity    = 1.0f;  // how much a full cloud covers the sky behind it
    float                  cloudAltitude   = 0.1f;  // lower: clouds squash toward the horizon faster
    float                  cloudWind       = 22.0f; // degrees: drift and stretch direction
    float                  cloudStretch    = 3.3f;  // 1: round blobs, higher: streaks along the wind

    float stars        = 0.0f; // brightness
    float starDensity  = 1.0f; // 1: the default amount
    float starSize     = 1.0f;
    float starTwinkle  = 1.0f;

    // the horizon line: "mountains" or "forest", pitch black; height in sine of elevation
    std::string            silhouette       = "mountains";
    float                  silhouetteHeight = 0.05f;
    std::array< float, 3 > silhouetteColor  = { 0.003f, 0.003f, 0.004f };
    float                  forestDensity    = 700.0f; // tree tips around the horizon

    // still water below the horizon, mirroring the sky
    bool                   water     = false;
    std::array< float, 3 > waterTint = { 0.7f, 0.7f, 0.75f };
    float                  waterRipple  = 1.0f;
    float                  waterReflect = 1.0f;

    // how much of the volumetric / distance fog lies over the sky: at the horizon, overhead,
    // and the elevation (sine) over which it goes from one to the other
    float fogHorizon = 1.0f;
    float fogZenith  = 1.0f;
    float fogFade    = 0.3f;
};

struct SkiesFile
{
    constexpr static int Version{ 0 };
    constexpr static int RequiredVersion{ 0 };

    std::vector< SkyPreset > presets = {};
};

std::optional< SkiesFile > ReadSkiesFile( const std::filesystem::path& path );
bool                       WriteSkiesFile( const std::filesystem::path& path, const SkiesFile& file );

// shared by the renderer (reads the active preset every frame) and the editor (edits it in place)
struct SkyRuntime
{
    std::filesystem::path           path;
    std::optional< SkiesFile >      file;
    std::filesystem::file_time_type time{};
    bool                            loaded       = false;
    std::string                     activeSky    = {}; // the map's sky name
    int                             activePreset = -1;
    bool                            dirty        = false; // edited, not saved
};

}

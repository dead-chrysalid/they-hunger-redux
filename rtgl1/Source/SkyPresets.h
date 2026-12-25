#pragma once

#include <array>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "WeatherZones.h"

namespace RTGL1
{

// A weather (rt/data/weather.json): everything about the sky and the air of a map: the sky,
// its sun / moon light, fog, rain, lightning and wind. Each map is assigned one, and can adjust
// any of its values for itself. (Older rt/data/skies.json holds the sky part only.)
struct SkyPreset
{
    std::string                name     = {};
    std::vector< std::string > skies    = {}; // sky names that use this preset (case-insensitive);
                                              // "map:<name>" picks it for one map, before any sky name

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

    // weather: a storm over the map
    float                  rain                = 0.0f; // 0..1 how hard it rains (outdoors)
    float                  rainLength          = 1.0f; // streak length scale
    float                  rainBrightness      = 1.0f;
    float                  lightning           = 0.0f; // 0..1 how often lightning strikes
    float                  lightningBrightness = 6.0f; // the flash on the sky and the world
    std::array< float, 3 > lightningColor      = { 0.72f, 0.8f, 1.0f };
    float                  stormWind           = 0.0f; // 0..1 gusts for grass, trees, fog and rain
    float                  rainWetness         = 1.0f; // surfaces under the open sky get wet
    float                  rainSplashes        = 1.0f; // drops bursting on the ground
    float                  rainRipples         = 1.0f; // rings on water
    float                  rainHaze            = 0.5f; // the air outdoors greys with the rain
    float                  rainKind            = 0.0f; // 0 heavy (storm), 1 soft rain, 2 drizzle
    float                  rainAngle           = 10.0f; // degrees from vertical, leaning with the wind

    // the sky: procedural (above) or the map's own skybox images
    std::string skyMode      = "procedural";
    float       skyIntensity = -1.0f; // brightness of the sky and its light; < 0: the renderer default

    // the map's sun / moon light, as the weather sees it
    std::array< float, 3 > sunTint     = { 1.0f, 1.0f, 1.0f };
    float                  sunStrength = 1.0f;

    // fog (the volumetric air)
    float                  fogDensity      = 1.0f;
    float                  fogReach        = 1000.0f; // units: how far the fog is simulated
    std::array< float, 3 > fogAmbient      = { 0.5f, 0.5f, 0.5f }; // its own glow, everywhere
    float                  fogSkyLight     = 0.0f;  // outdoors also lit by the sky's color
    float                  fogLight        = 1.0f;  // how much lamps and the sun light it
    float                  fogGlow         = 0.75f; // 0: lights scatter evenly .. 1: halos toward them
    float                  fogSunShafts    = 1.0f;
    float                  fogPatchiness   = 0.5f;  // 0: even .. 1: drifting banks with clear gaps
    float                  fogPatchSize    = 100.0f; // units
    float                  fogDrift        = 5.0f;  // units / second along the wind (cloud wind direction)
    float                  fogGround       = 0.0f;  // extra fog hugging the open ground (x density)
    float                  fogGroundHeight = 96.0f; // units: how high it reaches
    float                  fogIndoor       = 1.0f;  // independent fog density under roofs
    std::array< float, 3 > fogIndoorAmbient = { -1.0f, -1.0f, -1.0f }; // < 0: inherit fogAmbient
    float                  fogIndoorGlow   = 1.0f;  // multiplier on indoor ambient glow
};

// the numeric values a map can adjust for itself (by name, as in the JSON)
#define WEATHER_FLOAT_FIELDS( X )                                                                \
    X( brightness ) X( horizonSharpness ) X( glowStrength ) X( glowWidth ) X( bodySize )         \
    X( bodyIntensity ) X( bodyHalo ) X( moon2Size ) X( moon2Intensity ) X( clouds )              \
    X( cloudScale ) X( cloudSpeed ) X( cloudLitPower ) X( cloudBrightness ) X( cloudSoftness )   \
    X( cloudOpacity ) X( cloudAltitude ) X( cloudWind ) X( cloudStretch ) X( stars )             \
    X( starDensity ) X( starSize ) X( starTwinkle ) X( silhouetteHeight ) X( forestDensity )     \
    X( waterRipple ) X( waterReflect ) X( fogHorizon ) X( fogZenith ) X( fogFade ) X( rain )     \
    X( rainLength ) X( rainBrightness ) X( lightning ) X( lightningBrightness ) X( stormWind )   \
    X( rainWetness ) X( rainSplashes ) X( rainRipples ) X( rainHaze ) X( rainKind ) X( rainAngle ) \
    X( skyIntensity )                                                                            \
    X( sunStrength ) X( fogDensity ) X( fogReach ) X( fogSkyLight ) X( fogLight ) X( fogGlow )   \
    X( fogSunShafts ) X( fogPatchiness ) X( fogPatchSize ) X( fogDrift ) X( fogGround )          \
    X( fogGroundHeight ) X( fogIndoor ) X( fogIndoorGlow )
#define WEATHER_COLOR_FIELDS( X )                                                                \
    X( zenith ) X( horizon ) X( glow ) X( bodyColor ) X( bodyDir ) X( moon2Dir ) X( moon2Color ) \
    X( cloudColor ) X( cloudLit ) X( silhouetteColor ) X( waterTint ) X( lightningColor )        \
    X( sunTint ) X( fogAmbient ) X( fogIndoorAmbient )
#define WEATHER_BOOL_FIELDS( X ) X( moon ) X( water )

// a map's weather: by name (empty: by the map's sky name, then the default) and its own values
struct MapWeather
{
    std::string                                     weather = {};
    std::map< std::string, std::vector< float > >   adjust  = {};
};

struct WeatherFile
{
    constexpr static int Version{ 1 };
    constexpr static int RequiredVersion{ 0 };

    std::string                           defaultWeather = {}; // for maps nothing else picks
    std::map< std::string, std::string >  skies          = {}; // sky name -> weather
    std::map< std::string, MapWeather >   maps           = {}; // map name -> weather, adjustments
    std::vector< SkyPreset >              weathers       = {};
};

// the weather with a map's adjustments on top
void ApplyWeatherAdjust( SkyPreset& w, const std::map< std::string, std::vector< float > >& adjust );
// a field's current value, for an adjustment
std::optional< std::vector< float > > GetWeatherField( const SkyPreset& w, std::string_view name );

std::optional< WeatherFile > ReadWeatherFile( const std::filesystem::path& path );
bool                         WriteWeatherFile( const std::filesystem::path& path, const WeatherFile& file );

struct SkiesFile
{
    constexpr static int Version{ 0 };
    constexpr static int RequiredVersion{ 0 };

    std::vector< SkyPreset > presets = {};
};

std::optional< SkiesFile > ReadSkiesFile( const std::filesystem::path& path );
bool                       WriteSkiesFile( const std::filesystem::path& path, const SkiesFile& file );
// the sky presets of an older skies.json as weathers, picked by sky name or "map:" entries
WeatherFile                WeatherFromSkies( const SkiesFile& skies );

// shared by the renderer (reads the active weather every frame) and the editor (edits it in place)
struct SkyRuntime
{
    std::filesystem::path           path; // weather.json
    std::optional< WeatherFile >    file;
    std::filesystem::file_time_type time{};
    bool                            loaded       = false;
    std::string                     activeSky    = {}; // the map's sky name
    std::string                     activeMap    = {}; // the map's name (for "map:" entries)
    std::string                     lookLikeMap  = {}; // whose entry counts while that map has none
    bool                            activeByMap  = false; // picked by a "map:" entry
    std::string                     zone         = {}; // the map or weather of the zone here, or that a trigger_weather asked for
    WeatherZones                    zones        = {}; // of this map
    float                           rainKind     = 0.0f; // of the rain where the player is
    WeatherZones::Place             here         = {}; // in them
    float                           camera[ 3 ]  = {};
    bool                            zonesCount   = false; // no trigger and no preview decides
    int                             activePreset = -1; // index into file->weathers
    std::string                     activeSource = {}; // "map", "sky name", "default"
    SkyPreset                       effective    = {}; // the active weather with the map's adjustments
    bool                            effectiveValid = false;
    bool                            dirty        = false; // edited, not saved
    bool                            strikeRequest = false; // editor: a lightning strike now
    float                           skyAmbient[ 3 ] = {}; // the sky's average color, lighting outdoor fog
};

}

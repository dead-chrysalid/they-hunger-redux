#pragma once

#include "SkyPresets.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>

namespace RTGL1
{

// Which place's weather is seen, and the way from one to the next (trigger_weather in the game).
// A name is a map's (its entry in weather.json) or a weather's. Empty: what the map itself has.
struct WeatherFade
{
    struct Look
    {
        std::string name;
        std::string sky; // the sky name of that map: its entry may leave the choice to it
        bool        operator==( const Look& ) const = default;
    };

    std::string map;
    std::string request; // as the game gave it
    Look        from;
    Look        to;
    Look        next; // asked for during a fade between two others
    bool        hasNext  = false;
    float       progress = 1.0f;
    float       seconds  = 0.0f;
    float       nextSeconds = 0.0f;
    double      lastTime = 0.0;
    bool        jumped   = false; // another weather at once, in this frame

    // how much of 'to' is seen; the same way back as there
    float Amount() const { return progress * progress * ( 3.0f - 2.0f * progress ); }
    bool  Fading() const { return progress < 1.0f; }

    void Update( const std::string& activeMap, const std::string& wanted, const Look& look, float fade, double now )
    {
        const bool otherMap = activeMap != map;
        const float dt      = float( std::clamp( now - lastTime, 0.0, 0.25 ) );
        lastTime            = now;
        jumped              = false;
        if( otherMap || ( wanted != request && fade <= 0.0f ) )
        {
            map      = activeMap;
            request  = wanted;
            from     = look;
            to       = look;
            hasNext  = false;
            progress = 1.0f;
            jumped   = true;
            return;
        }
        if( wanted != request )
        {
            request = wanted;
            if( look == to )
            {
                hasNext = false;
            }
            else if( !Fading() )
            {
                Start( look, fade );
            }
            else if( look == from )
            {
                // turned around
                std::swap( from, to );
                progress = 1.0f - progress;
                seconds  = fade;
                hasNext  = false;
            }
            else
            {
                next        = look;
                nextSeconds = fade;
                hasNext     = true;
            }
        }
        if( Fading() )
        {
            progress = std::min( progress + dt / std::max( seconds, 0.01f ), 1.0f );
            if( !Fading() && hasNext )
            {
                Start( next, nextSeconds );
                hasNext = false;
            }
        }
    }

private:
    void Start( const Look& look, float fade )
    {
        from     = to;
        to       = look;
        progress = 0.0f;
        seconds  = fade;
    }
};

// Numbers blend. What can't (the kind of rain, the moon, the skyline) changes halfway, faded out at that moment.
// The patterns of clouds and fog are both drawn meanwhile, see skyProc[ 20 ]: here they are b's.
inline SkyPreset BlendWeather( SkyPreset a, SkyPreset b, float t, float defaultSkyIntensity )
{
    auto prepare = [ & ]( SkyPreset& p ) {
        if( p.skyIntensity < 0.0f )
        {
            p.skyIntensity = defaultSkyIntensity;
        }
        if( p.fogIndoorAmbient[ 0 ] < 0.0f )
        {
            p.fogIndoorAmbient = p.fogAmbient;
        }
    };
    prepare( a );
    prepare( b );

    SkyPreset   r    = t < 0.5f ? a : b;
    const float hide = std::abs( 1.0f - 2.0f * t ); // 1 at the ends, 0 halfway
#define WF_F( n ) r.n = a.n + ( b.n - a.n ) * t;
#define WF_C( n )                                          \
    for( int i = 0; i < 3; i++ )                           \
    {                                                      \
        r.n[ i ] = a.n[ i ] + ( b.n[ i ] - a.n[ i ] ) * t; \
    }
    WEATHER_FLOAT_FIELDS( WF_F )
    WEATHER_COLOR_FIELDS( WF_C )
#undef WF_F
#undef WF_C

    r.cloudScale    = b.cloudScale;
    r.cloudSpeed    = b.cloudSpeed;
    r.cloudWind     = b.cloudWind;
    r.cloudStretch  = b.cloudStretch;
    r.cloudAltitude = b.cloudAltitude;
    r.fogPatchSize  = b.fogPatchSize;
    r.fogDrift      = b.fogDrift;

    const SkyPreset& seen = t < 0.5f ? a : b;
    r.rainKind            = seen.rainKind;
    if( a.rain <= 0.0f || b.rain <= 0.0f )
    {
        // only one of them is wet: its rain, softer or harder
        const SkyPreset& wet = a.rain > 0.0f ? a : b;
        r.rainKind           = wet.rainKind;
        r.rainLength         = wet.rainLength;
        r.rainBrightness     = wet.rainBrightness;
        r.rainAngle          = wet.rainAngle;
    }
    else if( int( a.rainKind + 0.5f ) != int( b.rainKind + 0.5f ) )
    {
        r.rain           = seen.rain * hide;
        r.rainLength     = seen.rainLength;
        r.rainBrightness = seen.rainBrightness;
        r.rainAngle      = seen.rainAngle;
    }
    if( a.moon != b.moon )
    {
        r.bodyIntensity = seen.bodyIntensity * hide;
        r.bodySize      = seen.bodySize;
        r.bodyColor     = seen.bodyColor;
    }
    if( a.silhouette != b.silhouette || a.forestDensity != b.forestDensity )
    {
        r.silhouetteHeight = seen.silhouetteHeight * hide;
        r.forestDensity    = seen.forestDensity;
    }
    if( a.starDensity != b.starDensity )
    {
        r.stars       = seen.stars * hide;
        r.starDensity = seen.starDensity;
    }
    return r;
}

// Things that move with time * speed would race while the speed changes: this keeps the distance covered.
struct WeatherClock
{
    float  factor = -1.0f;
    double offset = 0.0;

    // what to multiply the speed with
    float Factor( double time, float now, bool jump )
    {
        if( jump || factor < 0.0f )
        {
            offset = 0.0;
        }
        else if( now != factor )
        {
            offset += time * ( double( factor ) - double( now ) );
        }
        factor = now;
        return offset == 0.0 || time <= 0.0 ? now : float( double( now ) + offset / time );
    }
};

}

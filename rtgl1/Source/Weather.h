#pragma once

#include "SkyPresets.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <random>

namespace RTGL1
{

// Lightning timing and the flash it gives, for the active sky preset (rt/data/skies.json).
// The sky shader draws the flash and the bolt, the directional light flares with it, and the
// game reads the strikes back (rgUtilGetWeather) for thunder.
struct Weather
{
    // from the preset
    float                  rain       = 0.0f;
    float                  wind       = 0.0f;
    float                  brightness = 0.0f;
    std::array< float, 3 > color      = { 0.72f, 0.8f, 1.0f };

    // the current strike
    uint32_t               strikes     = 0;
    double                 strikeStart = -100.0;
    double                 nextStrike  = -1.0;
    float                  distance    = 1.0f; // 0 overhead .. 1 far away
    std::array< float, 3 > dir         = { 1.0f, 0.0f, 0.4f };
    float                  seed        = 0.0f;
    bool                   bolt        = false;
    int                    pulses      = 0;
    float                  pulseAt[ 4 ]  = {};
    float                  pulseAmp[ 4 ] = {};
    float                  pulseTau[ 4 ] = {};

    // per frame
    float flash     = 0.0f; // 0..1 how bright the sky and the world are lit
    float boltAlpha = 0.0f;

    std::mt19937 rng{ 1234567u };

    float Rand( float lo, float hi ) { return std::uniform_real_distribution< float >( lo, hi )( rng ); }

    void Strike( double now )
    {
        strikes++;
        strikeStart  = now;
        distance     = Rand( 0.0f, 1.0f );
        distance     = distance * distance * 0.85f + 0.15f * Rand( 0.0f, 1.0f ); // most of them far off
        const float az = Rand( 0.0f, 6.2831853f );
        const float el = Rand( 0.12f, 0.55f );
        dir          = { std::cos( az ) * std::cos( el ), std::sin( az ) * std::cos( el ), std::sin( el ) };
        seed         = Rand( 0.0f, 1000.0f );
        // a bolt you can see for the nearer ones; far strikes only light the clouds
        bolt         = distance < 0.75f && Rand( 0.0f, 1.0f ) < 0.8f;
        pulses       = 1 + int( Rand( 0.0f, 3.99f ) );
        float at     = 0.0f;
        for( int i = 0; i < pulses; i++ )
        {
            pulseAt[ i ]  = at;
            pulseAmp[ i ] = i == 0 ? 1.0f : Rand( 0.35f, 1.0f );
            pulseTau[ i ] = Rand( 0.04f, 0.09f );
            at += Rand( 0.06f, 0.2f );
        }
        // nearer strikes are brighter
        const float near = 1.0f - 0.65f * distance;
        for( int i = 0; i < pulses; i++ )
        {
            pulseAmp[ i ] *= near;
        }
    }

    void Update( double now, const SkyPreset* p, bool strikeRequest )
    {
        rain       = p ? std::clamp( p->rain, 0.0f, 1.0f ) : 0.0f;
        wind       = p ? std::clamp( p->stormWind, 0.0f, 1.0f ) : 0.0f;
        brightness = p ? std::max( p->lightningBrightness, 0.0f ) : 0.0f;
        if( p )
        {
            color = p->lightningColor;
        }
        const float often = p ? std::clamp( p->lightning, 0.0f, 1.0f ) : 0.0f;

        if( often > 0.0f || strikeRequest )
        {
            // seconds between strikes, on average: 45 at the lowest, 4 at the highest
            const float mean = 45.0f + ( 4.0f - 45.0f ) * std::sqrt( often );
            if( nextStrike < 0.0 || now < strikeStart )
            {
                nextStrike = now + Rand( 2.0f, mean );
            }
            if( strikeRequest || ( often > 0.0f && now >= nextStrike ) )
            {
                Strike( now );
                const float wait = -std::log( std::max( Rand( 0.0f, 1.0f ), 0.02f ) ) * mean;
                nextStrike       = now + std::max( 2.5f, wait );
            }
        }
        else
        {
            nextStrike = -1.0;
        }

        flash     = 0.0f;
        boltAlpha = 0.0f;
        const float t = float( now - strikeStart );
        if( t >= 0.0f && t < 2.0f )
        {
            for( int i = 0; i < pulses; i++ )
            {
                const float dt = t - pulseAt[ i ];
                if( dt < 0.0f )
                {
                    continue;
                }
                const float rise = std::min( 1.0f, dt / 0.012f );
                // a hard flash, then a little afterglow in the clouds
                const float e = pulseAmp[ i ] * rise * ( 0.85f * std::exp( -dt / pulseTau[ i ] ) + 0.15f * std::exp( -dt / 0.45f ) );
                flash          = std::max( flash, e );
                if( bolt )
                {
                    boltAlpha = std::max( boltAlpha, pulseAmp[ i ] * rise * std::exp( -dt / ( pulseTau[ i ] * 1.6f ) ) );
                }
            }
            flash     = std::min( flash, 1.0f );
            boltAlpha = std::min( boltAlpha, 1.0f );
        }
    }
};

}

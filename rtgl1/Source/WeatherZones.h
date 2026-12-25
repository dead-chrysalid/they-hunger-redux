// Copyright (c) 2026 They Hunger Redux contributors
// (license: see WeatherFade.h)

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace RTGL1
{

// rt/scenes/<map>/<map>.zones.json: which weather and which sun is where in a map that was put together
// from several places. It only depends on where the camera is: nothing to trigger, nothing to save.
struct WeatherZoneSun
{
    std::array< float, 3 > color     = { 1.0f, 1.0f, 1.0f };
    float                  intensity = 0.0f;  // as a directional light of a scene file
    float                  pitch     = -45.0f; // degrees, -90: straight down
    float                  yaw       = 0.0f;
};

struct WeatherZoneBox
{
    std::array< float, 3 > min = {};
    std::array< float, 3 > max = {};
};

struct WeatherZone
{
    std::string                     name;
    std::string                     weather; // a map's name (what weather.json has for it) or a weather's
    std::string                     sky;     // that map's sky name, for a map whose weather goes by it
    float                           blend = 768.0f; // units over which it goes over to its neighbours
    std::optional< WeatherZoneSun > sun; // none: the map's own
    std::vector< WeatherZoneBox >   boxes;
};

// a passage between two zones. Their weather mixes over 'blend' only near one: elsewhere there is rock between them
struct WeatherZoneLink
{
    std::string            a, b; // names of zones
    std::array< float, 3 > at = {};
};

struct WeatherZonesFile
{
    constexpr static int Version{ 1 };
    constexpr static int RequiredVersion{ 1 };

    int                        version = Version;
    std::vector< WeatherZone > zones;
    std::vector< WeatherZoneLink > links; // zones that are in none of them mix with every neighbour
};

std::optional< WeatherZonesFile > ReadWeatherZonesFile( const std::filesystem::path& path );
bool                              WriteWeatherZonesFile( const std::filesystem::path& path, const WeatherZonesFile& file );

struct WeatherZones
{
    std::filesystem::path           path;
    std::filesystem::file_time_type time{};
    std::string                     map;
    WeatherZonesFile                file;
    bool                            dirty = false; // edited, not saved

    // where the camera is: 'to' is seen with the share 'amount', 'from' with the rest
    struct Place
    {
        int   from   = -1;
        int   to     = -1;
        float amount = 0.0f;
        int   Main() const { return amount > 0.5f ? to : from; }
    };

    bool Any() const
    {
        return std::any_of( file.zones.begin(), file.zones.end(), []( const WeatherZone& z ) { return !z.boxes.empty(); } );
    }

    // < 0: inside
    static float Distance( const WeatherZoneBox& b, const float* p )
    {
        float inside = -1e30f, outside = 0.0f;
        for( int i = 0; i < 3; i++ )
        {
            const float d = std::max( b.min[ i ] - p[ i ], p[ i ] - b.max[ i ] );
            inside        = std::max( inside, d );
            outside += d > 0.0f ? d * d : 0.0f;
        }
        return inside > 0.0f ? std::sqrt( outside ) : inside;
    }

    // a box that lies in one of another zone is an island in it and wins there
    int Layer( int zone, const WeatherZoneBox& b ) const
    {
        int layer = 0;
        for( int i = 0; i < int( file.zones.size() ); i++ )
        {
            for( const auto& o : i == zone ? std::vector< WeatherZoneBox >{} : file.zones[ i ].boxes )
            {
                bool in = true, same = true;
                for( int k = 0; k < 3; k++ )
                {
                    in   = in && b.min[ k ] >= o.min[ k ] - 1.0f && b.max[ k ] <= o.max[ k ] + 1.0f;
                    same = same && std::abs( b.min[ k ] - o.min[ k ] ) < 1.0f && std::abs( b.max[ k ] - o.max[ k ] ) < 1.0f;
                }
                if( in && ( !same || i < zone ) )
                {
                    layer++;
                    break;
                }
            }
        }
        return layer;
    }

    // over how many units two zones go over into each other at this place
    float Blend( int a, int b, const float* p ) const
    {
        const auto& zones = file.zones;
        const float full  = std::max( std::min( zones[ a ].blend, zones[ b ].blend ), 1.0f );
        bool        hasA = false, hasB = false;
        float       nearest = 1e30f;
        for( const auto& l : file.links )
        {
            const bool a1 = l.a == zones[ a ].name, a2 = l.b == zones[ a ].name;
            const bool b1 = l.a == zones[ b ].name, b2 = l.b == zones[ b ].name;
            hasA = hasA || a1 || a2;
            hasB = hasB || b1 || b2;
            if( ( a1 && b2 ) || ( a2 && b1 ) )
            {
                const float d[] = { l.at[ 0 ] - p[ 0 ], l.at[ 1 ] - p[ 1 ], l.at[ 2 ] - p[ 2 ] };
                nearest         = std::min( nearest, std::sqrt( d[ 0 ] * d[ 0 ] + d[ 1 ] * d[ 1 ] + d[ 2 ] * d[ 2 ] ) );
            }
        }
        if( !hasA || !hasB )
        {
            return full;
        }
        constexpr float open = 1200.0f, closed = 2000.0f, wall = 64.0f;
        const float     t = std::clamp( ( closed - nearest ) / ( closed - open ), 0.0f, 1.0f );
        return std::min( full, wall + ( full - wall ) * t );
    }

    Place At( const float* p ) const
    {
        struct Near
        {
            int   zone = -1;
            float d    = 1e30f;
        };
        const auto smooth = []( float x ) {
            x = std::clamp( x, 0.0f, 1.0f );
            return x * x * ( 3.0f - 2.0f * x );
        };
        Near              ground, island;
        std::vector< Near > all;
        int  islandLayer = 0;
        for( int i = 0; i < int( file.zones.size() ); i++ )
        {
            Near mine{ i };
            for( const auto& b : file.zones[ i ].boxes )
            {
                const float d     = Distance( b, p );
                const int   layer = Layer( i, b );
                if( layer == 0 )
                {
                    mine.d = std::min( mine.d, d );
                }
                else if( d < file.zones[ i ].blend * 0.5f &&
                         ( layer > islandLayer || ( layer == islandLayer && d < island.d ) ) )
                {
                    island      = { i, d };
                    islandLayer = layer;
                }
            }
            if( mine.d < 1e30f )
            {
                all.push_back( mine );
            }
            if( mine.d < ground.d )
            {
                ground = mine;
            }
        }
        // the main one, another one, and how much of that is seen
        int   a = ground.zone, b = -1;
        float t = 0.0f;
        if( island.zone >= 0 )
        {
            b = a;
            a = island.zone;
            t = b < 0 ? 0.0f : 1.0f - smooth( 0.5f - island.d / std::max( file.zones[ a ].blend, 1.0f ) );
        }
        else
        {
            for( const Near& n : all )
            {
                if( n.zone != a )
                {
                    const float share = smooth( 0.5f - ( n.d - ground.d ) / ( 2.0f * Blend( a, n.zone, p ) ) );
                    if( share > t )
                    {
                        b = n.zone;
                        t = share;
                    }
                }
            }
        }
        if( t <= 0.0f || a == b )
        {
            return { a, a, 0.0f };
        }
        if( t >= 1.0f )
        {
            return { b, b, 0.0f };
        }
        // the same order from both sides: nothing jumps in the middle
        return a < b ? Place{ a, b, t } : Place{ b, a, 1.0f - t };
    }

    struct Sun
    {
        std::array< float, 3 > color; // times the intensity
        std::array< float, 3 > direction;
    };

    static Sun SunOf( const WeatherZoneSun& s )
    {
        const float p = s.pitch * 0.0174532925f, y = s.yaw * 0.0174532925f;
        return { { s.color[ 0 ] * s.intensity, s.color[ 1 ] * s.intensity, s.color[ 2 ] * s.intensity },
                 { std::cos( p ) * std::cos( y ), std::cos( p ) * std::sin( y ), std::sin( p ) } };
    }

    // none: the map's own sun
    std::optional< Sun > SunAt( const Place& at ) const
    {
        if( at.from < 0 || at.from >= int( file.zones.size() ) || at.to >= int( file.zones.size() ) )
        {
            return std::nullopt;
        }
        const auto &a = file.zones[ at.from ].sun, &b = file.zones[ at.to ].sun;
        if( !a || !b )
        {
            const auto& only = at.Main() == at.from ? a : b;
            return only ? std::optional( SunOf( *only ) ) : std::nullopt;
        }
        Sun       s = SunOf( *a );
        const Sun o = SunOf( *b );
        float     length = 0.0f;
        for( int i = 0; i < 3; i++ )
        {
            s.color[ i ] += ( o.color[ i ] - s.color[ i ] ) * at.amount;
            s.direction[ i ] += ( o.direction[ i ] - s.direction[ i ] ) * at.amount;
            length += s.direction[ i ] * s.direction[ i ];
        }
        length = std::sqrt( std::max( length, 1e-6f ) );
        for( float& d : s.direction )
        {
            d /= length;
        }
        return s;
    }
};

}

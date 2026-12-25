// Copyright (c) 2026 They Still Hunger contributors
// SPDX-License-Identifier: MIT

#include "MapEntityEditor.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <unordered_map>

#include "inventory_shared.h"

namespace RTGL1
{
namespace
{
constexpr float kCorpseAttachRadius = 28.0f;
constexpr float kCorpseAttachHeight = 48.0f;

// Legacy CBreakable::pSpawnObjects table (dlls/func_break.cpp)
const char* const kLegacyCrateObjects[] = {
    nullptr,           // 0
    "item_battery",    // 1
    "item_medkit",     // 2 (was item_adrenaline)
    "weapon_beretta",  // 3
    "ammo_9mm",        // 4
    "weapon_m4a1",     // 5
    "ammo_556x45mm",   // 6
    "weapon_tnt",      // 7
    "weapon_mossberg", // 8
    "ammo_12ga",       // 9
    "weapon_scout",    // 10
    "ammo_bolt",       // 11
    "weapon_deagle",   // 12
    "ammo_50ae",       // 13
    "weapon_tnt",      // 14
    "weapon_tnt",      // 15
    "ammo_battery",    // 16
    "weapon_tnt",      // 17
    "weapon_tnt",      // 18
    "weapon_tnt",      // 19
    nullptr,           // 20 (item_evilrat)
    "weapon_tesla",    // 21
    "weapon_g3sg1",    // 22
    "ammo_308win",     // 23
    "weapon_chainsaw", // 24
    "weapon_uzi",      // 25
    "ammo_9mm_uzi",    // 26
    "weapon_valvebat", // 27
    "weapon_fiveseven",// 28
    "ammo_57x28mm",    // 29
    "weapon_m60",      // 30
    "item_medkit",     // 31
    "weapon_awp",      // 32
    "ammo_308win",     // 33
};

bool StartsWithNoCase( std::string_view s, std::string_view prefix )
{
    if( s.size() < prefix.size() )
    {
        return false;
    }
    for( size_t i = 0; i < prefix.size(); ++i )
    {
        if( std::tolower( static_cast< unsigned char >( s[ i ] ) ) !=
            std::tolower( static_cast< unsigned char >( prefix[ i ] ) ) )
        {
            return false;
        }
    }
    return true;
}

bool EndsWithNoCase( std::string_view s, std::string_view suffix )
{
    if( s.size() < suffix.size() )
    {
        return false;
    }
    const size_t off = s.size() - suffix.size();
    for( size_t i = 0; i < suffix.size(); ++i )
    {
        if( std::tolower( static_cast< unsigned char >( s[ off + i ] ) ) !=
            std::tolower( static_cast< unsigned char >( suffix[ i ] ) ) )
        {
            return false;
        }
    }
    return true;
}

bool EqualsNoCase( std::string_view a, std::string_view b )
{
    if( a.size() != b.size() )
    {
        return false;
    }
    for( size_t i = 0; i < a.size(); ++i )
    {
        if( std::tolower( static_cast< unsigned char >( a[ i ] ) ) !=
            std::tolower( static_cast< unsigned char >( b[ i ] ) ) )
        {
            return false;
        }
    }
    return true;
}

bool IsLayoutPickupClass( std::string_view cls )
{
    if( StartsWithNoCase( cls, "weapon_" ) || StartsWithNoCase( cls, "ammo_" ) )
    {
        return true;
    }
    return EqualsNoCase( cls, "item_adrenaline" ) || EqualsNoCase( cls, "item_healthkit" ) ||
           EqualsNoCase( cls, "item_medkit" ) || EqualsNoCase( cls, "item_grenade" ) ||
           EqualsNoCase( cls, "item_battery" );
}

bool IsCorpseClass( std::string_view cls )
{
    return EndsWithNoCase( cls, "_dead" ) &&
           ( StartsWithNoCase( cls, "monster_" ) || StartsWithNoCase( cls, "einar_" ) );
}

std::array< float, 3 > ParseVec3( const std::string& s )
{
    std::array< float, 3 > out{ 0.0f, 0.0f, 0.0f };
    std::istringstream     iss( s );
    iss >> out[ 0 ] >> out[ 1 ] >> out[ 2 ];
    return out;
}

std::string Trim( std::string_view sv )
{
    size_t a = 0;
    while( a < sv.size() && std::isspace( static_cast< unsigned char >( sv[ a ] ) ) )
    {
        ++a;
    }
    size_t b = sv.size();
    while( b > a && std::isspace( static_cast< unsigned char >( sv[ b - 1 ] ) ) )
    {
        --b;
    }
    return std::string( sv.substr( a, b - a ) );
}

struct BspLump
{
    int32_t offset;
    int32_t length;
};

struct BspModel
{
    float   mins[ 3 ];
    float   maxs[ 3 ];
    float   origin[ 3 ];
    int32_t headnode[ 4 ];
    int32_t visleafs;
    int32_t firstface;
    int32_t numfaces;
};

struct BspEntityBlock
{
    std::unordered_map< std::string, std::string > kv;
};

std::vector< BspEntityBlock > ParseBspEntityText( const std::string& text )
{
    std::vector< BspEntityBlock > blocks;
    size_t                        i = 0;
    const size_t                  n = text.size();

    auto skipWs = [ & ]() {
        while( i < n && ( std::isspace( static_cast< unsigned char >( text[ i ] ) ) ||
                          text[ i ] == '\0' ) )
        {
            ++i;
        }
    };
    auto readQuoted = [ & ]( std::string& out ) -> bool {
        skipWs();
        if( i >= n || text[ i ] != '"' )
        {
            return false;
        }
        ++i;
        const size_t start = i;
        while( i < n && text[ i ] != '"' )
        {
            ++i;
        }
        out.assign( text.data() + start, i - start );
        if( i < n && text[ i ] == '"' )
        {
            ++i;
        }
        return true;
    };

    while( i < n )
    {
        skipWs();
        if( i >= n )
        {
            break;
        }
        if( text[ i ] != '{' )
        {
            ++i;
            continue;
        }
        ++i;
        BspEntityBlock block;
        while( i < n )
        {
            skipWs();
            if( i >= n || text[ i ] == '}' )
            {
                if( i < n )
                {
                    ++i;
                }
                break;
            }
            std::string key, val;
            if( !readQuoted( key ) || !readQuoted( val ) )
            {
                while( i < n && text[ i ] != '}' )
                {
                    ++i;
                }
                if( i < n )
                {
                    ++i;
                }
                break;
            }
            block.kv[ std::move( key ) ] = std::move( val );
        }
        if( !block.kv.empty() )
        {
            blocks.push_back( std::move( block ) );
        }
    }
    return blocks;
}

bool LoadBspEntities( const std::filesystem::path& bspPath,
                      MapEntityDocument&           doc,
                      std::vector< PickupEntry >&  fallbackPickups )
{
    std::ifstream file( bspPath, std::ios::binary );
    if( !file )
    {
        return false;
    }

    int32_t version = 0;
    BspLump lumps[ 15 ]{};
    file.read( reinterpret_cast< char* >( &version ), sizeof( version ) );
    file.read( reinterpret_cast< char* >( lumps ), sizeof( lumps ) );
    if( !file || version != 30 )
    {
        return false;
    }

    // LUMP_ENTITIES = 0, LUMP_MODELS = 14
    const BspLump entLump   = lumps[ 0 ];
    const BspLump modelLump = lumps[ 14 ];
    if( entLump.length <= 0 || entLump.offset < 0 )
    {
        return false;
    }

    std::string entText( static_cast< size_t >( entLump.length ), '\0' );
    file.seekg( entLump.offset, std::ios::beg );
    file.read( entText.data(), entLump.length );

    std::vector< BspModel > models;
    if( modelLump.length > 0 && modelLump.offset >= 0 )
    {
        const size_t count = static_cast< size_t >( modelLump.length ) / sizeof( BspModel );
        models.resize( count );
        file.seekg( modelLump.offset, std::ios::beg );
        file.read( reinterpret_cast< char* >( models.data() ),
                   static_cast< std::streamsize >( count * sizeof( BspModel ) ) );
    }

    const auto blocks = ParseBspEntityText( entText );
    for( const auto& block : blocks )
    {
        auto clsIt = block.kv.find( "classname" );
        if( clsIt == block.kv.end() )
        {
            continue;
        }
        const std::string& cls = clsIt->second;

        if( EqualsNoCase( cls, "func_breakable" ) )
        {
            auto modIt = block.kv.find( "model" );
            if( modIt == block.kv.end() || modIt->second.empty() || modIt->second[ 0 ] != '*' )
            {
                continue;
            }
            const int modelIdx = std::atoi( modIt->second.c_str() + 1 );
            if( modelIdx <= 0 || modelIdx >= static_cast< int >( models.size() ) )
            {
                continue;
            }
            // Only include breakables that look like crates/boxes (wood/metal or have spawnobject)
            // Keep all func_breakable brush entities with valid models, but prioritize those with
            // spawnobject or non-glass material if needed; actually listing all breakables with
            // spawnobject > 0 OR material != 0 (glass) keeps the list clean while including empty crates!
            int material    = 0;
            int spawnobject = 0;
            if( auto it = block.kv.find( "material" ); it != block.kv.end() )
            {
                material = std::atoi( it->second.c_str() );
            }
            if( auto it = block.kv.find( "spawnobject" ); it != block.kv.end() )
            {
                spawnobject = std::atoi( it->second.c_str() );
            }
            // Skip glass windows (material == 0) unless they explicitly drop an object
            if( material == 0 && spawnobject == 0 )
            {
                continue;
            }

            std::array< float, 3 > entOrigin{ 0.0f, 0.0f, 0.0f };
            if( auto it = block.kv.find( "origin" ); it != block.kv.end() )
            {
                entOrigin = ParseVec3( it->second );
            }
            const BspModel& m = models[ modelIdx ];
            CrateEntry      crate;
            crate.model   = modIt->second;
            crate.fromBsp = true;
            for( int k = 0; k < 3; ++k )
            {
                crate.mins[ k ]   = m.mins[ k ] + entOrigin[ k ];
                crate.maxs[ k ]   = m.maxs[ k ] + entOrigin[ k ];
                crate.center[ k ] = 0.5f * ( crate.mins[ k ] + crate.maxs[ k ] );
            }
            if( spawnobject > 0 &&
                spawnobject < static_cast< int >( std::size( kLegacyCrateObjects ) ) &&
                kLegacyCrateObjects[ spawnobject ] )
            {
                crate.contents = kLegacyCrateObjects[ spawnobject ];
            }
            doc.state.crates.push_back( std::move( crate ) );
        }
        else if( IsCorpseClass( cls ) )
        {
            CorpseEntry corpse;
            corpse.isBsp     = true;
            corpse.classname = cls;
            if( auto it = block.kv.find( "origin" ); it != block.kv.end() )
            {
                corpse.origOrigin = ParseVec3( it->second );
                corpse.origin     = corpse.origOrigin;
            }
            if( auto it = block.kv.find( "angles" ); it != block.kv.end() )
            {
                auto a         = ParseVec3( it->second );
                corpse.origYaw = a[ 1 ];
                corpse.yaw     = a[ 1 ];
            }
            else if( auto it2 = block.kv.find( "angle" ); it2 != block.kv.end() )
            {
                corpse.origYaw = std::strtof( it2->second.c_str(), nullptr );
                corpse.yaw     = corpse.origYaw;
            }
            if( auto it = block.kv.find( "pose" ); it != block.kv.end() )
            {
                corpse.pose = std::atoi( it->second.c_str() );
            }
            doc.state.corpses.push_back( std::move( corpse ) );
        }
        else if( IsLayoutPickupClass( cls ) )
        {
            PickupEntry p;
            p.skill     = "all";
            p.classname = cls;
            if( auto it = block.kv.find( "origin" ); it != block.kv.end() )
            {
                p.origin = ParseVec3( it->second );
            }
            if( auto it = block.kv.find( "angles" ); it != block.kv.end() )
            {
                p.yaw = ParseVec3( it->second )[ 1 ];
            }
            else if( auto it2 = block.kv.find( "angle" ); it2 != block.kv.end() )
            {
                p.yaw = std::strtof( it2->second.c_str(), nullptr );
            }
            if( auto it = block.kv.find( "target" ); it != block.kv.end() )
            {
                p.target = it->second;
            }
            if( auto it = block.kv.find( "targetname" ); it != block.kv.end() )
            {
                p.targetname = it->second;
            }
            fallbackPickups.push_back( std::move( p ) );
        }
    }
    return true;
}

std::string FormatFloat( float v )
{
    if( std::fabs( v - std::round( v ) ) < 0.05f )
    {
        return std::to_string( static_cast< int >( std::round( v ) ) );
    }
    char buf[ 32 ];
    std::snprintf( buf, sizeof( buf ), "%.1f", v );
    return buf;
}

} // namespace

const std::vector< EntityCatalogItem >& GetPickupCatalog()
{
    static const std::vector< EntityCatalogItem > others = {
        // Ammo
        { "ammo_9mm", "9mm Clip", MapEntityCategory::Ammo },
        { "ammo_9mm_box", "9mm Box", MapEntityCategory::Ammo },
        { "ammo_9mm_loose", "9mm Loose", MapEntityCategory::Ammo },
        { "ammo_12ga", "12ga Shells", MapEntityCategory::Ammo },
        { "ammo_45acp", ".45 ACP (Tommy)", MapEntityCategory::Ammo },
        { "ammo_455", ".455 Webley", MapEntityCategory::Ammo },
        { "ammo_792mm", "7.92mm (K43)", MapEntityCategory::Ammo },
        { "ammo_fuel", "Chainsaw Fuel", MapEntityCategory::Ammo },
        // Medkits & items
        { "item_medkit", "Medkit", MapEntityCategory::Medkit },
        { "item_battery", "Armor / Battery", MapEntityCategory::Medkit },
    };
    // weapons and key items are in the table of the game: what is added there is here as well
    static const std::vector< EntityCatalogItem > catalog = [] {
        std::vector< EntityCatalogItem > all;
        for( const InventoryItemDef& def : g_InventoryItems )
        {
            if( def.kind == INV_KIND_WEAPON ) all.push_back( { def.key, def.name, MapEntityCategory::Weapon } );
        }
        all.insert( all.end(), others.begin(), others.end() );
        static std::vector< std::string > names; // the list only has pointers
        names.reserve( INV_COUNT );
        for( const InventoryItemDef& def : g_InventoryItems )
        {
            if( def.id == INV_NONE || def.kind != INV_KIND_KEY ) continue;
            names.push_back( std::string( "item_" ) + def.key );
            all.push_back( { names.back().c_str(), def.name, MapEntityCategory::Medkit } );
        }
        return all;
    }();
    return catalog;
}

const std::vector< EntityCatalogItem >& GetCorpseCatalog()
{
    static const std::vector< EntityCatalogItem > catalog = {
        { "monster_scientist_dead", "Dead Scientist", MapEntityCategory::Other },
        { "monster_barney_dead", "Dead Cop (Barney)", MapEntityCategory::Other },
        { "monster_hgrunt_dead", "Dead Soldier", MapEntityCategory::Other },
        { "monster_hevsuit_dead", "Dead HEV", MapEntityCategory::Other },
        { "einar_civ_dead", "Dead Civilian", MapEntityCategory::Other },
    };
    return catalog;
}

MapEntityCategory ClassifyPickupClass( std::string_view classname )
{
    if( StartsWithNoCase( classname, "weapon_" ) )
    {
        return MapEntityCategory::Weapon;
    }
    if( StartsWithNoCase( classname, "ammo_" ) )
    {
        return MapEntityCategory::Ammo;
    }
    if( EqualsNoCase( classname, "item_medkit" ) || EqualsNoCase( classname, "item_healthkit" ) ||
        EqualsNoCase( classname, "item_adrenaline" ) || EqualsNoCase( classname, "item_battery" ) )
    {
        return MapEntityCategory::Medkit;
    }
    return MapEntityCategory::Other;
}

const char* PrettyEntityLabel( std::string_view classname )
{
    for( const auto& item : GetPickupCatalog() )
    {
        if( EqualsNoCase( classname, item.classname ) )
        {
            return item.label;
        }
    }
    for( const auto& item : GetCorpseCatalog() )
    {
        if( EqualsNoCase( classname, item.classname ) )
        {
            return item.label;
        }
    }
    return nullptr;
}

MapEntityDocument LoadMapEntities( const std::filesystem::path& overrideFolder,
                                   std::string_view             mapName )
{
    MapEntityDocument doc;
    if( mapName.empty() )
    {
        return doc;
    }

    // overrideFolder is typically "rt/" (with a trailing separator); strip trailing
    // slash before taking parent_path() so we land at "<runtime>/HungerRedux".
    std::filesystem::path ovrd = overrideFolder.lexically_normal();
    if( !ovrd.empty() && ovrd.filename().empty() )
    {
        ovrd = ovrd.parent_path();
    }
    const auto gameDir = ovrd.parent_path() / "HungerRedux";
    doc.bspFile        = gameDir / "maps" / ( std::string( mapName ) + ".bsp" );
    doc.pickupsFile    = gameDir / "pickups" / ( std::string( mapName ) + ".txt" );

    std::vector< PickupEntry > fallbackPickups;
    doc.bspLoaded = LoadBspEntities( doc.bspFile, doc, fallbackPickups );

    std::ifstream file( doc.pickupsFile );
    if( !file )
    {
        doc.fromFile      = false;
        doc.state.pickups = std::move( fallbackPickups );
        doc.headerComments.push_back( "// " + std::string( mapName ) +
                                      " pickups, edited in F10 Map Entities editor." );
        doc.headerComments.push_back(
            "// <skill> <classname> <x> <y> <z> [yaw] [target=] [targetname=]   |   <skill> crate <*model> <classname|none>" );
        return doc;
    }

    doc.fromFile = true;
    // When a pickups file exists, crates not listed in the file drop nothing (per pickup_layout.cpp)
    for( auto& c : doc.state.crates )
    {
        c.contents.clear();
        c.hasOverride = false;
    }

    std::string line;
    bool        inHeader = true;
    while( std::getline( file, line ) )
    {
        if( !line.empty() && line.back() == '\r' )
        {
            line.pop_back();
        }
        const std::string trimmed = Trim( line );
        if( trimmed.empty() )
        {
            continue;
        }
        if( trimmed.rfind( "//", 0 ) == 0 )
        {
            if( inHeader )
            {
                doc.headerComments.push_back( trimmed );
            }
            continue;
        }
        inHeader = false;

        std::string comment;
        std::string code = line;
        if( const size_t pos = line.find( "//" ); pos != std::string::npos )
        {
            comment = Trim( std::string_view( line ).substr( pos + 2 ) );
            code    = line.substr( 0, pos );
        }

        std::istringstream         iss( code );
        std::vector< std::string > tokens;
        std::string                tok;
        while( iss >> tok )
        {
            tokens.push_back( std::move( tok ) );
        }
        if( tokens.size() < 4 )
        {
            continue;
        }

        if( EqualsNoCase( tokens[ 1 ], "crate" ) && tokens.size() >= 4 )
        {
            const std::string& model    = tokens[ 2 ];
            const std::string  contents = EqualsNoCase( tokens[ 3 ], "none" ) ? "" : tokens[ 3 ];
            bool               matched  = false;
            for( auto& c : doc.state.crates )
            {
                if( EqualsNoCase( c.model, model ) )
                {
                    c.skill       = tokens[ 0 ];
                    c.contents    = contents;
                    c.hasOverride = true;
                    matched       = true;
                    break;
                }
            }
            if( !matched )
            {
                CrateEntry c;
                c.model       = model;
                c.skill       = tokens[ 0 ];
                c.contents    = contents;
                c.fromBsp     = false;
                c.hasOverride = true;
                doc.state.crates.push_back( std::move( c ) );
            }
        }
        else if( EqualsNoCase( tokens[ 1 ], "corpse_move" ) && tokens.size() >= 9 )
        {
            const float ox = std::strtof( tokens[ 2 ].c_str(), nullptr );
            const float oy = std::strtof( tokens[ 3 ].c_str(), nullptr );
            const float oz = std::strtof( tokens[ 4 ].c_str(), nullptr );
            for( auto& corpse : doc.state.corpses )
            {
                if( !corpse.isBsp )
                {
                    continue;
                }
                const float dx = corpse.origOrigin[ 0 ] - ox;
                const float dy = corpse.origOrigin[ 1 ] - oy;
                const float dz = corpse.origOrigin[ 2 ] - oz;
                if( dx * dx + dy * dy + dz * dz < 16.0f )
                {
                    corpse.origin[ 0 ] = std::strtof( tokens[ 5 ].c_str(), nullptr );
                    corpse.origin[ 1 ] = std::strtof( tokens[ 6 ].c_str(), nullptr );
                    corpse.origin[ 2 ] = std::strtof( tokens[ 7 ].c_str(), nullptr );
                    corpse.yaw         = std::strtof( tokens[ 8 ].c_str(), nullptr );
                    break;
                }
            }
        }
        else if( EqualsNoCase( tokens[ 1 ], "corpse_del" ) && tokens.size() >= 5 )
        {
            const float ox = std::strtof( tokens[ 2 ].c_str(), nullptr );
            const float oy = std::strtof( tokens[ 3 ].c_str(), nullptr );
            const float oz = std::strtof( tokens[ 4 ].c_str(), nullptr );
            for( auto& corpse : doc.state.corpses )
            {
                if( !corpse.isBsp )
                {
                    continue;
                }
                const float dx = corpse.origOrigin[ 0 ] - ox;
                const float dy = corpse.origOrigin[ 1 ] - oy;
                const float dz = corpse.origOrigin[ 2 ] - oz;
                if( dx * dx + dy * dy + dz * dz < 16.0f )
                {
                    corpse.deleted = true;
                    break;
                }
            }
        }
        else if( EqualsNoCase( tokens[ 1 ], "corpse_add" ) && tokens.size() >= 6 )
        {
            CorpseEntry corpse;
            corpse.isBsp       = false;
            corpse.classname   = tokens[ 2 ];
            corpse.origin[ 0 ] = std::strtof( tokens[ 3 ].c_str(), nullptr );
            corpse.origin[ 1 ] = std::strtof( tokens[ 4 ].c_str(), nullptr );
            corpse.origin[ 2 ] = std::strtof( tokens[ 5 ].c_str(), nullptr );
            corpse.origOrigin  = corpse.origin;
            for( size_t i = 6; i < tokens.size(); ++i )
            {
                if( StartsWithNoCase( tokens[ i ], "pose=" ) )
                {
                    corpse.pose = std::atoi( tokens[ i ].c_str() + 5 );
                }
                else if( i == 6 )
                {
                    corpse.yaw     = std::strtof( tokens[ i ].c_str(), nullptr );
                    corpse.origYaw = corpse.yaw;
                }
            }
            doc.state.corpses.push_back( std::move( corpse ) );
        }
        else if( tokens.size() >= 5 )
        {
            PickupEntry p;
            p.skill       = tokens[ 0 ];
            p.classname   = tokens[ 1 ];
            p.origin[ 0 ] = std::strtof( tokens[ 2 ].c_str(), nullptr );
            p.origin[ 1 ] = std::strtof( tokens[ 3 ].c_str(), nullptr );
            p.origin[ 2 ] = std::strtof( tokens[ 4 ].c_str(), nullptr );
            p.comment     = comment;
            for( size_t i = 5; i < tokens.size(); ++i )
            {
                if( StartsWithNoCase( tokens[ i ], "target=" ) )
                {
                    p.target = tokens[ i ].substr( 7 );
                }
                else if( StartsWithNoCase( tokens[ i ], "targetname=" ) )
                {
                    p.targetname = tokens[ i ].substr( 11 );
                }
                else if( i == 5 )
                {
                    p.yaw = std::strtof( tokens[ i ].c_str(), nullptr );
                }
            }
            doc.state.pickups.push_back( std::move( p ) );
        }
    }
    return doc;
}

bool SaveMapEntities( const MapEntityDocument& doc, std::string& errorOut )
{
    if( doc.pickupsFile.empty() )
    {
        errorOut = "No map loaded";
        return false;
    }

    std::error_code ec;
    std::filesystem::create_directories( doc.pickupsFile.parent_path(), ec );

    std::ostringstream out;
    if( !doc.headerComments.empty() )
    {
        for( const auto& c : doc.headerComments )
        {
            out << c << "\n";
        }
    }
    else
    {
        out << "// <skill> <classname> <x> <y> <z> [yaw] [target=] [targetname=]   |   <skill> crate <*model> <classname|none>\n";
    }

    // 1. Pickups
    for( const auto& p : doc.state.pickups )
    {
        out << std::left << std::setw( 7 ) << p.skill << std::setw( 19 ) << p.classname
            << FormatFloat( p.origin[ 0 ] ) << " " << FormatFloat( p.origin[ 1 ] ) << " "
            << FormatFloat( p.origin[ 2 ] ) << " " << FormatFloat( p.yaw );
        if( !p.target.empty() )
        {
            out << " target=" << p.target;
        }
        if( !p.targetname.empty() )
        {
            out << " targetname=" << p.targetname;
        }
        if( !p.comment.empty() )
        {
            out << "   // " << p.comment;
        }
        out << "\n";
    }

    // 2. Crates (only write crates that have non-empty contents)
    for( const auto& c : doc.state.crates )
    {
        if( c.contents.empty() )
        {
            continue;
        }
        out << std::left << std::setw( 7 ) << c.skill << "crate " << std::setw( 8 ) << c.model
            << c.contents << "\n";
    }

    // 3. Corpse overrides / additions
    for( const auto& corpse : doc.state.corpses )
    {
        if( corpse.isBsp )
        {
            if( corpse.deleted )
            {
                out << "all    corpse_del " << FormatFloat( corpse.origOrigin[ 0 ] ) << " "
                    << FormatFloat( corpse.origOrigin[ 1 ] ) << " "
                    << FormatFloat( corpse.origOrigin[ 2 ] ) << "\n";
            }
            else
            {
                const float dx   = corpse.origin[ 0 ] - corpse.origOrigin[ 0 ];
                const float dy   = corpse.origin[ 1 ] - corpse.origOrigin[ 1 ];
                const float dz   = corpse.origin[ 2 ] - corpse.origOrigin[ 2 ];
                const float dyaw = std::fabs( corpse.yaw - corpse.origYaw );
                if( dx * dx + dy * dy + dz * dz > 0.25f || dyaw > 0.25f )
                {
                    out << "all    corpse_move " << FormatFloat( corpse.origOrigin[ 0 ] ) << " "
                        << FormatFloat( corpse.origOrigin[ 1 ] ) << " "
                        << FormatFloat( corpse.origOrigin[ 2 ] ) << " "
                        << FormatFloat( corpse.origin[ 0 ] ) << " "
                        << FormatFloat( corpse.origin[ 1 ] ) << " "
                        << FormatFloat( corpse.origin[ 2 ] ) << " "
                        << FormatFloat( corpse.yaw ) << "\n";
                }
            }
        }
        else if( !corpse.deleted )
        {
            out << "all    corpse_add " << corpse.classname << " "
                << FormatFloat( corpse.origin[ 0 ] ) << " " << FormatFloat( corpse.origin[ 1 ] )
                << " " << FormatFloat( corpse.origin[ 2 ] ) << " " << FormatFloat( corpse.yaw );
            if( corpse.pose > 0 )
            {
                out << " pose=" << corpse.pose;
            }
            out << "\n";
        }
    }

    const auto tmpPath = doc.pickupsFile.string() + ".tmp";
    {
        std::ofstream f( tmpPath, std::ios::binary | std::ios::trunc );
        if( !f )
        {
            errorOut = "Can't open " + tmpPath + " for writing";
            return false;
        }
        const std::string content = out.str();
        f.write( content.data(), static_cast< std::streamsize >( content.size() ) );
        if( !f )
        {
            errorOut = "Write failed for " + tmpPath;
            return false;
        }
    }
    std::filesystem::rename( tmpPath, doc.pickupsFile, ec );
    if( ec )
    {
        // Fallback: direct overwrite on Windows if rename over existing fails
        std::filesystem::remove( doc.pickupsFile, ec );
        ec.clear();
        std::filesystem::rename( tmpPath, doc.pickupsFile, ec );
        if( ec )
        {
            errorOut = "Failed to replace " + doc.pickupsFile.string() + ": " + ec.message();
            return false;
        }
    }
    return true;
}

std::vector< int > FindCorpseLootIndices( const MapEntityState& state, int corpseIndex )
{
    std::vector< int > result;
    if( corpseIndex < 0 || corpseIndex >= static_cast< int >( state.corpses.size() ) )
    {
        return result;
    }
    const auto& corpse = state.corpses[ corpseIndex ];
    if( corpse.deleted )
    {
        return result;
    }
    for( int i = 0; i < static_cast< int >( state.pickups.size() ); ++i )
    {
        const auto& p  = state.pickups[ i ];
        const float dx = p.origin[ 0 ] - corpse.origin[ 0 ];
        const float dy = p.origin[ 1 ] - corpse.origin[ 1 ];
        const float dz = std::fabs( p.origin[ 2 ] - corpse.origin[ 2 ] );
        if( dx * dx + dy * dy <= kCorpseAttachRadius * kCorpseAttachRadius &&
            dz <= kCorpseAttachHeight )
        {
            result.push_back( i );
        }
    }
    return result;
}

int FindOwnerCorpseIndex( const MapEntityState& state, int pickupIndex )
{
    if( pickupIndex < 0 || pickupIndex >= static_cast< int >( state.pickups.size() ) )
    {
        return -1;
    }
    const auto& p = state.pickups[ pickupIndex ];
    for( int c = 0; c < static_cast< int >( state.corpses.size() ); ++c )
    {
        const auto& corpse = state.corpses[ c ];
        if( corpse.deleted )
        {
            continue;
        }
        const float dx = p.origin[ 0 ] - corpse.origin[ 0 ];
        const float dy = p.origin[ 1 ] - corpse.origin[ 1 ];
        const float dz = std::fabs( p.origin[ 2 ] - corpse.origin[ 2 ] );
        if( dx * dx + dy * dy <= kCorpseAttachRadius * kCorpseAttachRadius &&
            dz <= kCorpseAttachHeight )
        {
            return c;
        }
    }
    return -1;
}

} // namespace RTGL1

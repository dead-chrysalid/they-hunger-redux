// Copyright (c) 2026 They Still Hunger contributors
// SPDX-License-Identifier: MIT

#pragma once

#include <array>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace RTGL1
{

enum class MapEntityCategory
{
    Weapon,
    Ammo,
    Medkit,
    Other,
};

struct EntityCatalogItem
{
    const char*       classname;
    const char*       label;
    MapEntityCategory category;
};

struct PickupEntry
{
    std::string          skill{ "all" }; // all, easy, normal
    std::string          classname;
    std::array< float, 3 > origin{};
    float                yaw{};
    std::string          target;
    std::string          targetname;
    std::string          comment;
};

struct CrateEntry
{
    std::string          model; // e.g. "*42"
    std::array< float, 3 > center{};
    std::array< float, 3 > mins{};
    std::array< float, 3 > maxs{};
    std::string          skill{ "all" };
    std::string          contents; // empty = none
    bool                 fromBsp{};
    bool                 hasOverride{};
};

struct CorpseEntry
{
    bool                 isBsp{ true };
    bool                 deleted{};
    std::string          classname{ "monster_scientist_dead" };
    std::array< float, 3 > origOrigin{};
    float                origYaw{};
    std::array< float, 3 > origin{};
    float                yaw{};
    int                  pose{};
};

struct MapEntityState
{
    std::vector< PickupEntry > pickups;
    std::vector< CrateEntry >  crates;
    std::vector< CorpseEntry > corpses;
};

struct MapEntityDocument
{
    std::filesystem::path    pickupsFile;
    std::filesystem::path    bspFile;
    std::vector< std::string > headerComments;
    bool                     fromFile{};
    bool                     bspLoaded{};
    MapEntityState           state;
};

// Canonical catalogs for the editor UI
const std::vector< EntityCatalogItem >& GetPickupCatalog();
const std::vector< EntityCatalogItem >& GetCorpseCatalog();
MapEntityCategory                       ClassifyPickupClass( std::string_view classname );
const char*                             PrettyEntityLabel( std::string_view classname );

// Load BSP entities (crates, corpses, fallback pickups) + HungerRedux/pickups/<map>.txt
MapEntityDocument LoadMapEntities( const std::filesystem::path& overrideFolder,
                                   std::string_view             mapName );

// Save back to HungerRedux/pickups/<map>.txt (atomic write)
bool SaveMapEntities( const MapEntityDocument& doc, std::string& errorOut );

// Indices into state.pickups that lie inside corpseIndex (matches dlls/corpse_loot.cpp)
std::vector< int > FindCorpseLootIndices( const MapEntityState& state, int corpseIndex );

// Returns corpse index if pickupIndex is attached to a non-deleted corpse, else -1
int FindOwnerCorpseIndex( const MapEntityState& state, int pickupIndex );

} // namespace RTGL1

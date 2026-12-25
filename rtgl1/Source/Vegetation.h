// Copyright (c) 2026 They Hunger Redux contributors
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
#pragma once

#include "LightmapUnwrap.h"
#include "RTGL1/RTGL1.h"

#include <array>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace RTGL1
{

// rt/data/vegetation.json: procedural vegetation generated on scene import.

// Grass grows on the static scene's upward-facing triangles of these textures.
struct VegetationGrassMaterial
{
    // texture base name, e.g. "nm_outside7" (matches "#maps/nm_outside7.mip")
    std::string texture = {};
    // clump density multiplier
    float density = 1.0f;
    // blade height multiplier
    float height = 1.0f;
};

// a converted tree model, rt/data/vegetation/models/<model>.<variant>.vegm (tools: mdl2veg.py)
struct VegetationModelRef
{
    std::string model    = {};
    float       weight   = 1.0f;
    float       scaleMin = 0.9f;
    float       scaleMax = 1.15f;
};

struct VegetationModelSet
{
    std::string                       name   = {};
    std::vector< VegetationModelRef > models = {};
};

struct VegetationMapSettings
{
    std::string             map = {};
    std::optional< bool >   grass;
    std::optional< float >  grassDensity;
    std::optional< float >  grassHeight;
    std::optional< float >  grassCoverage;
    std::optional< bool >   forest;
    std::optional< bool >   trees;
    // "conifer", "broadleaf" or "mixed"
    std::optional< std::string > treeStyle;
    std::optional< std::string > treeSet;
    std::optional< std::string > forestSet;
    std::optional< float >       forestSpacing;
    // a map with the same forest walls (a later level that reuses an earlier one): the band is
    // grown exactly as in that map, for the walls this one has, so its cleanup marks fit
    std::optional< std::string > forestFrom;
};

struct VegetationConfig
{
    constexpr static int Version{ 0 };
    constexpr static int RequiredVersion{ 0 };

    bool  grass         = true;
    bool  grassWind     = true;
    // chunk size of the wind-animated grass (world units); only chunks within
    // grassWindRadius of the camera are animated each frame
    float grassWindChunk  = 768.0f;
    float grassWindRadius = 2000.0f;
    // clumps per 1000 square units at density 1
    float grassDensity  = 8.0f;
    // base blade height in world units
    float grassHeight   = 14.0f;
    // [0..1] fraction of the ground that the patch noise covers
    float grassCoverage = 0.6f;
    // patch noise frequency, 1 / world units
    float grassNoiseScale = 0.004f;
    // upper bound of blades per map; the density is scaled down to fit
    uint32_t grassMaxBlades = 160000;

    // "Forest walls": brushes with these (alpha-tested tree card) textures get rows of
    // low-poly conifers behind them
    bool                       forest = true;
    std::vector< std::string > forestTextures = {};
    // depth of the band of trees behind a wall, in world units
    float forestDepth = 320.0f;
    // average distance between trees in the band
    float forestSpacing = 52.0f;
    // tree height relative to the wall's height
    float forestHeight = 1.15f;
    // candidate textures (base names) for needles and bark; the first one the map has is used
    std::vector< std::string > forestFoliageTextures = {};
    std::vector< std::string > forestBarkTextures    = {};
    // flat tree-card walls (texture base names) that the forest band replaces: not rendered
    // when forestHideWalls is set (their collision stays, it's map geometry)
    bool                       forestHideWalls    = false;
    // instead of hiding: re-texture the wall faces with this card (vegetation/textures/<name>.png),
    // for scenes whose export lost the original alpha card (it came out as a plain material)
    std::string                forestWallCard     = {};
    // the card's tree-top silhouette: for each equal column of the texture, the fraction of its
    // height (from the top) where the trees begin. The walls are built opaque from it (no alpha test)
    std::vector< float >       forestWallCardProfile = {};
    std::vector< std::string > forestWallTextures = {};

    // trees generated at tree entities (cycler_tree_large, tree sprites); the entity keeps
    // its collision, its original model should be hidden via textures.json forceIgnore
    bool        trees      = true;
    float       treeHeight = 400.0f;
    std::string treeStyle  = "mixed";

    // Model trees: if a set is named, trees / forest bands use its models instead of the
    // procedural ones. Variant: "cut" (opaque cut-out), "cutlo" (coarser cut-out) or "alpha"
    // (original alpha-tested cards).
    std::vector< VegetationModelSet > modelSets     = {};
    std::string                       treeSet       = {};
    std::string                       forestSet     = {};
    std::string                       treeVariant   = "cut";
    // model trees: this variant's leaves cast the crown's shadows (the treeVariant's leaves are
    // then seen by the camera only, with faked crown lighting); "blobs": a few low-poly blobs
    // where the leaves are dense (soft shadows, cheapest); empty: no proxy
    std::string                       treeShadowVariant = "blobs";
    // the live editor's Trees tab: models of these sets are uploaded on every map (in this order,
    // while the model budget lasts), so they can be placed without a reload
    std::vector< std::string >        editorSets    = {};
    std::string                       forestVariant = "cutlo";
    // entity trees: drop to the ground below, keep clear of walls, skip near-duplicates
    bool  treeSnap       = true;
    float treeMinSpacing = 48.0f;
    // upper bound of model-tree vertices per map (each model counts once: they're instanced)
    uint32_t modelVertexBudget = 2400000;
    // forest bands: rows of model trees nearest to the wall, procedural conifers behind
    uint32_t forestModelRows = 0;
    // band trees start this far behind the wall card, plus their own crown radius, so they never cut it
    float forestOffset = 16.0f;
    // leaf clumps bulging out of the wall cards toward the playable side, per 100 units of wall
    float forestClumps     = 1.2f;
    float forestClumpSize  = 1.0f;

    std::vector< VegetationGrassMaterial > grassMaterials = {};
    std::vector< VegetationMapSettings >   maps           = {};
};

// a static primitive as the importer has it: world transform, vertices, indices, texture
struct VegetationSource
{
    const std::vector< RgPrimitiveVertex >* vertices;
    const std::vector< uint32_t >*          indices;
    RgTransform                             transform;
    std::string                             textureName;
    // index into VegetationSeeds::movers if it is part of a moving brush entity, else -1
    int                                     mover = -1;
};

// rt/scenes/<map>/<map>.vegetation.json, exported from the BSP (tools: export_vegetation.py)
struct VegetationForestWall
{
    // polygon of a tree-card face, world space
    std::vector< std::array< float, 3 > > p;
    // horizontal direction in which the trees grow (away from the playable side)
    std::array< float, 3 > n = {};
    // the playable side is unclear: the card is drawn, but no trees are grown behind it
    bool noBand = false;
    // the face's texture mapping in texture units: u = st[0..2].p + st[3], v = st[4..6].p + st[7]
    std::vector< float > st;
    // not in this map: a wall of the forestFrom map, run only to keep its random sequence
    bool ghost = false;
    // the brush entity it is part of ("*5"); empty: the world
    std::string model = {};
    // tree height relative to the usual (a scene's own tall wall: its trees just top it)
    float heightScale = 1.0f;
    // index into VegetationSeeds::movers (set at load), -1: still
    int mover = -1;
    // p and n before MoveVegetation (empty: not moved). The trees are grown there and moved afterwards, so that they
    // are the same ones wherever the map lies, and the editor's marks for removed trees still fit
    std::vector< std::array< float, 3 > > homeP  = {};
    std::array< float, 3 >                homeN  = {};
    std::array< float, 3 >                moved  = {};
    float                                 turned = 0.0f; // degrees
};

struct VegetationTreeSeed
{
    std::array< float, 3 > origin = {};
    std::string            kind   = {};
    float                  scale  = 1.0f;
    // origin before MoveVegetation: decides which tree it becomes
    std::optional< std::array< float, 3 > > home = {};
};

// an up-facing brush entity face with a grass texture (world space polygon)
struct VegetationGroundFace
{
    std::string                           model   = {};   // "*71": skipped if the scene has that node
    std::string                           texture = {};   // base name, e.g. "nm_outside7"
    std::vector< std::array< float, 3 > > p       = {};
};

// a brush entity that moves (func_rotating...): the grass and band trees on it are drawn as an
// instance that follows it
struct VegetationMover
{
    std::string            model  = {}; // "*8"
    std::array< float, 3 > origin = {}; // its origin at rest (the seeds are in world space)
};

struct VegetationSeeds
{
    constexpr static int Version{ 0 };
    constexpr static int RequiredVersion{ 0 };

    std::vector< VegetationMover >      movers      = {};
    // tops of brush entities (a hatch on the lawn): no grass under them
    std::vector< VegetationGroundFace > covers      = {};
    std::vector< VegetationForestWall > forestWalls = {};
    std::vector< VegetationTreeSeed >   trees       = {};
    std::vector< VegetationGroundFace > ground      = {};
};

std::optional< VegetationSeeds > ReadVegetationSeeds( const std::filesystem::path& path );

// The trees and forest edges of one map. A map from Blender can have those of several, each with its own settings.
struct VegetationRegion
{
    std::string                    map;
    std::optional< VegetationSeeds > seeds;
    bool                             grassOnly = false; // its trees are objects of the map
};
// to another place: turned around the origin (degrees), then moved
void MoveVegetation( VegetationSeeds& seeds, float yaw, const std::array< float, 3 >& by );

struct VegetationPrimitive
{
    std::string                      meshName;
    std::string                      textureName;
    std::vector< RgPrimitiveVertex > vertices;
    std::vector< uint32_t >          indices;
    RgColor4DPacked32                color;
    RgMeshPrimitiveFlags             flags = 0;
    // non-empty: textureName is a material to create from this image file
    std::filesystem::path            texturePath = {};
    // grass blades (3 vertices each, tip last; the tip's rest position in the first vertex's
    // tangent): animated by the wind pass, uploaded as their own updatable BLAS
    bool                             wind        = false;
    // part of a moving brush entity (index into the seeds' movers): drawn as an instance
    // that follows it; grass on it is still (no wind)
    int                              mover       = -1;
    bool                             grass       = false;
};

// Reads rt/data/vegetation.json (implemented in JsonParser.cpp)
std::optional< VegetationConfig > ReadVegetationConfig( const std::filesystem::path& path );

// Base name of a texture: "#maps/nm_outside7.mip" -> "nm_outside7"
std::string VegetationTextureBaseName( std::string_view textureName );

// a model stored once and placed many times (TLAS instances)
struct VegetationModelMesh
{
    std::string                        name;
    std::vector< VegetationPrimitive > parts; // model space
};

struct VegetationModelInstance
{
    uint32_t    model; // index in VegetationResult::models
    RgTransform transform;
    // a placed tree (the editor's: replaced as a whole when the trees change)
    bool        tree = false;
};

// rt/scenes/<map>/<map>.trees.json: the map's placed trees, written by the live editor's Trees tab.
// If it exists, it replaces the trees generated at the BSP's tree entities, and the game's
// tree entities lose their collision: the game spawns a trunk collider per entry instead.
struct TreePlacement
{
    std::string            model = {};   // a .vegm name, e.g. "pinetree"
    std::array< float, 3 > p     = {};   // ground point under the trunk
    float                  yaw   = 0.0f; // degrees
    float                  scale = 1.0f;
    // the trunk collider the game spawns (a box): half width and height, in world units
    float                  r     = 0.0f;
    float                  h     = 0.0f;
};

struct TreesFile
{
    constexpr static int Version{ 1 };
    constexpr static int RequiredVersion{ 1 };

    std::vector< TreePlacement > trees = {};
    // forest band trees removed in the editor: [ x, y, radius ] around their trunks
    std::vector< std::array< float, 3 > > forestErase = {};
    // only for maps made of several: forestErase is added to what the single maps have, instead of replacing it
    bool more = false;
};

std::optional< TreesFile > ReadTreesFile( const std::filesystem::path& path );
void                       MoveTrees( TreesFile& file, float yaw, const std::array< float, 3 >& by );
bool                       WriteTreesFile( const std::filesystem::path& path, const TreesFile& file );

// Ground material transitions: a top-down grid of the up-facing static surfaces' albedo
// texture (a bindless index, UINT32_MAX: none) and height, the highest per cell. The shaders
// look it up at a noise-warped position, so the border between two ground textures wobbles
struct GroundGrid
{
    float                   originX = 0, originY = 0, cell = 8;
    uint32_t                w = 0, h = 0;
    std::vector< uint32_t > cells; // 2 per cell: texture index, height (float bits)
    std::map< uint32_t, std::string > names; // texture index -> texture name

    // the texture the shaders show at (x, y, z) for a blend width (the same warp as
    // groundBlendTexture in the shaders); nullptr if none
    const std::string* Lookup( float x, float y, float z, float blendWidth ) const;
};
GroundGrid BuildGroundGrid( std::span< const VegetationSource > sources,
                            const std::function< uint32_t( const std::string& ) >& albedoIndex,
                            float cell );

// a tree model the editor can place: uploaded once, even if the map doesn't use it yet
struct VegetationTreeModel
{
    std::string name;
    uint32_t    model       = 0; // index in VegetationResult::models
    float       loZ         = 0; // model space bounds
    float       radius      = 0; // crown, horizontal
    float       height      = 0;
    float       trunkRadius = 8; // the trunk near the ground, horizontal
};

// the instance transform of a placed tree (rotate around Z, scale, lowest point at the ground)
RgTransform TreePlacementTransform( const VegetationTreeModel& m, const TreePlacement& t );
// its trunk collider, at scale
void        TreePlacementCollider( const VegetationTreeModel& m, TreePlacement& t );

// a forest band tree, for the editor's cleanup tool
struct BandTree
{
    std::array< float, 3 > p = {}; // trunk base
    float                  h = 0;  // height
    float                  r = 0;  // crown radius
    uint32_t               seed  = 0;  // the shape
    int                    mover = -1; // it stands on something that moves
};

// a tree that is an object of the map: th_tree, see docs/trees.md
struct PlacedTree
{
    std::string            kind;        // "conifer" and "broadleaf" grow from their seed, the others are models
    std::array< float, 3 > p     = {};  // trunk base
    float                  yaw   = 0;   // degrees, for models
    float                  scale = 1;   // for models
    float                  tall  = 0;   // height of the others
    uint32_t               seed  = 0;
};

// One blade of the grass that is loaded around the camera
struct GrassBlade
{
    float    left[ 3 ], right[ 3 ], tip[ 3 ];
    float    u, v, du, dv;
    uint32_t root, top; // colors
};
struct GrassPatch
{
    std::string               texture;
    float                     lo[ 3 ], hi[ 3 ];
    std::vector< GrassBlade > blades; // shuffled: the first ones are a thinner patch
};

struct VegetationResult
{
    // Maps made of several can have more grass than fits: all of it is here, ASManager::StreamGrass shows what is near
    std::vector< GrassPatch >              grass;
    uint32_t                               grassMaxBlades = 0;
    std::vector< VegetationPrimitive >     primitives; // world space, static
    std::vector< VegetationModelMesh >     models;
    std::vector< VegetationModelInstance > instances;
    // the editor's catalog, and the trees placed (from the trees file, or generated at the
    // BSP's tree entities if there's none)
    std::vector< VegetationTreeModel >     treeModels;
    std::vector< TreePlacement >           treePlacements;
    bool                                   treesFromFile = false;
    std::vector< BandTree >                bandTrees;
    uint32_t                               bandErased = 0;
};

VegetationResult GenerateVegetation( const VegetationConfig&             config,
                                                       std::string_view                    mapName,
                                                       std::span< const VegetationSource > sources,
                                                       const VegetationSeeds*              seeds, // of all regions
                                                       std::span< const VegetationRegion > regions,
                                                       const RgFloat3D&                    worldUp,
                                                       const std::filesystem::path&        dataDir,
                                                       // for each region, or empty: all trees grow at the seeds
                                                       std::span< const std::optional< TreesFile > > treesFiles,
                                                       const GroundGrid*                   ground    = nullptr,
                                                       std::span< const PlacedTree >       placed    = {} );

}

// Copyright (c) 2026 They Still Hunger contributors
// SPDX-License-Identifier: MIT

#pragma once

#include "Vegetation.h"
#include "SkyPresets.h"
#include "Common.h"
#include "CvarEditorLogic.h"
#include "JsonParser.h"
#include "LiveEditorLogic.h"
#include "LiveEditorPersistence.h"
#include "MapEntityEditor.h"

#include <array>
#include <deque>
#include <functional>
#include <map>
#include <memory>

struct ImGuiContext;
struct map_edit_state_s;

namespace RTGL1
{
class Rasterizer;
class Scene;
class SceneImportExport;
class SceneMetaManager;
class TextureManager;
class TextureMetaManager;

class LiveEditor final
{
public:
    explicit LiveEditor( std::filesystem::path overrideFolder );
    ~LiveEditor();

    LiveEditor( const LiveEditor& ) = delete;
    LiveEditor& operator=( const LiveEditor& ) = delete;

    void SetEnabled( bool enabled, Scene& scene, SceneImportExport& sceneImportExport );
    void SetMode( RgEditorMode mode, Scene& scene, SceneImportExport& sceneImportExport );
    void SetCvarHost( const RgEditorCvarHost* host );
    bool SubmitInput( const RgEditorInputEvent& event, Scene& scene );
    void GetStatus( RgEditorStatus& status ) const;
    void RetrySave();

    // Developer mode: renderer internals (devmode tabs) and shader reload, drawn by the device.
    void SetRendererHooks( std::function< void() > drawInternals,
                           std::function< void() > reloadShaders );
    // the procedural sky the renderer uses: the Sky window edits it in place
    void SetSkyRuntime( std::shared_ptr< SkyRuntime > sky ) { skyRuntime = std::move( sky ); }

    void Draw( const RgDrawFrameInfo& drawInfo,
               uint32_t displayWidth,
               uint32_t displayHeight,
               uint32_t frameIndex,
               VkCommandBuffer materialCmd,
               Scene& scene,
               SceneImportExport& sceneImportExport,
               SceneMetaManager& sceneMeta,
               TextureMetaManager& textureMeta,
               TextureManager& textureManager,
               Rasterizer& rasterizer );

private:
    enum class WorkspaceTab
    {
        None,
        Lights,
        Atmosphere,
        Tonemapping,
        Textures,
        Surface,
        Trees,
        Entities,
        Map,
    };

    struct EditableLight
    {
        std::string id;
        std::string name;
        GenericLight value;
        RgFloat3D nodePosition{};
    };

    struct SurfaceSelection
    {
        bool valid{};
        uint32_t objectId{};
        uint32_t primitiveIndex{};
        std::string meshName;
        std::string primitiveName;
        std::string textureName;
        RgFloat3D hitPosition{};
    };

    void OnMap( std::string_view mapName,
                Scene& scene,
                SceneImportExport& sceneImportExport,
                SceneMetaManager& sceneMeta,
                TextureMetaManager& textureMeta );
    void SeedLights( const Scene& scene );
    bool LoadStoredLights();
    void ReadGltfLayout();
    // fixture lights ("Fixture <texture> N", made by tools/lighting): brightness per texture,
    // stored in the glTF's extras.rt_fixture_brightness
    void DrawFixtureBrightness( Scene& scene );
    void TickLightmapRebake();
    void ApplyLights( Scene& scene ) const;
    void PickAtCursor( const RgDrawFrameInfo& drawInfo, const Scene& scene );
    void PollExternalChanges( SceneImportExport& sceneImportExport,
                              SceneMetaManager& sceneMeta,
                              TextureMetaManager& textureMeta );
    void DiscardConflictsAndReload( SceneImportExport& sceneImportExport,
                                    SceneMetaManager& sceneMeta,
                                    TextureMetaManager& textureMeta );

    // Developer mode windows, toggled from the main menu bar
    struct DevWindows
    {
        bool lights{ true };
        bool atmosphere{};
        bool look{};
        bool rendering{};
        bool materials{};
        bool surface{};
        bool tuning{};
        bool debug{};
        bool internals{};
        bool help{};
        bool trees{};
        bool sky{};
        bool entities{};
        bool map{};
        int  aside{}; // which others were open before "Map building": they come back when it is closed
    };
    void KeepMapWindowAlone();
    std::shared_ptr< SkyRuntime > skyRuntime;
    std::string                   skyStatus;
    void                          DrawWeatherPanel( const RgDrawFrameInfo& drawInfo, Scene& scene );
    bool                          weatherMapMode = false; // edits adjust this map only
    char                          weatherRename[ 64 ] = {};
    // Trees tab (placed trees: rt/scenes/<map>/<map>.trees.json)
    struct TreeTool
    {
        int                                        model = 0; // catalog index
        std::vector< char >                        brushModels;
        float                                      scale       = 1.0f;
        float                                      scaleJitter = 0.15f;
        bool                                       randomYaw   = true;
        bool                                       brush       = false;
        float                                      brushRadius = 256.0f;
        int                                        brushCount  = 5;
        float                                      spacing     = 96.0f;
        bool                                       preview     = true;
        int                                        selected    = -1;
        float                                      nextYaw     = 0.0f;
        float                                      nextScale   = 1.0f;
        bool                                       previewShown = false;
        bool                                       hoverValid   = false;
        RgFloat3D                                  hover{};
        RgFloat3D                                  lastPreview{};
        std::vector< std::vector< TreePlacement > > undo, redo;
        uint32_t                                   rng = 0x9e3779b9u;
        std::filesystem::path                      file;
        bool                                       dragging = false;
        std::vector< TreePlacement >               dragStart;
        // forest band cleanup mode
        bool                                       forest    = false;
        int                                        bandHover = -1;
        float                                      bandShowDist = 2500.0f;
        bool                                       bandDragging = false;
        bool                                       requestReimport = false;
        float                                      lastView[ 16 ] = {};
        bool                                       lastViewValid  = false;
        float                                      bandDragX = 0, bandDragY = 0;
    };
    TreeTool treeTool;
    bool     requestTreeMove{};
    void     DrawTreePanel( Scene& scene );
    void     TreeClick( const RgDrawFrameInfo& drawInfo, Scene& scene, bool move );
    void     UpdateTreeHover( const RgDrawFrameInfo& drawInfo, Scene& scene );
    void     BandSelect( const RgDrawFrameInfo& drawInfo, Scene& scene );
    void     CommitTrees( Scene& scene, std::vector< TreePlacement > before );
    void     UndoTrees( Scene& scene, bool redo );
    void     DrawTreeGlyphs( const RgDrawFrameInfo& drawInfo, const Scene& scene );
    float    TreeRandom();
    void     RollNextTree();

    // Map Entities tab (HungerRedux/pickups/<map>.txt + BSP crates & corpses)
    enum class EntitySelectionKind
    {
        None,
        Pickup,
        Crate,
        Corpse,
    };
    struct EntityTool
    {
        MapEntityDocument              doc;
        EntitySelectionKind            selKind{ EntitySelectionKind::None };
        int                            selIndex{ -1 };
        int                            filterTab{ 0 }; // 0 All, 1 Pickups, 2 Crates, 3 Corpses
        char                           search[ 64 ]{};
        bool                           placeMode{ false };
        bool                           placeCorpse{ false };
        int                            placePickupCatalog{ 11 }; // default ammo_9mm
        int                            placeCorpseCatalog{ 0 };
        int                            placeSkill{ 0 }; // 0 all, 1 easy, 2 normal
        int                            addCorpseLootCatalog{ 11 };
        int                            addCorpseLootSkill{ 0 };
        float                          markerMaxDist{ 2500.0f };
        bool                           showEmptyCrates{ true };
        bool                           gizmoDragging{ false };
        bool                           fieldDragging{ false };
        MapEntityState                 dragStart;
        std::vector< MapEntityState >  undo;
        std::vector< MapEntityState >  redo;
    };
    EntityTool entityTool;
    void       LoadMapEntityTool();
    void       CommitEntities( MapEntityState before, const char* reason );
    void       UndoEntities( bool redo );
    void       DeleteSelectedEntity();
    void       DuplicateSelectedEntity();
    void       DrawEntityPanel( const RgDrawFrameInfo& drawInfo, Scene& scene );
    void       DrawEntityGizmo( const RgDrawFrameInfo& drawInfo );
    void       DrawEntityGlyphs( const RgDrawFrameInfo& drawInfo );
    void       DrawWeatherZones( const RgDrawFrameInfo& drawInfo );
    int        zoneSelected = -1;
    bool       zonesShown   = true;
    void       EntityClick( const RgDrawFrameInfo& drawInfo, Scene& scene, bool move );

    // Map building (LiveEditorMap.cpp)
    struct MapTool
    {
        enum Mode
        {
            Move,
            Connect,
            Holes,
            Things,
        };
        struct Handle
        {
            int  way{ -1 };
            int  point{ -1 };
            bool add{};     // between this point and the one before
        };
        Mode                   mode{ Things };
        int                    snap{ 8 };
        int                    zone{ -1 };
        int                    way{ -1 };
        int                    point{ -1 };
        int                    hole{ -1 };
        int                    aimHole{ -1 };
        Handle                 handle;
        bool                   takeTexture{};
        float                  grab[ 3 ]{};     // of the zone: where it was clicked
        bool                   dragging{};
        float                  dragFrom[ 3 ]{};
        float                  dragAt[ 3 ]{};
        float                  dragMatrix[ 16 ]{};  // of an object, without snapping
        float                  dragStart[ 16 ]{};
        float                  dragShift[ 3 ]{};    // what was done to it before
        float                  dragSent[ 6 ]{};
        std::array< float, 6 > lastRay{};
        int                    lastSerial{ -1 };
        int                    messages{ -1 };
        std::string            message;

        // things of the library
        int                    prop{ -1 };          // the one that is selected
        int                    asked{ -1 };         // for the library, at this serial
        bool                   taking{};            // a click takes something of the map for a new asset
        char                   search[ 64 ]{};
        std::string            category;            // empty: all
        std::string            file;                // that is added
        char                   path[ 260 ]{};
        char                   name[ 48 ]{};
        std::string            newCategory{ "other" };
        int                    newPlace{};
        char                   key[ 64 ]{};
        char                   value[ 128 ]{};
        float                  lamp{ -1 };          // while its slider is pulled
        std::string            pictures;            // the texture with all pictures
        std::string            oldPictures;
    };
    MapTool                 mapTool;
    void                    ThingKeys( const map_edit_state_s& s );
    void                    DrawThingsOverlay( const RgDrawFrameInfo& drawInfo, const map_edit_state_s& s, std::string& hint );
    void                    DrawThingsPanel( const map_edit_state_s& s, bool add );
    void                    DrawThingSettings( const map_edit_state_s& s );
    void                    DrawNewThing( const map_edit_state_s& s, bool add );
    void                    EnsureThingPictures( uint32_t frameIndex, VkCommandBuffer materialCmd, TextureManager& textures );
    const map_edit_state_s* MapState() const;
    bool                    IsMapToolActive() const;
    void                    DrawBugReport();
    int                     bugReport{ 0 };     // frames since the key T, 0: no report
    char                    bugWords[ 256 ]{};
    void                    MapCommand( const char* format, ... );
    void                    UpdateMapTool( const RgDrawFrameInfo& drawInfo );
    void                    MapClick();
    bool                    MapEscape();
    void                    MapDelete();
    bool                    MapGizmo( const RgDrawFrameInfo& drawInfo, const float* at, float* out );
    void                    ObjectGizmo( const RgDrawFrameInfo& drawInfo, const map_edit_state_s& s );
    void                    DrawObjectSettings( const map_edit_state_s& s );
    void                    DrawMapOverlay( const RgDrawFrameInfo& drawInfo );
    void                    DrawMapPanel();

    void DrawDevMode( const RgDrawFrameInfo& drawInfo,
                      Scene& scene,
                      SceneImportExport& sceneImportExport,
                      SceneMetaManager& sceneMeta,
                      TextureMetaManager& textureMeta,
                      TextureManager& textureManager );
    void DrawMainMenuBar( SceneImportExport& sceneImportExport,
                          SceneMetaManager& sceneMeta,
                          TextureMetaManager& textureMeta );
    // categories: "Rendering", "Look", "Volumetrics", or nullptr for everything else
    void DrawCvarGroup( const char* topCategory, char* search, size_t searchSize );
    bool DrawCvarControl( const RgEditorCvarDescriptor& descriptor );
    void DrawLookPresets();
    void DrawDebugPanel();
    void DrawHelpPanel();
    void LoadWindowState();
    void SaveWindowState() const;
    void CommitCvars();
    void DrawLightPanel( const RgDrawFrameInfo& drawInfo, Scene& scene );
    void DrawLightProperties( const RgDrawFrameInfo& drawInfo, Scene& scene, int index );
public:
    struct LightmapState
    {
        bool hasLayout{};
        bool available{};
        bool baking{};
    };
    void SetLightmapState( const LightmapState& state ) { lightmapState = state; }
private:
    void DrawAtmospherePanel( SceneMetaManager& manager );
    void DrawTonemappingPanel( const RgDrawFrameInfo& drawInfo,
                               SceneMetaManager& manager );
    void DrawTexturePanel( TextureMetaManager& manager,
                           TextureManager& textures,
                           SceneImportExport& sceneImportExport,
                           Scene& scene );
    void DrawMeshPanel();
    void DrawReticleAndGlyphs( const RgDrawFrameInfo& drawInfo );
    void HandleHotkeys( Scene& scene,
                        SceneImportExport& sceneImportExport,
                        SceneMetaManager& sceneMeta,
                        TextureMetaManager& textureMeta );

    void RenderImGui( uint32_t frameIndex,
                      VkCommandBuffer materialCmd,
                      TextureManager& textures,
                      Rasterizer& rasterizer );
    void EnsureFontTexture( uint32_t frameIndex,
                            VkCommandBuffer materialCmd,
                            TextureManager& textures );

    bool SaveLights();
    uint64_t NewLightId();
    void BeginLightAction();
    void EndLightAction( bool changed, Scene& scene );
    bool HasDirectionalLight( std::optional< size_t > except = std::nullopt ) const;
    bool HasValidDirectionalLightSet() const;
    void UndoLights( Scene& scene );
    void RedoLights( Scene& scene );
    void RefreshUnsavedStatus();
    void UndoSceneSettings( SceneMetaManager& manager, bool redo );
    void UndoTexture( TextureMetaManager& manager,
                      SceneImportExport& sceneImportExport,
                      bool redo );

    std::string DescribeVolumetricSource() const;
    bool NormalizeVolumetric( std::optional< size_t > preferred = std::nullopt );
    void ShowVolumetricChange( std::string_view previous );
    void NormalizeVolumetricAfterLoad( Scene& scene );
    void DuplicateSelectedLight( Scene& scene );
    void DeleteSelectedLight( Scene& scene );
    void CopySelectedLight();
    void PasteSelectedLight( Scene& scene );
    void CopyAtmosphere();
    void PasteAtmosphere( SceneMetaManager& manager );

    bool SaveSceneField( std::string_view field,
                         std::optional< std::string_view > value,
                         bool perScene = true );
    bool SaveTextureField( std::string_view texture,
                           bool perScene,
                           std::string_view field,
                           std::optional< std::string_view > value );

    static std::string SerializeLights( const std::vector< EditableLight >& lights );
    static std::string SerializePunctualLights( const std::vector< EditableLight >& lights );
    static std::string SerializePunctualLightNode( const EditableLight& light,
                                                   size_t lightIndex );
    static EditorGltfLight ToEditorGltfLight( const EditableLight& light );
    static EditableLight FromEditorGltfLight( const EditorGltfLight& light );
    static bool ValidateGltf( const std::filesystem::path& path, std::string& error );
    static bool ValidateScenes( const std::filesystem::path& path, std::string& error );
    static bool ValidateTextures( const std::filesystem::path& path, std::string& error );

private:
    std::filesystem::path overrideFolder;
    std::filesystem::path backupFolder;
    ImGuiContext* imguiContext{};

    bool enabled{};
    bool workspaceOpen{};
    bool requestPick{};
    RgEditorMode editorMode{ RG_EDITOR_MODE_MAP };
    RgEditorCvarHost cvarHost{};
    cvar_editor_logic::CommitLatch cvarCommit;
    char cvarSearch[ 128 ]{};
    char renderSearch[ 128 ]{};
    char lookSearch[ 128 ]{};
    DevWindows windows;
    bool windowsLoaded{};
    bool mapWindowWasOpen{};
    bool defaultLayoutBuilt{};
    bool focusTuning{};
    // free part of the screen between docked windows: x0 y0 x1 y1
    std::array< float, 4 > sceneRect{ 0.0f, 0.0f, 1e6f, 1e6f };
    std::string imguiIniPath;
    std::function< void() > drawInternals;
    std::function< void() > reloadShaders;
    std::vector< std::string > lookPresets;
    std::string activeLookPreset;
    live_editor_logic::ModeState mode;
    WorkspaceTab requestedTab{ WorkspaceTab::None };
    WorkspaceTab activeTab{ WorkspaceTab::Lights };
    bool fontUploaded{};
    bool lightsSeeded{};
    bool deferLightSeed{};
    bool needsGltfMirror{};
    bool lightDataNeedsRepair{};
    bool gltfHasEditorPunctualMirror{};
    bool lightAction{};
    bool normalizeVolumetricOnNextFrame{};
    bool hasUnsavedChanges{};
    uint32_t mapSerial{};
    uint64_t lightIdCounter{ 1 };
    std::string currentMap;
    std::string statusMessage;

    float mouseX{};
    float mouseY{};
    float defaultEmitterRadius{ 2.0f };
    bool rotateGizmo{};
    std::array< bool, 512 > keyDown{};

    std::vector< EditableLight > lights;
    std::vector< EditableLight > lightActionStart;
    std::vector< std::vector< EditableLight > > lightUndo;
    std::vector< std::vector< EditableLight > > lightRedo;
    std::map< std::string, float > fixtureBrightness;
    std::map< std::string, float > brightnessActionStart;
    std::vector< std::map< std::string, float > > brightnessUndo;
    std::vector< std::map< std::string, float > > brightnessRedo;
    LightmapState lightmapState;
    bool lightmapStale{};      // fixture brightness changed since the lightmap was baked
    int  rebakeStep{};         // 0 idle, 1 waiting for sv_novis, 2 baking
    int  rebakeFrames{};
    bool rebakeSawBaking{};
    uint32_t rebakeMapSerial{};
    std::optional< EditableLight > lightClipboard;
    std::optional< EditorAtmosphere > atmosphereClipboard;
    int selectedLight{ -1 };
    SurfaceSelection selectedSurface;

    SceneMeta sceneEdit;
    SceneMeta globalSceneEdit;
    bool toneEditPerScene{};
    TextureMetaConfig textureEdit;
    std::string selectedTexture;
    bool texturePerScene{ true };
    bool textureEditPerScene{ true };
    char textureSearch[ 128 ]{};

    std::unique_ptr< LiveEditorDocument > scenesDocument;
    std::unique_ptr< LiveEditorDocument > globalTexturesDocument;
    std::unique_ptr< LiveEditorDocument > sceneTexturesDocument;
    std::unique_ptr< LiveEditorDocument > gltfDocument;

    size_t gltfMainNodeIndex{ SIZE_MAX };
    size_t gltfNodeCount{};
    std::vector< size_t > gltfLightNodeSlots;
    std::vector< size_t > gltfMainNonLightChildren;
};

} // namespace RTGL1

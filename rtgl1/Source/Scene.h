// Copyright (c) 2020-2021 Sultim Tsyrendashiev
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

#include "ASManager.h"
#include "GltfExporter.h"
#include "GltfImporter.h"
#include "LightmapUnwrap.h"
#include "LightManager.h"
#include "MapGeometry.h"
#include "VertexPreprocessing.h"
#include "TextureMeta.h"
#include "Vegetation.h"

#include <functional>
#include <variant>

namespace RTGL1
{

enum class UploadResult
{
    Fail,
    Static,
    Dynamic,
    ExportableDynamic,
    ExportableStatic,
};

class Scene
{
public:
    // textures that are not drawn on this map (whole primitives skipped, static and dynamic)
    void SetHiddenTextures( std::vector< std::string > baseNames ) { hiddenTextures = std::move( baseNames ); }
    bool IsHiddenTexture( const char* textureName ) const;

    struct PickPrimitive
    {
        uint32_t uniqueObjectID{};
        uint32_t primitiveIndex{};
        std::string meshName;
        std::string primitiveName;
        std::string textureName;
        std::vector< RgFloat3D > positions;
        std::vector< uint32_t > indices;
        uint32_t flags{};
        bool rasterized{};
    };

    explicit Scene( VkDevice                                device,
                    const PhysicalDevice&                   physDevice,
                    std::shared_ptr< MemoryAllocator >&     allocator,
                    std::shared_ptr< CommandBufferManager > cmdManager,
                    const GlobalUniform&                    uniform,
                    const ShaderManager&                    shaderManager,
                    bool                                    enableTexCoordLayer1,
                    bool                                    enableTexCoordLayer2,
                    bool                                    enableTexCoordLayer3 );
    ~Scene() = default;

    Scene( const Scene& other )                = delete;
    Scene( Scene&& other ) noexcept            = delete;
    Scene& operator=( const Scene& other )     = delete;
    Scene& operator=( Scene&& other ) noexcept = delete;

    void PrepareForFrame( VkCommandBuffer cmd, uint32_t frameIndex, bool ignoreExternalGeometry );
    void SubmitForFrame( VkCommandBuffer                         cmd,
                         uint32_t                                frameIndex,
                         const std::shared_ptr< GlobalUniform >& uniform,
                         uint32_t                                uniformData_rayCullMaskWorld,
                         bool                                    allowGeometryWithSkyFlag,
                         bool                                    disableRTGeometry );

    UploadResult UploadPrimitive( uint32_t                   frameIndex,
                                  const RgMeshInfo&          mesh,
                                  const RgMeshPrimitiveInfo& primitive,
                                  const TextureManager&      textureManager,
                                  bool                       isStatic );

    // grass of which only a part is shown (see ASManager::SetGrass); only while making static
    void UploadGrass( std::vector< GrassPatch >&& patches, uint32_t maxBlades, const TextureManager& textureManager );
    // instanced static models (see ASManager::AddInstancedModel); only while making static
    std::optional< uint32_t > UploadInstancedModel( std::span< const RgMeshPrimitiveInfo > parts,
                                                    const TextureManager&                  textureManager,
                                                    bool                                   wind  = false,
                                                    bool                                   grass = false );
    // vegetation on a moving brush entity (set by the importer): instances with 'tag', at rest
    // when the entity is at 'restOrigin' with no rotation
    struct Mover
    {
        uint32_t               brushModel; // the N of "*N"
        std::array< float, 3 > restOrigin;
        uint32_t               tag;
        bool                   logged = false;
    };
    void AddMover( const Mover& m ) { movers.push_back( m ); }
    // the brush entities' current transforms (3x4 rows, from their model space), for the next
    // SubmitForFrame
    void SetMoverTransforms( std::span< const std::pair< uint32_t, RgTransform > > entityTransforms );
    // grass wind for the next SubmitForFrame
    void SetWindRadius( float r ) { windRadius = r; }
    void SetTreeSway( const TreeSway& s ) { asManager->SetTreeSway( s ); }
    void SetWind( float time, float strength, float speed, float directionDeg, float gust )
    {
        wind = { time, strength, speed, directionDeg, gust };
    }
    bool                      AddModelInstance( uint32_t model, const RgTransform& transform, uint32_t tag = 0 );

    // the map's placed trees, for the live editor's Trees tab (set by the importer)
    struct TreeEditData
    {
        std::filesystem::path              file;
        std::vector< VegetationTreeModel > catalog; // .model: the scene's instanced model id
        std::vector< TreePlacement >       trees;
        bool                               fromFile = false;
        // forest band cleanup: the band trees of this load, and the removals (applied on reload)
        std::vector< BandTree >                 bandTrees;
        std::vector< std::array< float, 3 > >   forestErase;
        uint32_t                                bandErased = 0;
    };
    TreeEditData& GetTreeEditData() { return treeEdit; }
    // ground material transitions (set by the importer); the generation changes with each map
    void              SetGroundGrid( GroundGrid g ) { groundGrid = std::move( g ); groundGridGeneration++; }
    const GroundGrid& GetGroundGrid() const { return groundGrid; }
    uint64_t          GetGroundGridGeneration() const { return groundGridGeneration; }
    void          SetTreeEditData( TreeEditData d ) { treeEdit = std::move( d ); }
    const VegetationTreeModel* FindTreeModel( std::string_view name ) const;
    // shows treeEdit.trees (and a preview tree, if any) from the next frame on
    void ApplyTreeEdits( const TreePlacement* preview );
    bool TreeEditsFit() const { return asManager->TaggedInstancesFit(); }

    UploadResult UploadLight( uint32_t               frameIndex,
                              const GenericLightPtr& light,
                              LightManager*          lightManager,
                              bool                   isStatic );

    void SubmitStaticLights( uint32_t          frameIndex,
                             LightManager&     lightManager,
                             bool              isUnderwater,
                             RgColor4DPacked32 underwaterColor ) const;

    void NewScene( VkCommandBuffer           cmd,
                   uint32_t                  frameIndex,
                   const GltfImporter&       staticScene,
                   TextureManager&           textureManager,
                   const TextureMetaManager& textureMeta,
                   MapGeometry*              mapGeometry );
    // hidden: is a part of this texture around this point left out?
    using HiddenTriangle = std::function< bool( const std::string& textureName, const RgFloat3D& centre ) >;
    void UploadMapGeometry( uint32_t                  frameIndex,
                            MapGeometry&              geometry,
                            const TextureManager&     textureManager,
                            const TextureMetaManager& textureMeta,
                            float                     oneGameUnitInMeters,
                            const HiddenTriangle&     hidden,
                            const std::filesystem::path& lightmapFile );
    // lights of the glowing textures on the map geometry; upload them every frame
    const std::vector< RgSpotLightUploadInfo >& GetMapGeometryLights() const { return mapGeometryLights; }

    const std::shared_ptr< ASManager >&           GetASManager();
    const std::shared_ptr< VertexPreprocessing >& GetVertexPreprocessing();

    std::optional< uint64_t > TryGetVolumetricLight(
        const RgDrawFrameIlluminationParams& params ) const;

    const std::vector< GenericLight >& GetStaticLights() const { return staticLights; }
    // what the game uploaded in this frame for the map itself: the lights of a map without a scene file
    const std::vector< GenericLight >& GetMapLights() const { return mapLights; }
    // those that the map editor placed: always there
    const std::vector< GenericLight >& GetPlacedLights() const { return placedLights; }
    void SetEditorLights( std::optional< std::vector< GenericLight > > lights );
    const std::vector< PickPrimitive >& GetStaticPickPrimitives() const { return staticPickPrimitives; }
    const std::vector< PickPrimitive >& GetDynamicPickPrimitives() const { return dynamicPickPrimitives; }
    void SetEditorCaptureEnabled( bool enabled );
    void RequestEditorDynamicCapture();

    // Lightmap atlas of the static scene (set by the importer); the generation changes
    // whenever a new layout is set, so its consumers know when to rebuild their resources.
    void SetLightmapLayout( std::shared_ptr< LightmapLayout > layout );
    const std::shared_ptr< LightmapLayout >& GetLightmapLayout() const { return lightmapLayout; }
    uint64_t GetLightmapGeneration() const { return lightmapGeneration; }
    const std::vector< GenericLight >& GetActiveStaticLights() const
    {
        return editorLights ? *editorLights : staticLights;
    }
    bool IsStaticMeshLoaded( const char* pMeshName ) const
    {
        return !ignoreExternalGeometry && pMeshName != nullptr && pMeshName[ 0 ] != '\0' &&
               staticMeshNames.contains( std::string( pMeshName ) );
    }

private:

    TreeEditData treeEdit;
    GroundGrid   groundGrid;
    uint64_t     groundGridGeneration = 0;
    bool StaticMeshExists( const RgMeshInfo& mesh ) const;
    bool StaticLightExists( const GenericLightPtr& light ) const;

    bool InsertPrimitiveInfo( uint64_t                   uniqueID,
                              bool                       isStatic,
                              const RgMeshInfo&          mesh,
                              const RgMeshPrimitiveInfo& primitive );

    bool InsertLightInfo( bool isStatic, const GenericLightPtr& light );
    void CapturePickPrimitive( const RgMeshInfo& mesh,
                               const RgMeshPrimitiveInfo& primitive,
                               bool isStatic );

private:
    std::shared_ptr< ASManager >           asManager;
    std::shared_ptr< GeomInfoManager >     geomInfoMgr;
    std::shared_ptr< VertexPreprocessing > vertPreproc;

    // Dynamic indices are cleared every frame
    rgl::unordered_set< uint64_t >    dynamicUniqueIDs;
    rgl::unordered_set< uint64_t >    staticUniqueIDs;
    rgl::unordered_set< std::string > staticMeshNames;
    std::vector< GenericLight >       staticLights;
    std::vector< GenericLight >       mapLights;
    std::vector< GenericLight >       placedLights;
    std::vector< RgSpotLightUploadInfo > mapGeometryLights;
    std::optional< std::vector< GenericLight > > editorLights;
    std::vector< PickPrimitive > staticPickPrimitives;
    std::vector< PickPrimitive > dynamicPickPrimitives;
    bool editorCaptureEnabled{};
    bool editorDynamicCaptureRequested{};
    bool editorDynamicCaptureThisFrame{};

    std::vector< std::string > hiddenTextures;
    struct
    {
        float time, strength, speed, directionDeg, gust;
    } wind = {};
    bool  windWasActive = false;
    float windRadius    = 2000.0f;
    std::vector< Mover >                                  movers;
    std::vector< std::pair< uint32_t, RgTransform > >     moverPending;
    StaticGeometryToken  makingStatic{};
    DynamicGeometryToken makingDynamic{};

    bool ignoreExternalGeometry{};

    std::shared_ptr< LightmapLayout > lightmapLayout;
    uint64_t                          lightmapGeneration{ 0 };
};


class SceneImportExport : public IFileDependency
{
public:
    SceneImportExport( std::filesystem::path _scenesFolder,
                       const RgFloat3D&      _worldUp,
                       const RgFloat3D&      _worldForward,
                       const float&          _worldScale );
    ~SceneImportExport() override = default;

    SceneImportExport( const SceneImportExport& other )                = delete;
    SceneImportExport( SceneImportExport&& other ) noexcept            = delete;
    SceneImportExport& operator=( const SceneImportExport& other )     = delete;
    SceneImportExport& operator=( SceneImportExport&& other ) noexcept = delete;

    void PrepareForFrame();
    void CheckForNewScene( std::string_view    mapName,
                           VkCommandBuffer     cmd,
                           uint32_t            frameIndex,
                           Scene&              scene,
                           TextureManager&     textureManager,
                           TextureMetaManager& textureMetaManager );
    void TryExport( TextureManager& textureManager );

    void RequestReimport();
    void SetMapGeometry( std::unique_ptr< MapGeometry > geometry );
    void OnFileChanged( FileType type, const std::filesystem::path& filepath ) override;

    void          RequestExport();
    GltfExporter* TryGetExporter();

    std::string_view GetImportMapName() const;
    std::string_view GetExportMapName() const;

    const RgFloat3D& GetWorldUp() const;
    const RgFloat3D& GetWorldForward() const;
    float            GetWorldScale() const;
    std::string_view GetLookLikeMap() const;

    std::filesystem::path MakeGltfPath( std::string_view mapName );
    RgTransform           MakeWorldTransform() const;

private:
    std::filesystem::path scenesFolder;

    bool reimportRequested{ false };
    std::unique_ptr< MapGeometry > mapGeometry{};

    bool                            exportRequested{ false };
    std::unique_ptr< GltfExporter > exporter{};

    std::string currentMap{};
    RgFloat3D   worldUp;
    RgFloat3D   worldForward;
    float       worldScale;

public:
    mutable struct
    {
        struct DevField
        {
            bool enable{ false };
            char value[ 128 ]{ "" };

            void SetDefaults( const SceneImportExport& s )
            {
                std::snprintf( value, std::size( value ), "%s", s.currentMap.c_str() );
                value[ std::size( value ) - 1 ] = '\0';
            }
        };

        DevField importName;
        DevField exportName;

        struct
        {
            bool      enable{ false };
            RgFloat3D up{};
            RgFloat3D forward{};
            float     scale{};

            void SetDefaults( const SceneImportExport& s )
            {
                up      = s.worldUp;
                forward = s.worldForward;
                scale   = s.worldScale;
            }
        } worldTransform;
    } dev;
};

}

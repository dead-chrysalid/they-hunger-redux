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

#include "TreeSway.h"

#include <map>
#include <span>

#include "ASBuilder.h"
#include "CommandBufferManager.h"
#include "GlobalUniform.h"
#include "ScratchBuffer.h"
#include "TextureManager.h"
#include "VertexCollector.h"
#include "Vegetation.h"
#include "AutoBuffer.h"
#include "ASComponent.h"
#include "Token.h"

namespace RTGL1
{

struct ShVertPreprocessing;

class ASManager
{
public:
    struct TLASPrepareResult
    {
        VkAccelerationStructureInstanceKHR instances[ 45 ];
        uint32_t                           instanceCount;
        // instanced static models, appended after 'instances' (see instancedTlasInstances)
        uint32_t                           instancedCount;
    };

public:
    ASManager( VkDevice                                device,
               const PhysicalDevice&                   physDevice,
               std::shared_ptr< MemoryAllocator >      allocator,
               std::shared_ptr< CommandBufferManager > cmdManager,
               std::shared_ptr< GeomInfoManager >      geomInfoManager,
               bool                                    enableTexCoordLayer1,
               bool                                    enableTexCoordLayer2,
               bool                                    enableTexCoordLayer3 );
    ~ASManager();

    ASManager( const ASManager& other )                = delete;
    ASManager( ASManager&& other ) noexcept            = delete;
    ASManager& operator=( const ASManager& other )     = delete;
    ASManager& operator=( ASManager&& other ) noexcept = delete;


    [[nodiscard]] StaticGeometryToken BeginStaticGeometry();
    // Submitting static geometry to the building is a heavy operation
    // with waiting for it to complete.
    void                              SubmitStaticGeometry( StaticGeometryToken& token );


    [[nodiscard]] DynamicGeometryToken BeginDynamicGeometry( VkCommandBuffer cmd,
                                                             uint32_t        frameIndex );
    void                               SubmitDynamicGeometry( DynamicGeometryToken& token,
                                                              VkCommandBuffer       cmd,
                                                              uint32_t              frameIndex );


    RgGeometryCounts GetGeometryCounts( uint32_t frameIndex ) const;

    bool AddMeshPrimitive( uint32_t                   frameIndex,
                           const RgMeshInfo&          mesh,
                           const RgMeshPrimitiveInfo& primitive,
                           uint64_t                   uniqueID,
                           bool                       isStatic,
                           const TextureManager&      textureManager,
                           GeomInfoManager&           geomInfoManager );


    // Instanced static models (vegetation): add between BeginStaticGeometry and
    // SubmitStaticGeometry. A model is stored once (model space) with its own BLAS;
    // each instance is a TLAS instance with a transform. Returns the model index.
    // wind: the model's vertices are moved every frame (grass, see CmGrassWind.comp) and its
    // BLAS is refit after that
    // grass: drawn as grass (both sides, camera rays only) even without wind
    std::optional< uint32_t > AddInstancedModel( std::span< const RgMeshPrimitiveInfo > parts,
                                                 const TextureManager&                  textureManager,
                                                 bool                                   wind  = false,
                                                 bool                                   grass = false );
    struct WindRange
    {
        uint32_t vertexBase;
        uint32_t vertexCount;
        uint32_t model;
        float    boundsMin[ 3 ];
        float    boundsMax[ 3 ];
        bool     active;
    };
    const std::vector< WindRange >& GetWindRanges() const { return windRanges; }
    // marks the ranges whose bounds are within 'radius' of 'camera'; returns if any is active
    bool                            SelectWindRanges( const float camera[ 3 ], float radius );
    // after the wind pass wrote the vertices: refits the BLASes of the active ranges
    void                            RefitWindBLAS( VkCommandBuffer cmd, bool animated );
    // Grass of maps that have too much of it. Between BeginStaticGeometry and SubmitStaticGeometry: takes the patches and
    // makes room for maxBlades. Then every frame, before the wind: puts the patches near the camera there, some at a time,
    // thinner with the distance. Returns if RefitWindBLAS has something to build
    void                            SetGrass( std::vector< GrassPatch >&& patches, uint32_t maxBlades, const TextureManager& textureManager );
    bool                            StreamGrass( VkCommandBuffer cmd, uint32_t frameIndex, const float camera[ 3 ] );
    bool                      AddModelInstance( uint32_t model, const RgTransform& transform, uint32_t tag = 0 );
    // replaces every instance with this tag (editor-placed trees: 1, its preview: 2) from the
    // next frame on; unchanged ones keep their geometry infos. False if the region is full
    void                      ReplaceTaggedInstances( uint32_t                                              tag,
                                                      std::span< const std::pair< uint32_t, RgTransform > > list );
    // before preparing the TLAS: applies what ReplaceTaggedInstances queued
    void                      ApplyPendingTaggedInstances();
    // moves every instance with this tag (vegetation on a moving brush entity) to 'transform';
    // its motion vectors come from the last one
    void                      SetTaggedTransform( uint32_t tag, const RgTransform& transform );
    // false if the last applied replacement didn't fit (the geometry info region is full)
    bool                      TaggedInstancesFit() const { return taggedFit; }


    // Prepare data for building TLAS.
    // Also fill uniform with current state.
    std::pair< TLASPrepareResult, ShVertPreprocessing > PrepareForBuildingTLAS(
        uint32_t         frameIndex,
        ShGlobalUniform& uniformData,
        uint32_t         uniformData_rayCullMaskWorld,
        bool             allowGeometryWithSkyFlag,
        bool             disableRTGeometry,
        bool             disableStaticGeometry ) const;
    void BuildTLAS( VkCommandBuffer cmd, uint32_t frameIndex, const TLASPrepareResult& info );


    // Copy current dynamic vertex and index data to
    // special buffers for using current frame's data in the next frame.
    void CopyDynamicDataToPrevBuffers( VkCommandBuffer cmd, uint32_t frameIndex );


    void OnVertexPreprocessingBegin( VkCommandBuffer cmd, uint32_t frameIndex, bool onlyDynamic );
    void OnVertexPreprocessingFinish( VkCommandBuffer cmd, uint32_t frameIndex, bool onlyDynamic );


    VkDescriptorSet GetBuffersDescSet( uint32_t frameIndex ) const;
    VkDescriptorSet GetTLASDescSet( uint32_t frameIndex ) const;

    VkDescriptorSetLayout GetBuffersDescSetLayout() const;
    VkDescriptorSetLayout GetTLASDescSetLayout() const;

private:
    void CreateDescriptors();
    void UpdateBufferDescriptors( uint32_t frameIndex );
    void UpdateASDescriptors( uint32_t frameIndex );

    bool SetupBLAS( BLASComponent& as, const VertexCollector& vertCollector );

    void UpdateBLAS( BLASComponent& as, const VertexCollector& vertCollector );

    static bool SetupTLASInstanceFromBLAS( const BLASComponent& as,
                                           uint32_t             rayCullMaskWorld,
                                           bool                 allowGeometryWithSkyFlag,
                                           VkAccelerationStructureInstanceKHR& instance );

    static bool IsFastBuild( VertexCollectorFilterTypeFlags filter );

private:
    VkDevice                           device;
    std::shared_ptr< MemoryAllocator > allocator;

    VkFence staticCopyFence;

    // for filling buffers
    std::shared_ptr< VertexCollector > collectorStatic;
    std::shared_ptr< VertexCollector > collectorDynamic[ MAX_FRAMES_IN_FLIGHT ];
    // device-local buffer for storing previous info
    Buffer                             previousDynamicPositions;
    Buffer                             previousDynamicIndices;

    // building
    std::shared_ptr< ScratchBuffer > scratchBuffer;
    std::shared_ptr< ASBuilder >     asBuilder;

    std::shared_ptr< CommandBufferManager > cmdManager;
    std::shared_ptr< TextureManager >       textureMgr;
    std::shared_ptr< GeomInfoManager >      geomInfoMgr;

    std::vector< std::unique_ptr< BLASComponent > > allStaticBlas;
    std::vector< std::unique_ptr< BLASComponent > > allDynamicBlas[ MAX_FRAMES_IN_FLIGHT ];

public:
    void SetTreeSway( const TreeSway& s ) { treeSway = s; }

private:
    TreeSway                     treeSway;
    // per instanced TLAS instance: a tree crown / its shadow proxy (swayed every frame)
    std::vector< uint8_t >       instancedSway;
    std::vector< VkAccelerationStructureInstanceKHR > swayedInstances; // of this frame

    // instanced static models
    static constexpr int INSTANCED_KINDS = 4;
    struct InstancedModel
    {
        // [0] opaque, [1] alpha-tested, [2] tree crowns (camera only), [3] shadow proxies:
        // different TLAS instance masks / flags / hit groups
        std::unique_ptr< BLASComponent >                        blas[ INSTANCED_KINDS ];
        std::vector< VkAccelerationStructureGeometryKHR >       geoms[ INSTANCED_KINDS ];
        std::vector< VkAccelerationStructureBuildRangeInfoKHR > ranges[ INSTANCED_KINDS ];
        std::vector< uint32_t >                                 primCounts[ INSTANCED_KINDS ];
        std::vector< ShGeometryInstance >                       infos[ INSTANCED_KINDS ];
        // for moving it in every frame: the driver takes its time to answer
        std::optional< VkAccelerationStructureBuildSizesInfoKHR > sizes[ INSTANCED_KINDS ];
        bool                                                    wind  = false;
        bool                                                    grass = false;
    };
    std::vector< WindRange > windRanges;
    struct GrassPlace
    {
        uint32_t model;    // in instancedModels
        uint32_t range;    // in windRanges
        uint32_t geomInfo; // offset of its instance
        int32_t  patch = -1, part = 0;
        bool     fresh = false; // to be built
    };
    struct GrassStream
    {
        std::vector< GrassPatch >                      patches;
        std::vector< ShGeometryInstance >              look; // for each patch: textures
        std::vector< GrassPlace >                      places;
        std::vector< std::pair< int32_t, int32_t > >   wanted; // patch, part: the nearest first
        size_t                                         next = 0;  // of wanted, those before are there
        float                                          at[ 3 ] = { FLT_MAX, FLT_MAX, FLT_MAX };
        std::unique_ptr< AutoBuffer >                  staging;
    } grass;
    void PlanGrass( const float camera[ 3 ] );
    struct ModelInstance
    {
        uint32_t    model;
        uint32_t    kind;
        RgTransform transform;
        uint32_t    geomInfoOffset;
        uint32_t    tag = 0;
        // moved last frame: its previous transform still has to catch up
        bool        moving = false;
    };
    void                                              RebuildInstancedTlasList();
    bool ApplyTaggedInstances( uint32_t tag, const std::vector< std::pair< uint32_t, RgTransform > >& list );
    bool                                              instancedGeomDirty = false;
    bool                                              taggedFit          = true;
    std::map< uint32_t, std::vector< std::pair< uint32_t, RgTransform > > > pendingTagged;
    // geometry info slots of removed tagged instances, by (model, kind): reused
    std::map< std::pair< uint32_t, uint32_t >, std::vector< uint32_t > >   freeGeomSlots;
    std::vector< InstancedModel >                     instancedModels;
    std::vector< InstancedModel >                     retiredInstancedModels;
    std::vector< ModelInstance >                      modelInstances;
    std::vector< VkAccelerationStructureInstanceKHR > instancedTlasInstances;

    // top level AS
    std::unique_ptr< AutoBuffer >    instanceBuffer;
    std::unique_ptr< TLASComponent > tlas[ MAX_FRAMES_IN_FLIGHT ];

    // TLAS and buffer descriptors
    VkDescriptorPool descPool;

    VkDescriptorSetLayout buffersDescSetLayout;
    VkDescriptorSet       buffersDescSets[ MAX_FRAMES_IN_FLIGHT ];

    VkDescriptorSetLayout asDescSetLayout;
    VkDescriptorSet       asDescSets[ MAX_FRAMES_IN_FLIGHT ];
};

}
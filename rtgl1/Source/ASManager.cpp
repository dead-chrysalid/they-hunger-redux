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

#include "ASManager.h"

#include "CmdLabel.h"
#include "GeomInfoManager.h"
#include "Matrix.h"
#include "Utils.h"

#include "Generated/ShaderCommonC.h"

#include <algorithm>
#include <cfloat>
#include <set>
#include <array>
#include <cstring>

namespace
{
constexpr uint32_t AdditionalTexCoordMaxCount = 1 << 21; // extra layers only on map geometry
}

RTGL1::ASManager::ASManager( VkDevice                                _device,
                             const PhysicalDevice&                   _physDevice,
                             std::shared_ptr< MemoryAllocator >      _allocator,
                             std::shared_ptr< CommandBufferManager > _cmdManager,
                             std::shared_ptr< GeomInfoManager >      _geomInfoManager,
                             bool                                    _enableTexCoordLayer1,
                             bool                                    _enableTexCoordLayer2,
                             bool                                    _enableTexCoordLayer3 )
    : device( _device )
    , allocator( std::move( _allocator ) )
    , staticCopyFence( VK_NULL_HANDLE )
    , cmdManager( std::move( _cmdManager ) )
    , geomInfoMgr( std::move( _geomInfoManager ) )
    , descPool( VK_NULL_HANDLE )
    , buffersDescSetLayout( VK_NULL_HANDLE )
    , buffersDescSets{}
    , asDescSetLayout( VK_NULL_HANDLE )
    , asDescSets{}
{
    typedef VertexCollectorFilterTypeFlags    FL;
    typedef VertexCollectorFilterTypeFlagBits FT;


    // init AS structs for each dimension
    VertexCollectorFilterTypeFlags_IterateOverFlags( [ this ]( FL filter ) {
        if( filter & FT::CF_DYNAMIC )
        {
            for( auto& b : allDynamicBlas )
            {
                b.emplace_back( std::make_unique< BLASComponent >( device, filter ) );
            }
        }
        else
        {
            allStaticBlas.emplace_back( std::make_unique< BLASComponent >( device, filter ) );
        }
    } );

    for( auto& t : tlas )
    {
        t = std::make_unique< TLASComponent >( device, "TLAS main" );
    }

    const uint32_t scratchOffsetAligment =
        _physDevice.GetASProperties().minAccelerationStructureScratchOffsetAlignment;
    scratchBuffer = std::make_shared< ScratchBuffer >( allocator, scratchOffsetAligment );
    asBuilder     = std::make_shared< ASBuilder >( device, scratchBuffer );


    uint32_t maxVertsPerLayer[] = {
        MAX_STATIC_VERTEX_COUNT, // vegetation needs room: static only, dynamic uses its own limit below
        _enableTexCoordLayer1 ? AdditionalTexCoordMaxCount : 0,
        _enableTexCoordLayer2 ? AdditionalTexCoordMaxCount : 0,
        _enableTexCoordLayer3 ? AdditionalTexCoordMaxCount : 0,
    };

    // static and movable static vertices share the same buffer as their data won't be changing
    collectorStatic = std::make_shared< VertexCollector >(
        device,
        *allocator,
        maxVertsPerLayer,
        FT::CF_STATIC_NON_MOVABLE | FT::CF_STATIC_MOVABLE | FT::MASK_PASS_THROUGH_GROUP |
            FT::MASK_PRIMARY_VISIBILITY_GROUP );


    // dynamic vertices
    maxVertsPerLayer[ 0 ] = MAX_DYNAMIC_VERTEX_COUNT;
    collectorDynamic[ 0 ] = std::make_shared< VertexCollector >(
        device,
        *allocator,
        maxVertsPerLayer,
        FT::CF_DYNAMIC | FT::MASK_PASS_THROUGH_GROUP | FT::MASK_PRIMARY_VISIBILITY_GROUP );

    // other dynamic vertex collectors should share the same device local buffers as the first one
    for( uint32_t i = 1; i < MAX_FRAMES_IN_FLIGHT; i++ )
    {
        collectorDynamic[ i ] =
            std::make_shared< VertexCollector >( *( collectorDynamic[ 0 ] ), *allocator );
    }

    previousDynamicPositions.Init( *allocator,
                                   MAX_DYNAMIC_VERTEX_COUNT * sizeof( ShVertex ),
                                   VK_BUFFER_USAGE_TRANSFER_DST_BIT |
                                       VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                                   VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                                   "Previous frame's vertex data" );
    previousDynamicIndices.Init( *allocator,
                                 VertexCollector::MAX_DYNAMIC_INDEX_COUNT * sizeof( uint32_t ),
                                 VK_BUFFER_USAGE_TRANSFER_DST_BIT |
                                     VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                                 VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                                 "Previous frame's index data" );


    // instance buffer for TLAS
    instanceBuffer = std::make_unique< AutoBuffer >( allocator );

    VkDeviceSize instanceBufferSize = ( MAX_TOP_LEVEL_INSTANCE_COUNT + MAX_INSTANCED_TLAS_INSTANCES ) *
                                      sizeof( VkAccelerationStructureInstanceKHR );
    instanceBuffer->Create(
        instanceBufferSize,
        VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT |
            VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR,
        "TLAS instance buffer" );

    static_assert( std::size( TLASPrepareResult{}.instances ) == MAX_TOP_LEVEL_INSTANCE_COUNT );


    CreateDescriptors();

    // buffers won't be changing, update once
    for( uint32_t i = 0; i < MAX_FRAMES_IN_FLIGHT; i++ )
    {
        UpdateBufferDescriptors( i );
    }


    VkFenceCreateInfo fenceInfo = {};
    fenceInfo.sType             = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    fenceInfo.flags             = 0;
    VkResult r                  = vkCreateFence( device, &fenceInfo, nullptr, &staticCopyFence );
    VK_CHECKERROR( r );

    SET_DEBUG_NAME( device, staticCopyFence, VK_OBJECT_TYPE_FENCE, "Static BLAS fence" );
}

namespace
{

template< size_t N >
constexpr bool CheckBindings( const VkDescriptorSetLayoutBinding ( &bindings )[ N ] )
{
    for( size_t i = 0; i < N; i++ )
    {
        if( bindings[ i ].binding != i )
        {
            return false;
        }
    }
    return true;
}

template< size_t N >
constexpr bool CheckBindings( const VkWriteDescriptorSet ( &bindings )[ N ] )
{
    for( size_t i = 0; i < N; i++ )
    {
        if( bindings[ i ].dstBinding != i )
        {
            return false;
        }
    }
    return true;
}

}

void RTGL1::ASManager::CreateDescriptors()
{
    VkResult                              r;
    std::array< VkDescriptorPoolSize, 2 > poolSizes{};

    {
        constexpr VkDescriptorSetLayoutBinding bindings[] = {
            {
                .binding         = BINDING_VERTEX_BUFFER_STATIC,
                .descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                .descriptorCount = 1,
                .stageFlags      = VK_SHADER_STAGE_ALL,
            },
            {
                .binding         = BINDING_VERTEX_BUFFER_DYNAMIC,
                .descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                .descriptorCount = 1,
                .stageFlags      = VK_SHADER_STAGE_ALL,
            },
            {
                .binding         = BINDING_INDEX_BUFFER_STATIC,
                .descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                .descriptorCount = 1,
                .stageFlags      = VK_SHADER_STAGE_ALL,
            },
            {
                .binding         = BINDING_INDEX_BUFFER_DYNAMIC,
                .descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                .descriptorCount = 1,
                .stageFlags      = VK_SHADER_STAGE_ALL,
            },
            {
                .binding         = BINDING_GEOMETRY_INSTANCES,
                .descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                .descriptorCount = 1,
                .stageFlags      = VK_SHADER_STAGE_ALL,
            },
            {
                .binding         = BINDING_GEOMETRY_INSTANCES_MATCH_PREV,
                .descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                .descriptorCount = 1,
                .stageFlags      = VK_SHADER_STAGE_ALL,
            },
            {
                .binding         = BINDING_PREV_POSITIONS_BUFFER_DYNAMIC,
                .descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                .descriptorCount = 1,
                .stageFlags      = VK_SHADER_STAGE_ALL,
            },
            {
                .binding         = BINDING_PREV_INDEX_BUFFER_DYNAMIC,
                .descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                .descriptorCount = 1,
                .stageFlags      = VK_SHADER_STAGE_ALL,
            },
            {
                .binding         = BINDING_STATIC_TEXCOORD_LAYER_1,
                .descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                .descriptorCount = 1,
                .stageFlags      = VK_SHADER_STAGE_ALL,
            },
            {
                .binding         = BINDING_STATIC_TEXCOORD_LAYER_2,
                .descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                .descriptorCount = 1,
                .stageFlags      = VK_SHADER_STAGE_ALL,
            },
            {
                .binding         = BINDING_STATIC_TEXCOORD_LAYER_3,
                .descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                .descriptorCount = 1,
                .stageFlags      = VK_SHADER_STAGE_ALL,
            },
            {
                .binding         = BINDING_DYNAMIC_TEXCOORD_LAYER_1,
                .descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                .descriptorCount = 1,
                .stageFlags      = VK_SHADER_STAGE_ALL,
            },
            {
                .binding         = BINDING_DYNAMIC_TEXCOORD_LAYER_2,
                .descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                .descriptorCount = 1,
                .stageFlags      = VK_SHADER_STAGE_ALL,
            },
            {
                .binding         = BINDING_DYNAMIC_TEXCOORD_LAYER_3,
                .descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                .descriptorCount = 1,
                .stageFlags      = VK_SHADER_STAGE_ALL,
            },
        };
        static_assert( CheckBindings( bindings ) );

        VkDescriptorSetLayoutCreateInfo layoutInfo = {
            .sType        = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
            .bindingCount = std::size( bindings ),
            .pBindings    = bindings,
        };
        r = vkCreateDescriptorSetLayout( device, &layoutInfo, nullptr, &buffersDescSetLayout );
        VK_CHECKERROR( r );

        poolSizes[ 0 ] = {
            .type            = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
            .descriptorCount = MAX_FRAMES_IN_FLIGHT * std::size( bindings ),
        };
    }

    {
        VkDescriptorSetLayoutBinding bnd = {
            .binding         = BINDING_ACCELERATION_STRUCTURE_MAIN,
            .descriptorType  = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR,
            .descriptorCount = 1,
            .stageFlags      = VK_SHADER_STAGE_RAYGEN_BIT_KHR,
        };
        VkDescriptorSetLayoutCreateInfo layoutInfo = {
            .sType        = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
            .bindingCount = 1,
            .pBindings    = &bnd,
        };
        r = vkCreateDescriptorSetLayout( device, &layoutInfo, nullptr, &asDescSetLayout );
        VK_CHECKERROR( r );

        poolSizes[ 1 ] = {
            .type            = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR,
            .descriptorCount = MAX_FRAMES_IN_FLIGHT,
        };
    }

    VkDescriptorPoolCreateInfo poolInfo = {
        .sType         = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .maxSets       = MAX_FRAMES_IN_FLIGHT * 2,
        .poolSizeCount = poolSizes.size(),
        .pPoolSizes    = poolSizes.data(),
    };
    r = vkCreateDescriptorPool( device, &poolInfo, nullptr, &descPool );
    VK_CHECKERROR( r );

    SET_DEBUG_NAME( device, descPool, VK_OBJECT_TYPE_DESCRIPTOR_POOL, "AS manager Desc pool" );

    VkDescriptorSetAllocateInfo descSetInfo = {
        .sType              = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool     = descPool,
        .descriptorSetCount = 1,
    };

    SET_DEBUG_NAME( device,
                    buffersDescSetLayout,
                    VK_OBJECT_TYPE_DESCRIPTOR_SET_LAYOUT,
                    "Vertex data Desc set layout" );
    SET_DEBUG_NAME(
        device, asDescSetLayout, VK_OBJECT_TYPE_DESCRIPTOR_SET_LAYOUT, "TLAS Desc set layout" );

    for( uint32_t i = 0; i < MAX_FRAMES_IN_FLIGHT; i++ )
    {
        descSetInfo.pSetLayouts = &buffersDescSetLayout;
        r = vkAllocateDescriptorSets( device, &descSetInfo, &buffersDescSets[ i ] );
        VK_CHECKERROR( r );

        descSetInfo.pSetLayouts = &asDescSetLayout;
        r = vkAllocateDescriptorSets( device, &descSetInfo, &asDescSets[ i ] );
        VK_CHECKERROR( r );

        SET_DEBUG_NAME(
            device, buffersDescSets[ i ], VK_OBJECT_TYPE_DESCRIPTOR_SET, "Vertex data Desc set" );
        SET_DEBUG_NAME( device, asDescSets[ i ], VK_OBJECT_TYPE_DESCRIPTOR_SET, "TLAS Desc set" );
    }
}

void RTGL1::ASManager::UpdateBufferDescriptors( uint32_t frameIndex )
{
    VkDescriptorBufferInfo infos[] = {
        {
            .buffer = collectorStatic->GetVertexBuffer(),
            .offset = 0,
            .range  = VK_WHOLE_SIZE,
        },
        {
            .buffer = collectorDynamic[ frameIndex ]->GetVertexBuffer(),
            .offset = 0,
            .range  = VK_WHOLE_SIZE,
        },
        {
            .buffer = collectorStatic->GetIndexBuffer(),
            .offset = 0,
            .range  = VK_WHOLE_SIZE,
        },
        {
            .buffer = collectorDynamic[ frameIndex ]->GetIndexBuffer(),
            .offset = 0,
            .range  = VK_WHOLE_SIZE,
        },
        {
            .buffer = geomInfoMgr->GetBuffer(),
            .offset = 0,
            .range  = VK_WHOLE_SIZE,
        },
        {
            .buffer = geomInfoMgr->GetMatchPrevBuffer(),
            .offset = 0,
            .range  = VK_WHOLE_SIZE,
        },
        {
            .buffer = previousDynamicPositions.GetBuffer(),
            .offset = 0,
            .range  = VK_WHOLE_SIZE,
        },
        {
            .buffer = previousDynamicIndices.GetBuffer(),
            .offset = 0,
            .range  = VK_WHOLE_SIZE,
        },
        {
            .buffer = collectorStatic->GetTexcoordBuffer_Layer1(),
            .offset = 0,
            .range  = VK_WHOLE_SIZE,
        },
        {
            .buffer = collectorStatic->GetTexcoordBuffer_Layer2(),
            .offset = 0,
            .range  = VK_WHOLE_SIZE,
        },
        {
            .buffer = collectorStatic->GetTexcoordBuffer_Layer3(),
            .offset = 0,
            .range  = VK_WHOLE_SIZE,
        },
        {
            .buffer = collectorDynamic[ frameIndex ]->GetTexcoordBuffer_Layer1(),
            .offset = 0,
            .range  = VK_WHOLE_SIZE,
        },
        {
            .buffer = collectorDynamic[ frameIndex ]->GetTexcoordBuffer_Layer2(),
            .offset = 0,
            .range  = VK_WHOLE_SIZE,
        },
        {
            .buffer = collectorDynamic[ frameIndex ]->GetTexcoordBuffer_Layer3(),
            .offset = 0,
            .range  = VK_WHOLE_SIZE,
        },
    };

    VkWriteDescriptorSet writes[] = {
        {
            .sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstSet          = buffersDescSets[ frameIndex ],
            .dstBinding      = BINDING_VERTEX_BUFFER_STATIC,
            .dstArrayElement = 0,
            .descriptorCount = 1,
            .descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
            .pBufferInfo     = &infos[ BINDING_VERTEX_BUFFER_STATIC ],
        },
        {
            .sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstSet          = buffersDescSets[ frameIndex ],
            .dstBinding      = BINDING_VERTEX_BUFFER_DYNAMIC,
            .dstArrayElement = 0,
            .descriptorCount = 1,
            .descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
            .pBufferInfo     = &infos[ BINDING_VERTEX_BUFFER_DYNAMIC ],
        },
        {
            .sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstSet          = buffersDescSets[ frameIndex ],
            .dstBinding      = BINDING_INDEX_BUFFER_STATIC,
            .dstArrayElement = 0,
            .descriptorCount = 1,
            .descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
            .pBufferInfo     = &infos[ BINDING_INDEX_BUFFER_STATIC ],
        },
        {
            .sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstSet          = buffersDescSets[ frameIndex ],
            .dstBinding      = BINDING_INDEX_BUFFER_DYNAMIC,
            .dstArrayElement = 0,
            .descriptorCount = 1,
            .descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
            .pBufferInfo     = &infos[ BINDING_INDEX_BUFFER_DYNAMIC ],
        },
        {
            .sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstSet          = buffersDescSets[ frameIndex ],
            .dstBinding      = BINDING_GEOMETRY_INSTANCES,
            .dstArrayElement = 0,
            .descriptorCount = 1,
            .descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
            .pBufferInfo     = &infos[ BINDING_GEOMETRY_INSTANCES ],
        },
        {
            .sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstSet          = buffersDescSets[ frameIndex ],
            .dstBinding      = BINDING_GEOMETRY_INSTANCES_MATCH_PREV,
            .dstArrayElement = 0,
            .descriptorCount = 1,
            .descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
            .pBufferInfo     = &infos[ BINDING_GEOMETRY_INSTANCES_MATCH_PREV ],
        },
        {
            .sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstSet          = buffersDescSets[ frameIndex ],
            .dstBinding      = BINDING_PREV_POSITIONS_BUFFER_DYNAMIC,
            .dstArrayElement = 0,
            .descriptorCount = 1,
            .descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
            .pBufferInfo     = &infos[ BINDING_PREV_POSITIONS_BUFFER_DYNAMIC ],
        },
        {
            .sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstSet          = buffersDescSets[ frameIndex ],
            .dstBinding      = BINDING_PREV_INDEX_BUFFER_DYNAMIC,
            .dstArrayElement = 0,
            .descriptorCount = 1,
            .descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
            .pBufferInfo     = &infos[ BINDING_PREV_INDEX_BUFFER_DYNAMIC ],
        },
        {
            .sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstSet          = buffersDescSets[ frameIndex ],
            .dstBinding      = BINDING_STATIC_TEXCOORD_LAYER_1,
            .dstArrayElement = 0,
            .descriptorCount = 1,
            .descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
            .pBufferInfo     = &infos[ BINDING_STATIC_TEXCOORD_LAYER_1 ],
        },
        {
            .sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstSet          = buffersDescSets[ frameIndex ],
            .dstBinding      = BINDING_STATIC_TEXCOORD_LAYER_2,
            .dstArrayElement = 0,
            .descriptorCount = 1,
            .descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
            .pBufferInfo     = &infos[ BINDING_STATIC_TEXCOORD_LAYER_2 ],
        },
        {
            .sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstSet          = buffersDescSets[ frameIndex ],
            .dstBinding      = BINDING_STATIC_TEXCOORD_LAYER_3,
            .dstArrayElement = 0,
            .descriptorCount = 1,
            .descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
            .pBufferInfo     = &infos[ BINDING_STATIC_TEXCOORD_LAYER_3 ],
        },
        {
            .sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstSet          = buffersDescSets[ frameIndex ],
            .dstBinding      = BINDING_DYNAMIC_TEXCOORD_LAYER_1,
            .dstArrayElement = 0,
            .descriptorCount = 1,
            .descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
            .pBufferInfo     = &infos[ BINDING_DYNAMIC_TEXCOORD_LAYER_1 ],
        },
        {
            .sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstSet          = buffersDescSets[ frameIndex ],
            .dstBinding      = BINDING_DYNAMIC_TEXCOORD_LAYER_2,
            .dstArrayElement = 0,
            .descriptorCount = 1,
            .descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
            .pBufferInfo     = &infos[ BINDING_DYNAMIC_TEXCOORD_LAYER_2 ],
        },
        {
            .sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstSet          = buffersDescSets[ frameIndex ],
            .dstBinding      = BINDING_DYNAMIC_TEXCOORD_LAYER_3,
            .dstArrayElement = 0,
            .descriptorCount = 1,
            .descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
            .pBufferInfo     = &infos[ BINDING_DYNAMIC_TEXCOORD_LAYER_3 ],
        },
    };
    assert( CheckBindings( writes ) );

    static_assert( std::size( infos ) == std::size( writes ) );

    vkUpdateDescriptorSets( device, std::size( writes ), writes, 0, nullptr );
}

void RTGL1::ASManager::UpdateASDescriptors( uint32_t frameIndex )
{
    VkAccelerationStructureKHR asHandle = tlas[ frameIndex ]->GetAS();
    assert( asHandle != VK_NULL_HANDLE );

    VkWriteDescriptorSetAccelerationStructureKHR asInfo = {
        .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR,
        .accelerationStructureCount = 1,
        .pAccelerationStructures    = &asHandle,
    };

    VkWriteDescriptorSet wrt = {
        .sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .pNext           = &asInfo,
        .dstSet          = asDescSets[ frameIndex ],
        .dstBinding      = BINDING_ACCELERATION_STRUCTURE_MAIN,
        .dstArrayElement = 0,
        .descriptorCount = 1,
        .descriptorType  = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR,
    };

    vkUpdateDescriptorSets( device, 1, &wrt, 0, nullptr );
}

RTGL1::ASManager::~ASManager()
{
    for( auto& as : allStaticBlas )
    {
        as->Destroy();
    }
    for( auto* list : { &instancedModels, &retiredInstancedModels } )
    {
        for( auto& m : *list )
        {
            for( auto& b : m.blas )
            {
                if( b )
                {
                    b->Destroy();
                }
            }
        }
    }

    for( uint32_t i = 0; i < MAX_FRAMES_IN_FLIGHT; i++ )
    {
        for( auto& as : allDynamicBlas[ i ] )
        {
            as->Destroy();
        }

        tlas[ i ]->Destroy();
    }

    vkDestroyDescriptorPool( device, descPool, nullptr );
    vkDestroyDescriptorSetLayout( device, buffersDescSetLayout, nullptr );
    vkDestroyDescriptorSetLayout( device, asDescSetLayout, nullptr );
    vkDestroyFence( device, staticCopyFence, nullptr );
}

bool RTGL1::ASManager::SetupBLAS( BLASComponent& blas, const VertexCollector& vertCollector )
{
    const auto  filter = blas.GetFilter();
    const auto& geoms  = vertCollector.GetASGeometries( filter );

    blas.SetGeometryCount( static_cast< uint32_t >( geoms.size() ) );

    if( blas.IsEmpty() )
    {
        return false;
    }

    const auto& ranges     = vertCollector.GetASBuildRangeInfos( filter );
    const auto& primCounts = vertCollector.GetPrimitiveCounts( filter );

    const bool fastTrace = !IsFastBuild( filter );
    const bool update    = false;

    // get AS size and create buffer for AS
    const auto buildSizes =
        asBuilder->GetBottomBuildSizes( geoms.size(), geoms.data(), primCounts.data(), fastTrace );

    // if no buffer, or it was created, but its size is too small for current AS
    blas.RecreateIfNotValid( buildSizes, allocator );

    assert( blas.GetAS() != VK_NULL_HANDLE );

    // add BLAS, all passed arrays must be alive until BuildBottomLevel() call
    asBuilder->AddBLAS( blas.GetAS(),
                        geoms.size(),
                        geoms.data(),
                        ranges.data(),
                        buildSizes,
                        fastTrace,
                        update,
                        blas.GetFilter() & VertexCollectorFilterTypeFlagBits::CF_STATIC_MOVABLE );

    return true;
}

void RTGL1::ASManager::UpdateBLAS( BLASComponent& blas, const VertexCollector& vertCollector )
{
    const auto  filter = blas.GetFilter();
    const auto& geoms  = vertCollector.GetASGeometries( filter );

    blas.SetGeometryCount( static_cast< uint32_t >( geoms.size() ) );

    if( blas.IsEmpty() )
    {
        return;
    }

    const auto& ranges     = vertCollector.GetASBuildRangeInfos( filter );
    const auto& primCounts = vertCollector.GetPrimitiveCounts( filter );

    const bool fastTrace = !IsFastBuild( filter );
    // must be just updated
    const bool update = true;

    const auto buildSizes =
        asBuilder->GetBottomBuildSizes( geoms.size(), geoms.data(), primCounts.data(), fastTrace );

    assert( blas.IsValid( buildSizes ) );
    assert( blas.GetAS() != VK_NULL_HANDLE );

    // add BLAS, all passed arrays must be alive until BuildBottomLevel() call
    asBuilder->AddBLAS( blas.GetAS(),
                        geoms.size(),
                        geoms.data(),
                        ranges.data(),
                        buildSizes,
                        fastTrace,
                        update,
                        blas.GetFilter() & VertexCollectorFilterTypeFlagBits::CF_STATIC_MOVABLE );
}

RTGL1::StaticGeometryToken RTGL1::ASManager::BeginStaticGeometry()
{
    // the whole static vertex data must be recreated, clear previous data
    collectorStatic->Reset();
    windRanges.clear();
    grass.patches.clear();
    grass.look.clear();
    grass.places.clear();
    grass.wanted.clear();
    geomInfoMgr->ResetOnlyStatic();

    // BLASes may be in use: destroyed in SubmitStaticGeometry, after waiting for the device
    for( auto& m : instancedModels )
    {
        retiredInstancedModels.push_back( std::move( m ) );
    }
    instancedModels.clear();
    modelInstances.clear();
    instancedTlasInstances.clear();
    instancedSway.clear();

    return StaticGeometryToken( InitAsExisting );
}

void RTGL1::ASManager::SubmitStaticGeometry( StaticGeometryToken& token )
{
    assert( token );
    token = {};

    // static geometry submission happens very infrequently, e.g. on level load
    vkDeviceWaitIdle( device );

    typedef VertexCollectorFilterTypeFlagBits FT;

    auto staticFlags = FT::CF_STATIC_NON_MOVABLE | FT::CF_STATIC_MOVABLE;

    for( auto& m : retiredInstancedModels )
    {
        for( auto& b : m.blas )
        {
            if( b )
            {
                b->Destroy();
            }
        }
    }
    retiredInstancedModels.clear();

    // destroy previous static
    for( auto& staticBlas : allStaticBlas )
    {
        assert( !( staticBlas->GetFilter() & FT::CF_DYNAMIC ) );

        // if flags have any of static bits
        if( staticBlas->GetFilter() & staticFlags )
        {
            staticBlas->Destroy();
            staticBlas->SetGeometryCount( 0 );
        }
    }

    assert( asBuilder->IsEmpty() );

    // skip if all static geometries are empty
    if( collectorStatic->AreGeometriesEmpty( staticFlags ) && instancedModels.empty() )
    {
        return;
    }

    VkCommandBuffer cmd = cmdManager->StartGraphicsCmd();

    // copy from staging with barrier
    collectorStatic->CopyFromStaging( cmd );

    // setup static blas
    for( auto& staticBlas : allStaticBlas )
    {
        // if flags have any of static bits
        if( staticBlas->GetFilter() & staticFlags )
        {
            SetupBLAS( *staticBlas, *collectorStatic );
        }
    }

    // instanced models: one BLAS per model and kind, fast trace
    for( auto& m : instancedModels )
    {
        for( int kind = 0; kind < INSTANCED_KINDS; kind++ )
        {
            if( m.geoms[ kind ].empty() )
            {
                continue;
            }
            m.blas[ kind ]->SetGeometryCount( uint32_t( m.geoms[ kind ].size() ) );
            const auto sizes = asBuilder->GetBottomBuildSizes(
                m.geoms[ kind ].size(), m.geoms[ kind ].data(), m.primCounts[ kind ].data(), true, m.wind );
            m.blas[ kind ]->RecreateIfNotValid( sizes, allocator );
            asBuilder->AddBLAS( m.blas[ kind ]->GetAS(),
                                m.geoms[ kind ].size(),
                                m.geoms[ kind ].data(),
                                m.ranges[ kind ].data(),
                                sizes,
                                true,
                                false,
                                m.wind );
        }
    }

    // build AS
    asBuilder->BuildBottomLevel( cmd );

    // submit geom info, in case if rgStartNewScene and rgSubmitStaticGeometries
    // were out of rgStartFrame - rgDrawFrame, so static geominfo-s won't be
    // erased on GeomInfoManager::PrepareForFrame
    geomInfoMgr->CopyFromStaging( cmd, 0, false );
    geomInfoMgr->CopyInstancedFromStaging( cmd );

    // TLAS instances of the instanced models, now that their BLASes have addresses
    RebuildInstancedTlasList();

    // submit and wait
    cmdManager->Submit( cmd, staticCopyFence );
    Utils::WaitAndResetFence( device, staticCopyFence );

    MemoryAllocator::LogDedicatedUsage( "after static geometry" );
}

std::optional< uint32_t > RTGL1::ASManager::AddInstancedModel( std::span< const RgMeshPrimitiveInfo > parts,
                                                              const TextureManager& textureManager,
                                                              bool                  wind,
                                                              bool                  grass )
{
    typedef VertexCollectorFilterTypeFlagBits FT;

    InstancedModel m;
    m.wind  = wind;
    m.grass = wind || grass;
    for( const RgMeshPrimitiveInfo& p : parts )
    {
        auto textures = textureManager.GetTexturesForLayers( p );
        auto colors   = textureManager.GetColorForLayers( p );
        auto t        = collectorStatic->AddTemplatePrimitive( p, textures, colors );
        if( !t )
        {
            continue;
        }
        // 0 opaque, 1 alpha-tested, 2 crown (camera only), 3 shadow proxy
        const int kind = ( p.flags & RG_MESH_PRIMITIVE_SHADOW_PROXY ) ? 3
                         : ( p.flags & RG_MESH_PRIMITIVE_ALPHA_TESTED ) ? 1
                         : ( p.flags & RG_MESH_PRIMITIVE_CANOPY )       ? 2
                                                                        : 0;
        if( m.grass || kind == 2 )
        {
            t->info.flags |= GEOM_INST_FLAG_VERTEX_AO;
        }
        m.geoms[ kind ].push_back( t->geom );
        m.ranges[ kind ].push_back( VkAccelerationStructureBuildRangeInfoKHR{
            .primitiveCount = t->triangleCount, .primitiveOffset = 0, .firstVertex = 0, .transformOffset = 0 } );
        m.primCounts[ kind ].push_back( t->triangleCount );
        if( wind )
        {
            t->info.flags |= GEOM_INST_FLAG_WIND;
        }
        m.infos[ kind ].push_back( t->info );
        if( wind )
        {
            WindRange r = { .vertexBase  = t->info.baseVertexIndex,
                            .vertexCount = t->info.vertexCount,
                            .model       = uint32_t( instancedModels.size() ),
                            .boundsMin   = { 1e30f, 1e30f, 1e30f },
                            .boundsMax   = { -1e30f, -1e30f, -1e30f },
                            .active      = false };
            for( uint32_t v = 0; v < p.vertexCount; v++ )
            {
                for( int k = 0; k < 3; k++ )
                {
                    r.boundsMin[ k ] = std::min( r.boundsMin[ k ], p.pVertices[ v ].position[ k ] );
                    r.boundsMax[ k ] = std::max( r.boundsMax[ k ], p.pVertices[ v ].position[ k ] );
                }
            }
            windRanges.push_back( r );
        }
    }
    if( m.geoms[ 0 ].empty() && m.geoms[ 1 ].empty() )
    {
        return std::nullopt;
    }
    for( int kind = 0; kind < INSTANCED_KINDS; kind++ )
    {
        if( !m.geoms[ kind ].empty() )
        {
            m.blas[ kind ] = std::make_unique< BLASComponent >(
                device,
                FT::CF_STATIC_NON_MOVABLE | ( kind == 1 ? FT::PT_ALPHA_TESTED : FT::PT_OPAQUE ) | FT::PV_WORLD_0 );
        }
    }
    instancedModels.push_back( std::move( m ) );
    return uint32_t( instancedModels.size() - 1 );
}

void RTGL1::ASManager::RebuildInstancedTlasList()
{
    instancedTlasInstances.clear();
    instancedTlasInstances.reserve( modelInstances.size() );
    instancedSway.clear();
    for( const ModelInstance& mi : modelInstances )
    {
        const auto& blas = instancedModels[ mi.model ].blas[ mi.kind ];
        if( !blas || blas->GetAS() == VK_NULL_HANDLE )
        {
            continue;
        }
        static_assert( sizeof( mi.transform ) == sizeof( VkTransformMatrixKHR ) );
        VkAccelerationStructureInstanceKHR inst = {};
        memcpy( &inst.transform, &mi.transform, sizeof( VkTransformMatrixKHR ) );
        inst.instanceCustomIndex =
            INSTANCE_CUSTOM_INDEX_FLAG_INSTANCED | ( mi.geomInfoOffset << INSTANCE_CUSTOM_INDEX_GEOM_SHIFT );
        inst.mask                           = INSTANCE_MASK_WORLD_0;
        inst.accelerationStructureReference = blas->GetASAddress();
        if( mi.kind == 1 )
        {
            inst.instanceShaderBindingTableRecordOffset = SBT_INDEX_HITGROUP_ALPHA_TESTED;
            inst.flags = VK_GEOMETRY_INSTANCE_FORCE_NO_OPAQUE_BIT_KHR |
                         VK_GEOMETRY_INSTANCE_TRIANGLE_FRONT_COUNTERCLOCKWISE_BIT_KHR;
        }
        else
        {
            inst.instanceShaderBindingTableRecordOffset = SBT_INDEX_HITGROUP_FULLY_OPAQUE;
            inst.flags = VK_GEOMETRY_INSTANCE_FORCE_OPAQUE_BIT_KHR |
                         VK_GEOMETRY_INSTANCE_TRIANGLE_FRONT_COUNTERCLOCKWISE_BIT_KHR;
        }
        if( mi.kind == 2 )
        {
            // tree crown: camera / reflections only; shaded with its vertex data
            inst.mask = INSTANCE_MASK_GRASS;
            inst.instanceCustomIndex |= INSTANCE_CUSTOM_INDEX_FLAG_CANOPY;
        }
        else if( mi.kind == 3 )
        {
            // its low-detail stand-in, for shadow and indirect rays
            inst.mask = INSTANCE_MASK_SHADOW_PROXY;
        }
        if( instancedModels[ mi.model ].grass )
        {
            // grass blades are single cards: seen from both sides. Only primary and reflection
            // rays see grass: shadow / AO / indirect rays skip it (its own mask)
            inst.flags |= VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR;
            inst.mask = INSTANCE_MASK_GRASS;
            inst.instanceCustomIndex |= INSTANCE_CUSTOM_INDEX_FLAG_GRASS;
        }
        instancedTlasInstances.push_back( inst );
        instancedSway.push_back( ( mi.kind == 2 || mi.kind == 3 ) && !instancedModels[ mi.model ].grass ? 1 : 0 );
    }
}

void RTGL1::ASManager::SetTaggedTransform( uint32_t tag, const RgTransform& transform )
{
    bool changed = false;
    for( ModelInstance& mi : modelInstances )
    {
        if( mi.tag != tag )
        {
            continue;
        }
        const bool same = std::memcmp( &mi.transform, &transform, sizeof( RgTransform ) ) == 0;
        if( same && !mi.moving )
        {
            continue;
        }
        std::vector< ShGeometryInstance > infos = instancedModels[ mi.model ].infos[ mi.kind ];
        const float                       cur[ 16 ]  = RG_MATRIX_TRANSPOSED( transform );
        const float                       prev[ 16 ] = RG_MATRIX_TRANSPOSED( mi.transform );
        for( auto& i : infos )
        {
            memcpy( i.model, cur, sizeof( cur ) );
            memcpy( i.prevModel, prev, sizeof( prev ) );
        }
        geomInfoMgr->RewriteInstancedGeomInfos( mi.geomInfoOffset, infos );
        mi.moving    = !same;
        mi.transform = transform;
        changed      = true;
    }
    if( changed )
    {
        instancedGeomDirty = true;
        RebuildInstancedTlasList();
    }
}

void RTGL1::ASManager::ApplyPendingTaggedInstances()
{
    // editor changes to tagged instances (placed trees, their preview)
    if( !pendingTagged.empty() )
    {
        taggedFit = true;
        for( const auto& [ tag, list ] : pendingTagged )
        {
            taggedFit &= ApplyTaggedInstances( tag, list );
        }
        pendingTagged.clear();
    }
}

void RTGL1::ASManager::ReplaceTaggedInstances( uint32_t                                              tag,
                                               std::span< const std::pair< uint32_t, RgTransform > > list )
{
    // applied when the next frame's TLAS is prepared: never between its prepare and build
    pendingTagged[ tag ].assign( list.begin(), list.end() );
}

bool RTGL1::ASManager::ApplyTaggedInstances( uint32_t tag, const std::vector< std::pair< uint32_t, RgTransform > >& list )
{
    std::vector< ModelInstance > kept, old;
    for( auto& mi : modelInstances )
    {
        ( mi.tag == tag ? old : kept ).push_back( mi );
    }
    bool ok   = true;
    auto same = []( const RgTransform& a, const RgTransform& b ) {
        return std::memcmp( &a, &b, sizeof( RgTransform ) ) == 0;
    };
    std::vector< bool > reused( old.size(), false );
    // slots of the old instances that aren't kept, for the new ones to reuse
    auto freeOld = [ & ]() {
        for( size_t k = 0; k < old.size(); k++ )
        {
            if( !reused[ k ] )
            {
                freeGeomSlots[ { old[ k ].model, old[ k ].kind } ].push_back( old[ k ].geomInfoOffset );
                reused[ k ] = true;
            }
        }
    };
    // unchanged instances keep their geometry infos
    std::vector< bool > isNew( list.size(), false );
    for( size_t li = 0; li < list.size(); li++ )
    {
        const auto& [ model, transform ] = list[ li ];
        if( model >= instancedModels.size() )
        {
            continue;
        }
        bool found = false;
        for( size_t k = 0; k < old.size(); k++ )
        {
            if( !reused[ k ] && old[ k ].model == model && same( old[ k ].transform, transform ) )
            {
                // all kinds of that instance were pushed in a row
                for( size_t j = k; j < old.size() && old[ j ].model == model && same( old[ j ].transform, transform ); j++ )
                {
                    if( !reused[ j ] )
                    {
                        reused[ j ] = true;
                        kept.push_back( old[ j ] );
                    }
                }
                found = true;
                break;
            }
        }
        isNew[ li ] = !found;
    }
    freeOld();
    for( size_t li = 0; li < list.size(); li++ )
    {
        if( !isNew[ li ] )
        {
            continue;
        }
        const auto& [ model, transform ] = list[ li ];
        const InstancedModel& m = instancedModels[ model ];
        for( uint32_t kind = 0; kind < INSTANCED_KINDS; kind++ )
        {
            if( m.infos[ kind ].empty() )
            {
                continue;
            }
            if( kept.size() + INSTANCED_KINDS > MAX_INSTANCED_TLAS_INSTANCES )
            {
                ok = false;
                break;
            }
            std::vector< ShGeometryInstance > infos = m.infos[ kind ];
            for( auto& i : infos )
            {
                const float tr[ 16 ] = RG_MATRIX_TRANSPOSED( transform );
                memcpy( i.model, tr, sizeof( tr ) );
                memcpy( i.prevModel, tr, sizeof( tr ) );
            }
            std::optional< uint32_t > offset;
            auto& slots = freeGeomSlots[ { model, kind } ];
            if( !slots.empty() )
            {
                offset = slots.back();
                slots.pop_back();
                geomInfoMgr->RewriteInstancedGeomInfos( *offset, infos );
            }
            else
            {
                offset = geomInfoMgr->WriteInstancedGeomInfos( infos );
            }
            if( !offset || *offset >= ( 1u << ( 24 - INSTANCE_CUSTOM_INDEX_GEOM_SHIFT ) ) )
            {
                ok = false;
                break;
            }
            kept.push_back( ModelInstance{
                .model = model, .kind = kind, .transform = transform, .geomInfoOffset = *offset, .tag = tag } );
            instancedGeomDirty = true;
        }
    }
    modelInstances = std::move( kept );
    RebuildInstancedTlasList();
    return ok;
}

bool RTGL1::ASManager::AddModelInstance( uint32_t model, const RgTransform& transform, uint32_t tag )
{
    if( model >= instancedModels.size() )
    {
        return false;
    }
    if( modelInstances.size() + INSTANCED_KINDS > MAX_INSTANCED_TLAS_INSTANCES )
    {
        return false;
    }
    const InstancedModel& m = instancedModels[ model ];
    for( uint32_t kind = 0; kind < INSTANCED_KINDS; kind++ )
    {
        if( m.infos[ kind ].empty() )
        {
            continue;
        }
        std::vector< ShGeometryInstance > infos = m.infos[ kind ];
        for( auto& i : infos )
        {
            const float tr[ 16 ] = RG_MATRIX_TRANSPOSED( transform );
            memcpy( i.model, tr, sizeof( tr ) );
            memcpy( i.prevModel, tr, sizeof( tr ) );
        }
        const auto offset = geomInfoMgr->WriteInstancedGeomInfos( infos );
        // the offset must fit into the custom index next to the flags
        if( !offset || *offset >= ( 1u << ( 24 - INSTANCE_CUSTOM_INDEX_GEOM_SHIFT ) ) )
        {
            return false;
        }
        modelInstances.push_back( ModelInstance{
            .model = model, .kind = kind, .transform = transform, .geomInfoOffset = *offset, .tag = tag } );
    }
    return true;
}

RTGL1::DynamicGeometryToken RTGL1::ASManager::BeginDynamicGeometry( VkCommandBuffer cmd,
                                                                    uint32_t        frameIndex )
{
    scratchBuffer->Reset();

    // store data of current frame to use it in the next one
    CopyDynamicDataToPrevBuffers( cmd,
                                  Utils::GetPreviousByModulo( frameIndex, MAX_FRAMES_IN_FLIGHT ) );

    // dynamic AS must be recreated
    collectorDynamic[ frameIndex ]->Reset();

    return DynamicGeometryToken( InitAsExisting );
}

bool RTGL1::ASManager::AddMeshPrimitive( uint32_t                   frameIndex,
                                         const RgMeshInfo&          mesh,
                                         const RgMeshPrimitiveInfo& primitive,
                                         uint64_t                   uniqueID,
                                         bool                       isStatic,
                                         const TextureManager&      textureManager,
                                         GeomInfoManager&           geomInfoManager )
{
    auto textures = textureManager.GetTexturesForLayers( primitive );
    auto colors   = textureManager.GetColorForLayers( primitive );
    auto detail   = textureManager.GetMaterialTextures(
        primitive.pEditorInfo && primitive.pEditorInfo->surfaceDetailExists
            ? primitive.pEditorInfo->surfaceDetail.pDetailMaterialName
            : nullptr );

    auto& collector = isStatic ? collectorStatic : collectorDynamic[ frameIndex ];

    return collector->AddPrimitive( frameIndex,
                                    isStatic,
                                    mesh,
                                    primitive,
                                    uniqueID,
                                    textures,
                                    colors,
                                    detail,
                                    geomInfoManager );
}

RgGeometryCounts RTGL1::ASManager::GetGeometryCounts( uint32_t frameIndex ) const
{
    const auto& moving = *collectorDynamic[ frameIndex ];
    return RgGeometryCounts{
        .geometries       = moving.GetCurrentGeometryCount(),
        .geometriesMax    = MAX_BOTTOM_LEVEL_GEOMETRIES_COUNT,
        .vertices         = moving.GetCurrentVertexCount(),
        .verticesMax      = MAX_DYNAMIC_VERTEX_COUNT,
        .indices          = moving.GetCurrentIndexCount(),
        .indicesMax       = VertexCollector::MAX_DYNAMIC_INDEX_COUNT,
        .mapGeometries    = collectorStatic->GetCurrentGeometryCount(),
        .mapGeometriesMax = MAX_BOTTOM_LEVEL_GEOMETRIES_COUNT,
        .leftOut          = moving.GetLeftOutCount(),
    };
}

void RTGL1::ASManager::SubmitDynamicGeometry( DynamicGeometryToken& token,
                                              VkCommandBuffer       cmd,
                                              uint32_t              frameIndex )
{
    assert( token );
    token = {};

    CmdLabel label( cmd, "Building dynamic BLAS" );
    using FT = VertexCollectorFilterTypeFlagBits;

    auto& colDyn = *collectorDynamic[ frameIndex ];

    colDyn.CopyFromStaging( cmd );

    assert( asBuilder->IsEmpty() );

    bool toBuild = false;

    // recreate dynamic blas
    for( auto& dynamicBlas : allDynamicBlas[ frameIndex ] )
    {
        // must be dynamic
        assert( dynamicBlas->GetFilter() & FT::CF_DYNAMIC );

        toBuild |= SetupBLAS( *dynamicBlas, colDyn );
    }

    if( !toBuild )
    {
        return;
    }

    // build BLAS
    asBuilder->BuildBottomLevel( cmd );

    // sync AS access
    Utils::ASBuildMemoryBarrier( cmd );
}

bool RTGL1::ASManager::SetupTLASInstanceFromBLAS( const BLASComponent& blas,
                                                  uint32_t             rayCullMaskWorld,
                                                  bool                 allowGeometryWithSkyFlag,
                                                  VkAccelerationStructureInstanceKHR& instance )
{
    typedef VertexCollectorFilterTypeFlagBits FT;

    if( blas.GetAS() == VK_NULL_HANDLE || blas.IsEmpty() )
    {
        return false;
    }

    auto filter = blas.GetFilter();

    instance.accelerationStructureReference = blas.GetASAddress();

    instance.transform = RG_TRANSFORM_IDENTITY;

    instance.instanceCustomIndex = 0;


    if( filter & FT::CF_DYNAMIC )
    {
        // for choosing buffers with dynamic data
        instance.instanceCustomIndex = INSTANCE_CUSTOM_INDEX_FLAG_DYNAMIC;
    }


    if( filter & FT::PV_FIRST_PERSON )
    {
        instance.mask = INSTANCE_MASK_FIRST_PERSON;
        instance.instanceCustomIndex |= INSTANCE_CUSTOM_INDEX_FLAG_FIRST_PERSON;
    }
    else if( filter & FT::PV_FIRST_PERSON_VIEWER )
    {
        instance.mask = INSTANCE_MASK_FIRST_PERSON_VIEWER;
        instance.instanceCustomIndex |= INSTANCE_CUSTOM_INDEX_FLAG_FIRST_PERSON_VIEWER;
    }
    else
    {
        // also check rayCullMaskWorld, if world part is not included in the cull mask,
        // then don't add it to BLAS at all, it helps culling PT_REFLECT if it was a world part

        if( filter & FT::PV_WORLD_0 )
        {
            // Dynamic world geometry uses INSTANCE_MASK_WORLD_1 so static shadow map baking
            // can hardware-cull dynamic entities (WORLD_0 only) and runtime static-light rays
            // can hardware-cull the entire static world (WORLD_1 only).
            const bool isDyn = ( filter & FT::CF_DYNAMIC ) != 0;
            instance.mask    = isDyn ? INSTANCE_MASK_WORLD_1 : INSTANCE_MASK_WORLD_0;

            if( !( rayCullMaskWorld & instance.mask ) )
            {
                instance = {};
                return false;
            }
        }
        else if( filter & FT::PV_WORLD_1 )
        {
            instance.mask = INSTANCE_MASK_WORLD_1;

            if( !( rayCullMaskWorld & INSTANCE_MASK_WORLD_1 ) )
            {
                instance = {};
                return false;
            }
        }
        else if( filter & FT::PV_WORLD_2 )
        {
            instance.mask = INSTANCE_MASK_WORLD_2;

            if( !( rayCullMaskWorld & INSTANCE_MASK_WORLD_2 ) )
            {
                instance = {};
                return false;
            }

#if RAYCULLMASK_SKY_IS_WORLD2
            if( allowGeometryWithSkyFlag )
            {
                instance.instanceCustomIndex |= INSTANCE_CUSTOM_INDEX_FLAG_SKY;
            }
#else
    #error Handle sky, if there is no WORLD_2
#endif
        }
        else
        {
            assert( 0 );
        }
    }


    if( filter & FT::PT_REFRACT )
    {
        // don't touch first-person
        bool isworld =
            !( filter & FT::PV_FIRST_PERSON ) && !( filter & FT::PV_FIRST_PERSON_VIEWER );

        if( isworld )
        {
            // completely rewrite mask, ignoring INSTANCE_MASK_WORLD_*,
            // if mask contains those world bits, then (mask & (~INSTANCE_MASK_REFRACT))
            // won't actually cull INSTANCE_MASK_REFRACT
            instance.mask = INSTANCE_MASK_REFRACT;
        }
    }


    if( filter & FT::PT_ALPHA_TESTED )
    {
        instance.instanceShaderBindingTableRecordOffset = SBT_INDEX_HITGROUP_ALPHA_TESTED;
        instance.flags = VK_GEOMETRY_INSTANCE_FORCE_NO_OPAQUE_BIT_KHR |
                         VK_GEOMETRY_INSTANCE_TRIANGLE_FRONT_COUNTERCLOCKWISE_BIT_KHR /*|
                         VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR*/
            ;
    }
    else
    {
        assert( ( filter & FT::PT_OPAQUE ) || ( filter & FT::PT_REFRACT ) );

        instance.instanceShaderBindingTableRecordOffset = SBT_INDEX_HITGROUP_FULLY_OPAQUE;
        instance.flags = VK_GEOMETRY_INSTANCE_FORCE_OPAQUE_BIT_KHR |
                         VK_GEOMETRY_INSTANCE_TRIANGLE_FRONT_COUNTERCLOCKWISE_BIT_KHR /*|
                         VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR*/
            ;
    }


    return true;
}

static void WriteInstanceGeomInfo( int32_t*                    instanceGeomInfoOffset,
                                   int32_t*                    instanceGeomCount,
                                   uint32_t                    index,
                                   const RTGL1::BLASComponent& blas )
{
    assert( index < MAX_TOP_LEVEL_INSTANCE_COUNT );

    uint32_t arrayOffset =
        RTGL1::VertexCollectorFilterTypeFlags_GetOffsetInGlobalArray( blas.GetFilter() );
    uint32_t geomCount = blas.GetGeomCount();

    // BLAS must not be empty, if it's added to TLAS
    assert( geomCount < MAX_BOTTOM_LEVEL_GEOMETRIES_COUNT );

    instanceGeomInfoOffset[ index ] = static_cast< int32_t >( arrayOffset );
    instanceGeomCount[ index ]      = static_cast< int32_t >( geomCount );
}

std::pair< RTGL1::ASManager::TLASPrepareResult, RTGL1::ShVertPreprocessing > RTGL1::ASManager::
    PrepareForBuildingTLAS( uint32_t         frameIndex,
                            ShGlobalUniform& uniformData,
                            uint32_t         uniformData_rayCullMaskWorld,
                            bool             allowGeometryWithSkyFlag,
                            bool             disableRTGeometry,
                            bool             disableStaticGeometry ) const
{
    typedef VertexCollectorFilterTypeFlagBits FT;

    static_assert( std::size( TLASPrepareResult{}.instances ) == MAX_TOP_LEVEL_INSTANCE_COUNT,
                   "Change TLASPrepareResult sizes" );


    TLASPrepareResult   r    = {};
    ShVertPreprocessing push = {};


    if( disableRTGeometry )
    {
        return std::make_pair( r, push );
    }


    // write geometry offsets to uniform to access geomInfos
    // with instance ID and local (in terms of BLAS) geometry index in shaders;
    // Note: std140 requires elements to be aligned by sizeof(vec4)
    int32_t* instanceGeomInfoOffset = uniformData.instanceGeomInfoOffset;

    // write geometry counts of each BLAS for iterating in vertex preprocessing
    int32_t* instanceGeomCount = uniformData.instanceGeomCount;

    const std::vector< std::unique_ptr< BLASComponent > >* blasArrays[] = {
        &allStaticBlas,
        &allDynamicBlas[ frameIndex ],
    };

    for( const auto* blasArr : blasArrays )
    {
        for( const auto& blas : *blasArr )
        {
            bool isDynamic = blas->GetFilter() & FT::CF_DYNAMIC;

            if( disableStaticGeometry )
            {
                if( !isDynamic )
                {
                    continue;
                }
            }

            // add to TLAS instances array
            bool isAdded = SetupTLASInstanceFromBLAS( *blas,
                                                      uniformData_rayCullMaskWorld,
                                                      allowGeometryWithSkyFlag,
                                                      r.instances[ r.instanceCount ] );

            if( isAdded )
            {
                // mark bit if dynamic
                if( isDynamic )
                {
                    push.tlasInstanceIsDynamicBits[ r.instanceCount /
                                                    MAX_TOP_LEVEL_INSTANCE_COUNT ] |=
                        1 << ( r.instanceCount % MAX_TOP_LEVEL_INSTANCE_COUNT );
                }

                WriteInstanceGeomInfo(
                    instanceGeomInfoOffset, instanceGeomCount, r.instanceCount, *blas );
                r.instanceCount++;
            }
        }
    }

    push.tlasInstanceCount = r.instanceCount;

    // instanced models: after the regular ones, not part of the vertex preprocessing
    uniformData.instancedGeomInfoBase = int32_t( geomInfoMgr->GetInstancedBase() );
    r.instancedCount                  = 0;
    if( !disableStaticGeometry && ( uniformData_rayCullMaskWorld & INSTANCE_MASK_WORLD_0 ) )
    {
        r.instancedCount = uint32_t( instancedTlasInstances.size() );
    }

    return std::make_pair( r, push );
}

void RTGL1::ASManager::BuildTLAS( VkCommandBuffer          cmd,
                                  uint32_t                 frameIndex,
                                  const TLASPrepareResult& r )
{
    CmdLabel label( cmd, "Building TLAS" );

    if( instancedGeomDirty )
    {
        // the editor placed / moved trees: upload their geometry infos. Earlier frames may still
        // read the region: wait for their shaders before overwriting it
        VkMemoryBarrier b = {
            .sType         = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
            .srcAccessMask = VK_ACCESS_SHADER_READ_BIT,
            .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
        };
        vkCmdPipelineBarrier( cmd,
                              VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_RAY_TRACING_SHADER_BIT_KHR,
                              VK_PIPELINE_STAGE_TRANSFER_BIT,
                              0,
                              1,
                              &b,
                              0,
                              nullptr,
                              0,
                              nullptr );
        geomInfoMgr->CopyInstancedFromStaging( cmd );
        instancedGeomDirty = false;
    }

    const uint32_t totalInstances = r.instanceCount + r.instancedCount;
    if( totalInstances > 0 )
    {
        // fill buffer
        auto* mapped = static_cast< VkAccelerationStructureInstanceKHR* >(
            instanceBuffer->GetMapped( frameIndex ) );

        memcpy(
            mapped, r.instances, r.instanceCount * sizeof( VkAccelerationStructureInstanceKHR ) );
        if( r.instancedCount > 0 )
        {
            // tree crowns and their shadow proxies sway (the shaders apply the same tilt). In our own memory:
            // reading what is meant for the graphics card is very slow
            const VkAccelerationStructureInstanceKHR* source = instancedTlasInstances.data();
            if( treeSway.angle != 0 )
            {
                swayedInstances.assign( instancedTlasInstances.begin(), instancedTlasInstances.begin() + r.instancedCount );
                for( uint32_t i = 0; i < r.instancedCount && i < instancedSway.size(); i++ )
                {
                    if( instancedSway[ i ] )
                    {
                        treeSway.Apply( swayedInstances[ i ].transform.matrix );
                    }
                }
                source = swayedInstances.data();
            }
            memcpy( mapped + r.instanceCount,
                    source,
                    r.instancedCount * sizeof( VkAccelerationStructureInstanceKHR ) );
        }

        instanceBuffer->CopyFromStaging(
            cmd, frameIndex, VkDeviceSize( totalInstances ) * sizeof( VkAccelerationStructureInstanceKHR ) );
    }


    TLASComponent* pCurrentTLAS = tlas[ frameIndex ].get();


    VkAccelerationStructureGeometryKHR instGeom = {
        .sType        = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR,
        .geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR,
        .geometry     = {
            .instances = {
                .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR,
                .arrayOfPointers = VK_FALSE,
                .data = {
                    .deviceAddress = totalInstances > 0 ? instanceBuffer->GetDeviceAddress() : 0,
                },
            },
        },
        .flags = VK_GEOMETRY_OPAQUE_BIT_KHR,
    };

    // get AS size and create buffer for AS
    VkAccelerationStructureBuildSizesInfoKHR buildSizes =
        asBuilder->GetTopBuildSizes( &instGeom, totalInstances, false );

    // if previous buffer's size is not enough
    pCurrentTLAS->RecreateIfNotValid( buildSizes, allocator );

    VkAccelerationStructureBuildRangeInfoKHR range = {};
    range.primitiveCount                           = totalInstances;


    // build
    assert( asBuilder->IsEmpty() );

    assert( pCurrentTLAS->GetAS() != VK_NULL_HANDLE );
    asBuilder->AddTLAS( pCurrentTLAS->GetAS(), &instGeom, &range, buildSizes, true, false );

    asBuilder->BuildTopLevel( cmd );


    // sync AS access
    Utils::ASBuildMemoryBarrier( cmd );


    // shader desc access
    UpdateASDescriptors( frameIndex );
}

void RTGL1::ASManager::CopyDynamicDataToPrevBuffers( VkCommandBuffer cmd, uint32_t frameIndex )
{
    uint32_t vertCount  = collectorDynamic[ frameIndex ]->GetCurrentVertexCount();
    uint32_t indexCount = collectorDynamic[ frameIndex ]->GetCurrentIndexCount();

    if( vertCount > 0 )
    {
        VkBufferCopy vertRegion = {
            .srcOffset = 0,
            .dstOffset = 0,
            .size      = vertCount * sizeof( ShVertex ),
        };

        vkCmdCopyBuffer( cmd,
                         collectorDynamic[ frameIndex ]->GetVertexBuffer(),
                         previousDynamicPositions.GetBuffer(),
                         1,
                         &vertRegion );
    }

    if( indexCount > 0 )
    {
        VkBufferCopy indexRegion = {
            .srcOffset = 0,
            .dstOffset = 0,
            .size      = indexCount * sizeof( uint32_t ),
        };

        vkCmdCopyBuffer( cmd,
                         collectorDynamic[ frameIndex ]->GetIndexBuffer(),
                         previousDynamicIndices.GetBuffer(),
                         1,
                         &indexRegion );
    }
}

void RTGL1::ASManager::OnVertexPreprocessingBegin( VkCommandBuffer cmd,
                                                   uint32_t        frameIndex,
                                                   bool            onlyDynamic )
{
    if( !onlyDynamic )
    {
        collectorStatic->InsertVertexPreprocessBeginBarrier( cmd );
    }

    collectorDynamic[ frameIndex ]->InsertVertexPreprocessBeginBarrier( cmd );
}

void RTGL1::ASManager::OnVertexPreprocessingFinish( VkCommandBuffer cmd,
                                                    uint32_t        frameIndex,
                                                    bool            onlyDynamic )
{
    if( !onlyDynamic )
    {
        collectorStatic->InsertVertexPreprocessFinishBarrier( cmd );
    }

    collectorDynamic[ frameIndex ]->InsertVertexPreprocessFinishBarrier( cmd );
}

bool RTGL1::ASManager::IsFastBuild( VertexCollectorFilterTypeFlags filter )
{
    typedef VertexCollectorFilterTypeFlagBits FT;

    // fast trace for static non-movable,
    // fast build for dynamic and movable
    // (TODO: fix: device lost occurs on heavy scenes if with movable)
    return ( filter & FT::CF_DYNAMIC ) /* || (filter & FT::CF_STATIC_MOVABLE)*/;
}

VkDescriptorSet RTGL1::ASManager::GetBuffersDescSet( uint32_t frameIndex ) const
{
    return buffersDescSets[ frameIndex ];
}

VkDescriptorSet RTGL1::ASManager::GetTLASDescSet( uint32_t frameIndex ) const
{
    // if TLAS wasn't built, return null
    if( tlas[ frameIndex ]->GetAS() == VK_NULL_HANDLE )
    {
        return VK_NULL_HANDLE;
    }

    return asDescSets[ frameIndex ];
}

VkDescriptorSetLayout RTGL1::ASManager::GetBuffersDescSetLayout() const
{
    return buffersDescSetLayout;
}

VkDescriptorSetLayout RTGL1::ASManager::GetTLASDescSetLayout() const
{
    return asDescSetLayout;
}

namespace
{
constexpr uint32_t GRASS_PLACE_BLADES = 512;
constexpr uint32_t GRASS_PER_FRAME    = 24; // places filled in one frame
}

void RTGL1::ASManager::SetGrass( std::vector< GrassPatch >&& patches, uint32_t maxBlades, const TextureManager& textureManager )
{
    if( patches.empty() )
    {
        return;
    }
    size_t blades = 0, parts = 0;
    for( const auto& p : patches )
    {
        blades += p.blades.size();
        parts += ( p.blades.size() + GRASS_PLACE_BLADES - 1 ) / GRASS_PLACE_BLADES;
    }
    const auto count = uint32_t( std::min< size_t >( maxBlades / GRASS_PLACE_BLADES, parts ) );

    // empty blades, all in one point
    std::vector< RgPrimitiveVertex > vertices( GRASS_PLACE_BLADES * 3 );
    std::vector< uint32_t >          indices;
    for( uint32_t b = 0; b < GRASS_PLACE_BLADES; b++ )
    {
        // instances face the other way than the static scene geometry
        indices.insert( indices.end(), { b * 3, b * 3 + 2, b * 3 + 1 } );
    }
    auto part = [ & ]( const std::string& texture ) {
        return RgMeshPrimitiveInfo{
            .pPrimitiveNameInMesh = "rt_veg_grass",
            .primitiveIndexInMesh = 0,
            .flags         = RgMeshPrimitiveFlags( RG_MESH_PRIMITIVE_DONT_GENERATE_NORMALS | RG_MESH_PRIMITIVE_FOLIAGE ),
            .pVertices     = vertices.data(),
            .vertexCount   = uint32_t( vertices.size() ),
            .pIndices      = indices.data(),
            .indexCount    = uint32_t( indices.size() ),
            .pTextureName  = texture.c_str(),
            .textureFrame  = 0,
            .color         = 0xFFFFFFFF,
            .emissive      = 0.0f,
            .pEditorInfo   = nullptr,
        };
    };
    for( uint32_t i = 0; i < count; i++ )
    {
        const auto p     = part( patches[ 0 ].texture );
        const auto model = AddInstancedModel( std::span( &p, 1 ), textureManager, true );
        if( !model || !AddModelInstance( *model, RgTransform{ { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 } } } ) )
        {
            break;
        }
        // far away until it is filled
        auto& r       = windRanges.back();
        r.vertexCount = 0;
        for( int k = 0; k < 3; k++ )
        {
            r.boundsMin[ k ] = r.boundsMax[ k ] = 1e15f;
        }
        grass.places.push_back( GrassPlace{
            .model = *model, .range = uint32_t( windRanges.size() - 1 ), .geomInfo = modelInstances.back().geomInfoOffset } );
    }
    std::map< std::string, ShGeometryInstance > looks;
    for( const auto& p : patches )
    {
        auto it = looks.find( p.texture );
        if( it == looks.end() )
        {
            const auto info     = part( p.texture );
            const auto textures = textureManager.GetTexturesForLayers( info );
            auto       look     = instancedModels[ grass.places.at( 0 ).model ].infos[ 0 ].at( 0 );
            look.texture_base     = textures[ 0 ].indices[ TEXTURE_ALBEDO_ALPHA_INDEX ];
            look.texture_base_ORM = textures[ 0 ].indices[ TEXTURE_OCCLUSION_ROUGHNESS_METALLIC_INDEX ];
            look.texture_base_N   = textures[ 0 ].indices[ TEXTURE_NORMAL_INDEX ];
            look.texture_base_E   = textures[ 0 ].indices[ TEXTURE_EMISSIVE_INDEX ];
            it                    = looks.emplace( p.texture, look ).first;
        }
        grass.look.push_back( it->second );
    }
    grass.patches = std::move( patches );
    grass.next    = 0;
    grass.at[ 0 ] = FLT_MAX;
    if( !grass.staging )
    {
        grass.staging = std::make_unique< AutoBuffer >( allocator );
        grass.staging->Create( VkDeviceSize( GRASS_PER_FRAME ) * GRASS_PLACE_BLADES * 3 * sizeof( ShVertex ),
                               VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                               "Grass near the camera" );
    }
    debug::Info( "Grass around the camera: {} blades in {} patches, room for {}",
                 blades, grass.patches.size(), grass.places.size() * GRASS_PLACE_BLADES );
}

void RTGL1::ASManager::PlanGrass( const float camera[ 3 ] )
{
    memcpy( grass.at, camera, sizeof( grass.at ) );
    std::vector< std::pair< float, int32_t > > order;
    order.reserve( grass.patches.size() );
    for( size_t i = 0; i < grass.patches.size(); i++ )
    {
        const auto& p  = grass.patches[ i ];
        float       d2 = 0;
        for( int k = 0; k < 3; k++ )
        {
            const float d = std::max( { p.lo[ k ] - camera[ k ], 0.0f, camera[ k ] - p.hi[ k ] } );
            d2 += d * d;
        }
        order.emplace_back( std::sqrt( d2 ), int32_t( i ) );
    }
    std::ranges::sort( order );

    // full up to a distance, thinner behind it: the largest one that fits
    auto partsOf = [ & ]( float d, int32_t i, float full ) {
        const float n = float( grass.patches[ i ].blades.size() ) / float( GRASS_PLACE_BLADES );
        const float f = d <= full ? 1.0f : ( full / d ) * ( full / d );
        return f >= 1.0f ? int32_t( std::ceil( n ) ) : int32_t( std::ceil( n ) * f + 0.5f );
    };
    float lo = 0, hi = 65536;
    for( int i = 0; i < 18; i++ )
    {
        const float mid = 0.5f * ( lo + hi );
        size_t      sum = 0;
        for( const auto& [ d, p ] : order )
        {
            sum += partsOf( d, p, mid );
        }
        ( sum <= grass.places.size() ? lo : hi ) = mid;
    }
    grass.wanted.clear();
    for( const auto& [ d, p ] : order )
    {
        const int32_t n = partsOf( d, p, lo );
        for( int32_t k = 0; k < n && grass.wanted.size() < grass.places.size(); k++ )
        {
            grass.wanted.emplace_back( p, k );
        }
    }
    grass.next = 0;
}

bool RTGL1::ASManager::StreamGrass( VkCommandBuffer cmd, uint32_t frameIndex, const float camera[ 3 ] )
{
    if( grass.places.empty() )
    {
        return false;
    }
    float moved2 = 0;
    for( int k = 0; k < 3; k++ )
    {
        moved2 += ( camera[ k ] - grass.at[ k ] ) * ( camera[ k ] - grass.at[ k ] );
    }
    if( !( moved2 < 128.0f * 128.0f ) )
    {
        PlanGrass( camera );
    }
    if( grass.next >= grass.wanted.size() )
    {
        return false;
    }

    // which places have something that is not wanted any more?
    // (a number for each part of each patch: this runs in every frame while somebody walks)
    static std::vector< uint32_t > firstOf;
    static std::vector< uint8_t >  state; // 1: wanted, 2: there
    static std::vector< uint32_t > unused;
    firstOf.resize( grass.patches.size() );
    uint32_t total = 0;
    for( size_t i = 0; i < grass.patches.size(); i++ )
    {
        firstOf[ i ] = total;
        total += uint32_t( grass.patches[ i ].blades.size() / GRASS_PLACE_BLADES ) + 1;
    }
    state.assign( total, 0 );
    unused.clear();
    auto stateOf = [ & ]( int32_t patch, int32_t part ) -> uint8_t& {
        return state[ firstOf[ patch ] + uint32_t( part ) ];
    };
    for( const auto& w : grass.wanted )
    {
        stateOf( w.first, w.second ) = 1;
    }
    for( uint32_t i = 0; i < grass.places.size(); i++ )
    {
        const auto& s = grass.places[ i ];
        if( s.patch >= 0 && stateOf( s.patch, s.part ) )
        {
            stateOf( s.patch, s.part ) = 2;
        }
        else
        {
            unused.push_back( i );
        }
    }

    auto*                       staging = static_cast< ShVertex* >( grass.staging->GetMapped( frameIndex ) );
    std::vector< VkBufferCopy > copies;
    for( ; grass.next < grass.wanted.size() && copies.size() < GRASS_PER_FRAME && !unused.empty(); grass.next++ )
    {
        const auto w = grass.wanted[ grass.next ];
        if( stateOf( w.first, w.second ) == 2 )
        {
            continue;
        }
        GrassPlace& s = grass.places[ unused.back() ];
        unused.pop_back();
        const GrassPatch& p     = grass.patches[ w.first ];
        const size_t      first = size_t( w.second ) * GRASS_PLACE_BLADES;
        const auto        n     = uint32_t( std::min< size_t >( GRASS_PLACE_BLADES, p.blades.size() - first ) );

        const size_t base = copies.size() * GRASS_PLACE_BLADES * 3;
        for( uint32_t b = 0; b < n; b++ )
        {
            const GrassBlade& g = p.blades[ first + b ];
            ShVertex          v[ 3 ] = {};
            float             side[ 3 ], length = 0;
            for( int k = 0; k < 3; k++ )
            {
                v[ 0 ].position[ k ] = g.left[ k ];
                v[ 1 ].position[ k ] = g.right[ k ];
                v[ 2 ].position[ k ] = g.tip[ k ];
                // for the wind: where the tip rests, and where it was
                v[ 0 ].tangent[ k ] = v[ 2 ].tangent[ k ] = g.tip[ k ];
                side[ k ] = g.right[ k ] - g.left[ k ];
                length += side[ k ] * side[ k ];
            }
            for( int k = 0; k < 3; k++ )
            {
                v[ 1 ].tangent[ k ] = side[ k ] / std::sqrt( std::max( length, 1e-6f ) );
                v[ k ].normal[ 2 ]  = 1.0f; // lit like the ground
                v[ k ].tangent[ 3 ] = 1.0f;
            }
            v[ 0 ].texCoord[ 0 ] = g.u - g.du;
            v[ 1 ].texCoord[ 0 ] = g.u + g.du;
            v[ 2 ].texCoord[ 0 ] = g.u;
            v[ 0 ].texCoord[ 1 ] = v[ 1 ].texCoord[ 1 ] = g.v;
            v[ 2 ].texCoord[ 1 ] = g.v - g.dv;
            v[ 0 ].color = v[ 1 ].color = g.root;
            v[ 2 ].color                = g.top;
            memcpy( &staging[ base + size_t( b ) * 3 ], v, sizeof( v ) );
        }

        WindRange&      r = windRanges[ s.range ];
        InstancedModel& m = instancedModels[ s.model ];
        copies.push_back( VkBufferCopy{ .srcOffset = base * sizeof( ShVertex ),
                                        .dstOffset = VkDeviceSize( r.vertexBase ) * sizeof( ShVertex ),
                                        .size      = VkDeviceSize( n ) * 3 * sizeof( ShVertex ) } );
        r.vertexCount = n * 3;
        memcpy( r.boundsMin, p.lo, sizeof( p.lo ) );
        memcpy( r.boundsMax, p.hi, sizeof( p.hi ) );
        m.ranges[ 0 ][ 0 ].primitiveCount = n;

        ShGeometryInstance& info = m.infos[ 0 ][ 0 ];
        const auto&         look = grass.look[ w.first ];
        info.texture_base        = look.texture_base;
        info.texture_base_ORM    = look.texture_base_ORM;
        info.texture_base_N      = look.texture_base_N;
        info.texture_base_E      = look.texture_base_E;
        geomInfoMgr->RewriteInstancedGeomInfos( s.geomInfo, m.infos[ 0 ] );
        instancedGeomDirty = true;

        s.patch = w.first;
        s.part  = w.second;
        s.fresh = true;
    }
    if( copies.empty() )
    {
        return false;
    }

    // earlier frames may still draw what was there
    auto barrier = [ cmd ]( VkPipelineStageFlags from, VkAccessFlags wrote, VkPipelineStageFlags to, VkAccessFlags reads ) {
        const VkMemoryBarrier b = {
            .sType         = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
            .srcAccessMask = wrote,
            .dstAccessMask = reads,
        };
        vkCmdPipelineBarrier( cmd, from, to, 0, 1, &b, 0, nullptr, 0, nullptr );
    };
    barrier( VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_ACCESS_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT );
    vkCmdCopyBuffer( cmd, grass.staging->GetStaging( frameIndex ), collectorStatic->GetVertexBuffer(), uint32_t( copies.size() ), copies.data() );
    barrier( VK_PIPELINE_STAGE_TRANSFER_BIT,
             VK_ACCESS_TRANSFER_WRITE_BIT,
             VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
             VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT );
    return true;
}

void RTGL1::ASManager::RefitWindBLAS( VkCommandBuffer cmd, bool animated )
{
    if( windRanges.empty() )
    {
        return;
    }
    assert( asBuilder->IsEmpty() );

    std::vector< bool > refit( instancedModels.size(), false );
    for( const WindRange& r : windRanges )
    {
        if( animated && r.active && r.model < refit.size() )
        {
            refit[ r.model ] = true;
        }
    }
    // new grass is built, not only moved
    std::vector< bool > build( instancedModels.size(), false );
    for( GrassPlace& s : grass.places )
    {
        if( std::exchange( s.fresh, false ) )
        {
            refit[ s.model ] = build[ s.model ] = true;
        }
    }

    bool any = false;
    for( size_t mi = 0; mi < instancedModels.size(); mi++ )
    {
        auto& m = instancedModels[ mi ];
        if( !m.wind || !refit[ mi ] )
        {
            continue;
        }
        for( int kind = 0; kind < INSTANCED_KINDS; kind++ )
        {
            if( m.geoms[ kind ].empty() || !m.blas[ kind ] || m.blas[ kind ]->GetAS() == VK_NULL_HANDLE )
            {
                continue;
            }
            if( !m.sizes[ kind ] || build[ mi ] )
            {
                m.sizes[ kind ] = asBuilder->GetBottomBuildSizes(
                    m.geoms[ kind ].size(), m.geoms[ kind ].data(), m.primCounts[ kind ].data(), true, m.wind );
            }
            asBuilder->AddBLAS( m.blas[ kind ]->GetAS(),
                                m.geoms[ kind ].size(),
                                m.geoms[ kind ].data(),
                                m.ranges[ kind ].data(),
                                *m.sizes[ kind ],
                                true,
                                !build[ mi ],
                                true );
            any = true;
        }
    }
    if( !any )
    {
        return;
    }
    asBuilder->BuildBottomLevel( cmd );

    VkMemoryBarrier br = {
        .sType         = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR,
        .dstAccessMask = VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR | VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR,
    };
    vkCmdPipelineBarrier( cmd,
                          VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR,
                          VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR | VK_PIPELINE_STAGE_RAY_TRACING_SHADER_BIT_KHR |
                              VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                          0,
                          1,
                          &br,
                          0,
                          nullptr,
                          0,
                          nullptr );
}

bool RTGL1::ASManager::SelectWindRanges( const float camera[ 3 ], float radius )
{
    bool any = false;
    for( WindRange& r : windRanges )
    {
        float d2 = 0;
        for( int k = 0; k < 3; k++ )
        {
            const float d = std::max( { r.boundsMin[ k ] - camera[ k ], 0.0f, camera[ k ] - r.boundsMax[ k ] } );
            d2 += d * d;
        }
        r.active = d2 <= radius * radius;
        any |= r.active;
    }
    return any;
}

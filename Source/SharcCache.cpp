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

#include "SharcCache.h"

#include "CmdLabel.h"
#include "Generated/ShaderCommonC.h"

#include "ShaderManager.h"
#include "Utils.h"

namespace
{
// 40 bytes per entry: 2^20 entries = 40 MiB; Half-Life maps occupy a small fraction of it
constexpr uint32_t SHARC_CAPACITY = 1u << 20;

// voxel size is roughly (distance to camera) / scale
constexpr float SHARC_SCENE_SCALE = 50.0f;
// u32 fixed point for atomic accumulation; RTGL1 radiance is in [0, ~1e3]
constexpr float SHARC_RADIANCE_SCALE = 1e5f;

constexpr uint32_t SHARC_ACCUMULATION_FRAME_NUM = 32;
constexpr uint32_t SHARC_STALE_FRAME_NUM_MAX    = 64;

constexpr VkDeviceSize SHARC_HASH_ENTRY_SIZE   = 8;
constexpr VkDeviceSize SHARC_ACCUMULATION_SIZE = 16;
constexpr VkDeviceSize SHARC_RESOLVED_SIZE     = 16;

void FullBarrier( VkCommandBuffer       cmd,
                  VkPipelineStageFlags2 src,
                  VkAccessFlags2        srcAccess,
                  VkPipelineStageFlags2 dst,
                  VkAccessFlags2        dstAccess )
{
    VkMemoryBarrier2 b = {
        .sType         = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2,
        .srcStageMask  = src,
        .srcAccessMask = srcAccess,
        .dstStageMask  = dst,
        .dstAccessMask = dstAccess,
    };
    VkDependencyInfo dep = {
        .sType              = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
        .memoryBarrierCount = 1,
        .pMemoryBarriers    = &b,
    };
    RTGL1::svkCmdPipelineBarrier2KHR( cmd, &dep );
}

constexpr VkPipelineStageFlags2 SHADERS =
    VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR;
constexpr VkAccessFlags2 SHADER_RW = VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT;
}

RTGL1::SharcCache::SharcCache( VkDevice                           _device,
                               std::shared_ptr< MemoryAllocator > allocator,
                               const ShaderManager&               shaderManager,
                               const GlobalUniform&               uniform,
                               bool                               deviceSupportsInt64Atomics )
    : device( _device )
    , available( false )
    , needsClear( true )
    , pipelineLayout( VK_NULL_HANDLE )
    , resolvePipeline( VK_NULL_HANDLE )
{
#ifdef RG_USE_NVIDIA_SHARC
    if( !deviceSupportsInt64Atomics )
    {
        debug::Warning( "SHaRC: disabled, device doesn't support 64-bit buffer atomics" );
        return;
    }

    constexpr VkBufferUsageFlags usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                                         VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT |
                                         VK_BUFFER_USAGE_TRANSFER_DST_BIT;

    hashEntries.Init( *allocator,
                      SHARC_CAPACITY * SHARC_HASH_ENTRY_SIZE,
                      usage,
                      VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                      "SHaRC hash entries" );
    accumulation.Init( *allocator,
                       SHARC_CAPACITY * SHARC_ACCUMULATION_SIZE,
                       usage,
                       VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                       "SHaRC accumulation" );
    resolved.Init( *allocator,
                   SHARC_CAPACITY * SHARC_RESOLVED_SIZE,
                   usage,
                   VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                   "SHaRC resolved" );

    VkDescriptorSetLayout      setLayouts[] = { uniform.GetDescSetLayout() };
    VkPipelineLayoutCreateInfo layoutInfo   = {
          .sType          = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
          .setLayoutCount = uint32_t( std::size( setLayouts ) ),
          .pSetLayouts    = setLayouts,
    };
    VkResult r = vkCreatePipelineLayout( device, &layoutInfo, nullptr, &pipelineLayout );
    VK_CHECKERROR( r );
    SET_DEBUG_NAME( device, pipelineLayout, VK_OBJECT_TYPE_PIPELINE_LAYOUT, "SHaRC pipeline layout" );

    CreatePipeline( &shaderManager );

    available = true;
    debug::Info( "SHaRC: radiance cache with {} entries ({} MiB)",
                 SHARC_CAPACITY,
                 SHARC_CAPACITY *
                     ( SHARC_HASH_ENTRY_SIZE + SHARC_ACCUMULATION_SIZE + SHARC_RESOLVED_SIZE ) /
                     ( 1024 * 1024 ) );
#endif
}

RTGL1::SharcCache::~SharcCache()
{
    DestroyPipeline();
    if( pipelineLayout != VK_NULL_HANDLE )
    {
        vkDestroyPipelineLayout( device, pipelineLayout, nullptr );
    }
}

bool RTGL1::SharcCache::IsAvailable() const
{
    return available;
}

void RTGL1::SharcCache::FillUniform( ShGlobalUniform& gu, bool enable ) const
{
    gu.sharcEnabled = available && enable ? 1 : 0;
    if( !gu.sharcEnabled )
    {
        return;
    }

    auto split = []( VkDeviceAddress a, uint32_t& lo, uint32_t& hi ) {
        lo = uint32_t( a & 0xFFFFFFFFull );
        hi = uint32_t( a >> 32 );
    };

    gu.sharcCapacity             = SHARC_CAPACITY;
    gu.sharcSceneScale           = SHARC_SCENE_SCALE;
    gu.sharcRadianceScale        = SHARC_RADIANCE_SCALE;
    gu.sharcAccumulationFrameNum = SHARC_ACCUMULATION_FRAME_NUM;
    gu.sharcStaleFrameNumMax     = SHARC_STALE_FRAME_NUM_MAX;
    split( hashEntries.GetAddress(), gu.sharcHashEntriesAddrLo, gu.sharcHashEntriesAddrHi );
    split( accumulation.GetAddress(), gu.sharcAccumulationAddrLo, gu.sharcAccumulationAddrHi );
    split( resolved.GetAddress(), gu.sharcResolvedAddrLo, gu.sharcResolvedAddrHi );
}

void RTGL1::SharcCache::RequestReset()
{
    needsClear = true;
}

void RTGL1::SharcCache::PrepareForUpdate( VkCommandBuffer cmd )
{
    if( !available )
    {
        return;
    }

    if( needsClear )
    {
        CmdLabel label( cmd, "SHaRC clear" );

        // previous frame's queries / resolve must be done
        FullBarrier( cmd, SHADERS, SHADER_RW, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT );

        for( const Buffer* b : { &hashEntries, &accumulation, &resolved } )
        {
            vkCmdFillBuffer( cmd, b->GetBuffer(), 0, VK_WHOLE_SIZE, 0 );
        }

        FullBarrier( cmd, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, SHADERS, SHADER_RW );
        needsClear = false;
    }
    else
    {
        // previous frame's queries (read) vs this frame's inserts (write)
        FullBarrier( cmd, SHADERS, SHADER_RW, SHADERS, SHADER_RW );
    }
}

void RTGL1::SharcCache::Resolve( VkCommandBuffer cmd, uint32_t frameIndex, const GlobalUniform& uniform )
{
    if( !available )
    {
        return;
    }

    CmdLabel label( cmd, "SHaRC resolve" );

    FullBarrier( cmd, SHADERS, SHADER_RW, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, SHADER_RW );

    VkDescriptorSet sets[] = { uniform.GetDescSet( frameIndex ) };
    vkCmdBindDescriptorSets( cmd,
                             VK_PIPELINE_BIND_POINT_COMPUTE,
                             pipelineLayout,
                             0,
                             uint32_t( std::size( sets ) ),
                             sets,
                             0,
                             nullptr );
    vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_COMPUTE, resolvePipeline );
    vkCmdDispatch(
        cmd, Utils::GetWorkGroupCount( SHARC_CAPACITY, COMPUTE_SHARC_RESOLVE_GROUP_SIZE_X ), 1, 1 );

    FullBarrier( cmd, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, SHADER_RW, SHADERS, SHADER_RW );
}

void RTGL1::SharcCache::OnShaderReload( const ShaderManager* shaderManager )
{
    if( !available )
    {
        return;
    }
    DestroyPipeline();
    CreatePipeline( shaderManager );
}

void RTGL1::SharcCache::CreatePipeline( const ShaderManager* shaderManager )
{
    VkComputePipelineCreateInfo info = {
        .sType  = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
        .stage  = shaderManager->GetStageInfo( "CSharcResolve" ),
        .layout = pipelineLayout,
    };
    VkResult r = vkCreateComputePipelines( device, VK_NULL_HANDLE, 1, &info, nullptr, &resolvePipeline );
    VK_CHECKERROR( r );
    SET_DEBUG_NAME( device, resolvePipeline, VK_OBJECT_TYPE_PIPELINE, "SHaRC resolve" );
}

void RTGL1::SharcCache::DestroyPipeline()
{
    if( resolvePipeline != VK_NULL_HANDLE )
    {
        vkDestroyPipeline( device, resolvePipeline, nullptr );
        resolvePipeline = VK_NULL_HANDLE;
    }
}

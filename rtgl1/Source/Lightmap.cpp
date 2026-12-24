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

#include "Lightmap.h"

#include "Generated/ShaderCommonC.h"
#include "Utils.h"

#include <cstring>
#include <fstream>

namespace
{
// must be in sync with the declarations in shaders
constexpr VkFormat ATLAS_FORMAT = VK_FORMAT_R16G16B16A16_SFLOAT;
constexpr VkFormat ACCUM_FORMAT = VK_FORMAT_R32G32B32A32_SFLOAT;
constexpr size_t   ATLAS_TEXEL_SIZE = 4 * sizeof( uint16_t );

constexpr uint32_t FILE_MAGIC   = 0x4D4C4854; // "THLM"
// 2: + light probes after the atlas
constexpr uint32_t FILE_VERSION = 2;
constexpr size_t   PROBE_FACE_SIZE = 4 * sizeof( float );

struct FileHeader
{
    uint32_t magic;
    uint32_t version;
    uint32_t width;
    uint32_t height;
    uint64_t hash;
    uint32_t samples;
    uint32_t probeCount;
};
}

RTGL1::Lightmap::Lightmap( VkDevice              _device,
                           CommandBufferManager& _cmdManager,
                           MemoryAllocator&      _allocator,
                           const ShaderManager&  _shaderManager )
    : device( _device ), cmdManager( &_cmdManager ), allocator( &_allocator )
{
    VkResult r;

    {
        VkSamplerCreateInfo info = {
            .sType        = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
            .magFilter    = VK_FILTER_LINEAR,
            .minFilter    = VK_FILTER_LINEAR,
            .mipmapMode   = VK_SAMPLER_MIPMAP_MODE_NEAREST,
            .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
            .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
            .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
            .maxLod       = 0.0f,
        };
        r = vkCreateSampler( device, &info, nullptr, &sampler );
        VK_CHECKERROR( r );
        SET_DEBUG_NAME( device, sampler, VK_OBJECT_TYPE_SAMPLER, "Lightmap sampler" );
    }

    {
        const VkShaderStageFlags stages = VK_SHADER_STAGE_RAYGEN_BIT_KHR | VK_SHADER_STAGE_COMPUTE_BIT;

        VkDescriptorSetLayoutBinding bindings[] = {
            {
                .binding         = BINDING_LIGHTMAP_ATLAS,
                .descriptorType  = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                .descriptorCount = 1,
                .stageFlags      = stages,
            },
            {
                .binding         = BINDING_LIGHTMAP_ATLAS_STORAGE,
                .descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,
                .descriptorCount = 1,
                .stageFlags      = stages,
            },
            {
                .binding         = BINDING_LIGHTMAP_ACCUM,
                .descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,
                .descriptorCount = 1,
                .stageFlags      = stages,
            },
            {
                .binding         = BINDING_LIGHTMAP_TEXELS,
                .descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                .descriptorCount = 1,
                .stageFlags      = stages,
            },
            {
                .binding         = BINDING_LIGHTMAP_PROBES,
                .descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                .descriptorCount = 1,
                .stageFlags      = stages,
            },
            {
                .binding         = BINDING_LIGHTMAP_PROBES_ACCUM,
                .descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                .descriptorCount = 1,
                .stageFlags      = stages,
            },
            {
                .binding         = BINDING_LIGHTMAP_GROUND,
                .descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                .descriptorCount = 1,
                .stageFlags      = stages,
            },
        };

        VkDescriptorSetLayoutCreateInfo layoutInfo = {
            .sType        = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
            .bindingCount = uint32_t( std::size( bindings ) ),
            .pBindings    = bindings,
        };
        r = vkCreateDescriptorSetLayout( device, &layoutInfo, nullptr, &descLayout );
        VK_CHECKERROR( r );
        SET_DEBUG_NAME( device, descLayout, VK_OBJECT_TYPE_DESCRIPTOR_SET_LAYOUT, "Lightmap Desc set layout" );

        VkDescriptorPoolSize poolSizes[] = {
            { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1 },
            { VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 2 },
            { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 4 },
        };
        VkDescriptorPoolCreateInfo poolInfo = {
            .sType         = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
            .maxSets       = 1,
            .poolSizeCount = uint32_t( std::size( poolSizes ) ),
            .pPoolSizes    = poolSizes,
        };
        r = vkCreateDescriptorPool( device, &poolInfo, nullptr, &descPool );
        VK_CHECKERROR( r );
        SET_DEBUG_NAME( device, descPool, VK_OBJECT_TYPE_DESCRIPTOR_POOL, "Lightmap Desc pool" );

        VkDescriptorSetAllocateInfo allocInfo = {
            .sType              = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
            .descriptorPool     = descPool,
            .descriptorSetCount = 1,
            .pSetLayouts        = &descLayout,
        };
        r = vkAllocateDescriptorSets( device, &allocInfo, &descSet );
        VK_CHECKERROR( r );
        SET_DEBUG_NAME( device, descSet, VK_OBJECT_TYPE_DESCRIPTOR_SET, "Lightmap Desc set" );
    }

    {
        VkPushConstantRange push = {
            .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT,
            .offset     = 0,
            .size       = sizeof( uint32_t ) * 4 + sizeof( float ),
        };
        VkPipelineLayoutCreateInfo info = {
            .sType                  = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
            .setLayoutCount         = 1,
            .pSetLayouts            = &descLayout,
            .pushConstantRangeCount = 1,
            .pPushConstantRanges    = &push,
        };
        r = vkCreatePipelineLayout( device, &info, nullptr, &denoiseLayout );
        VK_CHECKERROR( r );
        SET_DEBUG_NAME( device, denoiseLayout, VK_OBJECT_TYPE_PIPELINE_LAYOUT, "Lightmap denoise layout" );
    }
    CreatePipeline( &_shaderManager );

    // placeholders, so the set is always valid
    groundBuffer.Init( *allocator,
                       16,
                       VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                       VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                       "Ground grid" );
    CreateResources( 1, 1, nullptr, nullptr );
}

RTGL1::Lightmap::~Lightmap()
{
    DestroyPipeline();
    vkDestroyPipelineLayout( device, denoiseLayout, nullptr );
    DestroyResources();
    groundBuffer.Destroy();
    vkDestroyDescriptorPool( device, descPool, nullptr );
    vkDestroyDescriptorSetLayout( device, descLayout, nullptr );
    vkDestroySampler( device, sampler, nullptr );
}

void RTGL1::Lightmap::OnShaderReload( const ShaderManager* shaderManager )
{
    DestroyPipeline();
    CreatePipeline( shaderManager );
}

void RTGL1::Lightmap::CreatePipeline( const ShaderManager* shaderManager )
{
    VkComputePipelineCreateInfo info = {
        .sType  = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
        .stage  = shaderManager->GetStageInfo( "CLightmapDenoise" ),
        .layout = denoiseLayout,
    };
    VkResult r = vkCreateComputePipelines( device, VK_NULL_HANDLE, 1, &info, nullptr, &denoisePipeline );
    VK_CHECKERROR( r );
    SET_DEBUG_NAME( device, denoisePipeline, VK_OBJECT_TYPE_PIPELINE, "Lightmap denoise" );
}

void RTGL1::Lightmap::DestroyPipeline()
{
    if( denoisePipeline )
    {
        vkDestroyPipeline( device, denoisePipeline, nullptr );
        denoisePipeline = VK_NULL_HANDLE;
    }
}

void RTGL1::Lightmap::Denoise( VkCommandBuffer cmd ) const
{
    vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_COMPUTE, denoisePipeline );
    vkCmdBindDescriptorSets(
        cmd, VK_PIPELINE_BIND_POINT_COMPUTE, denoiseLayout, 0, 1, &descSet, 0, nullptr );

    // even count: the result ends in the atlas
    const uint32_t steps[] = { 1, 2, 4, 8 };
    for( uint32_t i = 0; i < std::size( steps ); i++ )
    {
        struct
        {
            uint32_t w, h, step, toAccum;
            float    texelSize;
        } push = { width, height, steps[ i ], ( i % 2 == 0 ) ? 1u : 0u, texelSize };

        vkCmdPushConstants(
            cmd, denoiseLayout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof( push ), &push );
        vkCmdDispatch( cmd, ( width + 15 ) / 16, ( height + 15 ) / 16, 1 );

        VkMemoryBarrier mb = {
            .sType         = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
            .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT,
            .dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT |
                             VK_ACCESS_TRANSFER_READ_BIT,
        };
        vkCmdPipelineBarrier( cmd,
                              VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                              VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
                              0,
                              1,
                              &mb,
                              0,
                              nullptr,
                              0,
                              nullptr );
    }
}

void RTGL1::Lightmap::CreateImage( Image& dst, VkFormat format, uint32_t w, uint32_t h, const char* name )
{
    VkImageCreateInfo info = {
        .sType         = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .imageType     = VK_IMAGE_TYPE_2D,
        .format        = format,
        .extent        = { w, h, 1 },
        .mipLevels     = 1,
        .arrayLayers   = 1,
        .samples       = VK_SAMPLE_COUNT_1_BIT,
        .tiling        = VK_IMAGE_TILING_OPTIMAL,
        .usage         = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                 VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
    };
    VkResult r = vkCreateImage( device, &info, nullptr, &dst.image );
    VK_CHECKERROR( r );
    SET_DEBUG_NAME( device, dst.image, VK_OBJECT_TYPE_IMAGE, name );

    VkMemoryRequirements memReqs;
    vkGetImageMemoryRequirements( device, dst.image, &memReqs );
    dst.memory = allocator->AllocDedicated(
        memReqs, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, MemoryAllocator::AllocType::DEFAULT, name );
    r = vkBindImageMemory( device, dst.image, dst.memory, 0 );
    VK_CHECKERROR( r );

    VkImageViewCreateInfo viewInfo = {
        .sType            = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        .image            = dst.image,
        .viewType         = VK_IMAGE_VIEW_TYPE_2D,
        .format           = format,
        .subresourceRange = { .aspectMask     = VK_IMAGE_ASPECT_COLOR_BIT,
                              .baseMipLevel   = 0,
                              .levelCount     = 1,
                              .baseArrayLayer = 0,
                              .layerCount     = 1 },
    };
    r = vkCreateImageView( device, &viewInfo, nullptr, &dst.view );
    VK_CHECKERROR( r );
    SET_DEBUG_NAME( device, dst.view, VK_OBJECT_TYPE_IMAGE_VIEW, name );
}

void RTGL1::Lightmap::CreateResources( uint32_t                            w,
                                       uint32_t                            h,
                                       const std::vector< LightmapTexel >* texels,
                                       const LightmapLayout*               probeLayout )
{
    width  = std::max( w, 1u );
    height = std::max( h, 1u );

    probeCount     = probeLayout ? probeLayout->ProbeCount() : 0;
    probeLaunchRow = height;
    probeSpacing   = probeLayout ? probeLayout->probeSpacing : 1.0f;
    for( int a = 0; a < 3; a++ )
    {
        probeDims[ a ]   = probeLayout ? probeLayout->probeDims[ a ] : 0;
        probeOrigin[ a ] = probeLayout ? probeLayout->probeOrigin[ a ] : 0.0f;
    }
    const VkDeviceSize probeBytes = std::max< VkDeviceSize >( VkDeviceSize( probeCount ) * 6 * PROBE_FACE_SIZE, 16 );
    probeBuffer.Init( *allocator,
                      probeBytes,
                      VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT |
                          VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                      VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                      "Lightmap probes" );
    probeAccumBuffer.Init( *allocator,
                           probeBytes,
                           VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                           VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                           "Lightmap probes accumulation" );

    CreateImage( atlas, ATLAS_FORMAT, width, height, "Lightmap atlas" );
    CreateImage( accum, ACCUM_FORMAT, width, height, "Lightmap accumulation" );

    const VkDeviceSize texelBytes = VkDeviceSize( width ) * height * sizeof( LightmapTexel );
    texelBuffer.Init( *allocator,
                      texelBytes,
                      VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                      VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                      "Lightmap texels" );

    Buffer staging;
    if( texels && !texels->empty() )
    {
        staging.Init( *allocator,
                      texelBytes,
                      VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                      "Lightmap texels staging" );
        memcpy( staging.Map(), texels->data(), texels->size() * sizeof( LightmapTexel ) );
        staging.Unmap();
    }

    VkCommandBuffer cmd = cmdManager->StartGraphicsCmd();
    {
        const VkImageSubresourceRange range = {
            .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT, .levelCount = 1, .layerCount = 1
        };
        for( VkImage img : { atlas.image, accum.image } )
        {
            Utils::BarrierImage( cmd,
                                 img,
                                 0,
                                 VK_ACCESS_TRANSFER_WRITE_BIT,
                                 VK_IMAGE_LAYOUT_UNDEFINED,
                                 VK_IMAGE_LAYOUT_GENERAL,
                                 range );
            const VkClearColorValue black = {};
            vkCmdClearColorImage( cmd, img, VK_IMAGE_LAYOUT_GENERAL, &black, 1, &range );
            Utils::BarrierImage( cmd,
                                 img,
                                 VK_ACCESS_TRANSFER_WRITE_BIT,
                                 VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT,
                                 VK_IMAGE_LAYOUT_GENERAL,
                                 VK_IMAGE_LAYOUT_GENERAL,
                                 range );
        }

        if( staging.IsInitted() )
        {
            VkBufferCopy copy = { .size = texelBytes };
            vkCmdCopyBuffer( cmd, staging.GetBuffer(), texelBuffer.GetBuffer(), 1, &copy );
        }
        else
        {
            vkCmdFillBuffer( cmd, texelBuffer.GetBuffer(), 0, VK_WHOLE_SIZE, 0 );
        }
        vkCmdFillBuffer( cmd, probeBuffer.GetBuffer(), 0, VK_WHOLE_SIZE, 0 );
        vkCmdFillBuffer( cmd, probeAccumBuffer.GetBuffer(), 0, VK_WHOLE_SIZE, 0 );

        VkMemoryBarrier mb = {
            .sType         = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
            .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
            .dstAccessMask = VK_ACCESS_SHADER_READ_BIT,
        };
        vkCmdPipelineBarrier( cmd,
                              VK_PIPELINE_STAGE_TRANSFER_BIT,
                              VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                              0,
                              1,
                              &mb,
                              0,
                              nullptr,
                              0,
                              nullptr );
    }
    cmdManager->Submit( cmd );
    cmdManager->WaitGraphicsIdle();

    staging.Destroy();

    UpdateDescriptors();
}

void RTGL1::Lightmap::DestroyResources()
{
    for( Image* img : { &atlas, &accum } )
    {
        if( img->view )
        {
            vkDestroyImageView( device, img->view, nullptr );
        }
        if( img->image )
        {
            vkDestroyImage( device, img->image, nullptr );
        }
        if( img->memory )
        {
            MemoryAllocator::FreeDedicated( device, img->memory );
        }
        *img = {};
    }
    texelBuffer.Destroy();
    probeBuffer.Destroy();
    probeAccumBuffer.Destroy();
}

void RTGL1::Lightmap::UpdateDescriptors()
{
    VkDescriptorImageInfo imgs[] = {
        { .sampler = sampler, .imageView = atlas.view, .imageLayout = VK_IMAGE_LAYOUT_GENERAL },
        { .sampler = VK_NULL_HANDLE, .imageView = atlas.view, .imageLayout = VK_IMAGE_LAYOUT_GENERAL },
        { .sampler = VK_NULL_HANDLE, .imageView = accum.view, .imageLayout = VK_IMAGE_LAYOUT_GENERAL },
    };
    VkDescriptorBufferInfo buf = {
        .buffer = texelBuffer.GetBuffer(),
        .offset = 0,
        .range  = VK_WHOLE_SIZE,
    };
    VkDescriptorBufferInfo probeBufs[] = {
        { .buffer = probeBuffer.GetBuffer(), .offset = 0, .range = VK_WHOLE_SIZE },
        { .buffer = probeAccumBuffer.GetBuffer(), .offset = 0, .range = VK_WHOLE_SIZE },
        { .buffer = groundBuffer.GetBuffer(), .offset = 0, .range = VK_WHOLE_SIZE },
    };

    VkWriteDescriptorSet wrts[] = {
        {
            .sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstSet          = descSet,
            .dstBinding      = BINDING_LIGHTMAP_ATLAS,
            .descriptorCount = 1,
            .descriptorType  = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
            .pImageInfo      = &imgs[ 0 ],
        },
        {
            .sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstSet          = descSet,
            .dstBinding      = BINDING_LIGHTMAP_ATLAS_STORAGE,
            .descriptorCount = 1,
            .descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,
            .pImageInfo      = &imgs[ 1 ],
        },
        {
            .sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstSet          = descSet,
            .dstBinding      = BINDING_LIGHTMAP_ACCUM,
            .descriptorCount = 1,
            .descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,
            .pImageInfo      = &imgs[ 2 ],
        },
        {
            .sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstSet          = descSet,
            .dstBinding      = BINDING_LIGHTMAP_TEXELS,
            .descriptorCount = 1,
            .descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
            .pBufferInfo     = &buf,
        },
        {
            .sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstSet          = descSet,
            .dstBinding      = BINDING_LIGHTMAP_PROBES,
            .descriptorCount = 1,
            .descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
            .pBufferInfo     = &probeBufs[ 0 ],
        },
        {
            .sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstSet          = descSet,
            .dstBinding      = BINDING_LIGHTMAP_PROBES_ACCUM,
            .descriptorCount = 1,
            .descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
            .pBufferInfo     = &probeBufs[ 1 ],
        },
        {
            .sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstSet          = descSet,
            .dstBinding      = BINDING_LIGHTMAP_GROUND,
            .descriptorCount = 1,
            .descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
            .pBufferInfo     = &probeBufs[ 2 ],
        },
    };
    vkUpdateDescriptorSets( device, uint32_t( std::size( wrts ) ), wrts, 0, nullptr );
}

bool RTGL1::Lightmap::PrepareForFrame( const std::shared_ptr< LightmapLayout >& layout,
                                       uint64_t                                 layoutGeneration,
                                       bool                                     bake,
                                       uint32_t                                 bakeTargetSamples,
                                       bool                                     used )
{
    if( generation != layoutGeneration )
    {
        generation = layoutGeneration;

        // a new map: the GPU must not use the old resources anymore
        cmdManager->WaitDeviceIdle();
        DestroyResources();

        available = false;
        baking     = false;
        autoBakeIn = 0;
        autoBaking = false;
        // a bake request that is still on applies to the new scene too
        bakeWasRequested = false;
        if( layout && layout->width > 0 && layout->height > 0 )
        {
            CreateResources( layout->width, layout->height, &layout->texels, layout.get() );
            layoutHash = layout->hash;
            filePath   = layout->filePath;
            texelSize  = layout->texelsPerUnit > 0.0f ? 1.0f / layout->texelsPerUnit : 1.0f;
            available  = TryLoad( *layout );
            autoBakeIn = layout->bakeIfMissing && !available ? 60 : 0;
        }
        else
        {
            CreateResources( 1, 1, nullptr, nullptr );
            layoutHash = 0;
            filePath.clear();
        }
    }

    const bool hasLayout = layoutHash != 0;

    if( autoBakeIn > 0 && used && --autoBakeIn == 0 )
    {
        autoBaking = true;
    }
    bake = bake || autoBaking;

    // rising edge restarts the bake
    if( bake && !bakeWasRequested && hasLayout )
    {
        baking      = true;
        bakeSamples = 0;
        bakeZone    = 0;
        bakeTarget  = std::max( bakeTargetSamples, 1u );
        debug::Info( "Lightmap bake started: {}x{}, {} samples", width, height, bakeTarget );
    }
    if( !bake && baking )
    {
        debug::Info( "Lightmap bake stopped at {} samples (not saved)", bakeSamples );
        baking = false;
    }
    bakeWasRequested = bake;

    return baking;
}

void RTGL1::Lightmap::FillUniform( ShGlobalUniform& gu ) const
{
    gu.lightmapWidth      = width;
    gu.lightmapHeight     = height;
    gu.lightmapBakeSample = bakeSamples;
    // while baking, show the progress
    gu.lightmapAvailable = ( available || baking ) ? 1 : 0;

    gu.lightmapProbeCount     = ( available || baking ) ? probeCount : 0;
    gu.lightmapProbeDimX      = probeDims[ 0 ];
    gu.lightmapProbeDimY      = probeDims[ 1 ];
    gu.lightmapProbeDimZ      = probeDims[ 2 ];
    gu.lightmapProbeSpacing   = probeSpacing;
    gu.lightmapProbeLaunchRow = probeLaunchRow;
    gu.lightmapProbeOriginX   = probeOrigin[ 0 ];
    gu.lightmapProbeOriginY   = probeOrigin[ 1 ];
    gu.lightmapProbeOriginZ   = probeOrigin[ 2 ];

    gu.groundGridOriginX = groundOrigin[ 0 ];
    gu.groundGridOriginY = groundOrigin[ 1 ];
    gu.groundGridCell    = groundCell;
    gu.groundGridW       = groundBlendWidth > 0 ? groundW : 0;
    gu.groundGridH       = groundH;
    gu.groundBlendWidth  = groundBlendWidth;
    gu.groundDitherCell  = groundDitherCell;
}

void RTGL1::Lightmap::SetGroundGrid( const GroundGrid& grid, float blendWidth )
{
    vkDeviceWaitIdle( device );
    groundBuffer.Destroy();
    groundW          = grid.cells.empty() ? 0 : grid.w;
    groundH          = grid.cells.empty() ? 0 : grid.h;
    groundOrigin[ 0 ] = grid.originX;
    groundOrigin[ 1 ] = grid.originY;
    groundCell        = grid.cell;
    groundBlendWidth  = blendWidth;

    const VkDeviceSize bytes = std::max< VkDeviceSize >( grid.cells.size() * sizeof( uint32_t ), 16 );
    groundBuffer.Init( *allocator,
                       bytes,
                       VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                       VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                       "Ground grid" );
    if( !grid.cells.empty() )
    {
        Buffer staging;
        staging.Init( *allocator,
                      bytes,
                      VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                      "Ground grid staging" );
        memcpy( staging.Map(), grid.cells.data(), grid.cells.size() * sizeof( uint32_t ) );
        staging.Unmap();
        VkCommandBuffer cmd = cmdManager->StartGraphicsCmd();
        VkBufferCopy    c   = { .srcOffset = 0, .dstOffset = 0, .size = bytes };
        vkCmdCopyBuffer( cmd, staging.GetBuffer(), groundBuffer.GetBuffer(), 1, &c );
        cmdManager->Submit( cmd );
        cmdManager->WaitGraphicsIdle();
        staging.Destroy();
    }
    UpdateDescriptors();
}

void RTGL1::Lightmap::BarrierAfterBake( VkCommandBuffer cmd ) const
{
    VkMemoryBarrier mb = {
        .sType         = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT,
        .dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT,
    };
    vkCmdPipelineBarrier( cmd,
                          VK_PIPELINE_STAGE_RAY_TRACING_SHADER_BIT_KHR,
                          VK_PIPELINE_STAGE_RAY_TRACING_SHADER_BIT_KHR |
                              VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                          0,
                          1,
                          &mb,
                          0,
                          nullptr,
                          0,
                          nullptr );
}

void RTGL1::Lightmap::OnFrameEnd()
{
    if( !baking )
    {
        return;
    }

    bakeSamples++;
    if( bakeSamples % 64 == 0 && bakeSamples < bakeTarget )
    {
        debug::Info( "Lightmap bake: {} / {} samples", bakeSamples, bakeTarget );
    }

    if( bakeSamples >= bakeTarget && bakeZone + 1 < bakeZones )
    {
        bakeZone++;
        bakeSamples = 0;
        debug::Info( "Lightmap bake: weather zone {} of {}", bakeZone + 1, bakeZones );
        return;
    }
    if( bakeSamples >= bakeTarget )
    {
        bakeZone   = 0;
        baking     = false;
        autoBaking = false;
        available  = true;
        Save();
    }
}

bool RTGL1::Lightmap::TryLoad( const LightmapLayout& layout )
{
    if( layout.filePath.empty() )
    {
        return false;
    }

    std::ifstream f( layout.filePath, std::ios::binary );
    if( !f )
    {
        debug::Info( "{}: No baked lightmap", layout.filePath.string() );
        return false;
    }

    FileHeader h = {};
    f.read( reinterpret_cast< char* >( &h ), sizeof( h ) );
    if( !f || h.magic != FILE_MAGIC || h.version != FILE_VERSION )
    {
        debug::Warning( "{}: Not a lightmap file", layout.filePath.string() );
        return false;
    }
    if( h.width != layout.width || h.height != layout.height || h.hash != layout.hash ||
        h.probeCount != layout.ProbeCount() )
    {
        debug::Warning( "{}: Baked lightmap is out of date (the geometry changed): rebake it",
                        layout.filePath.string() );
        return false;
    }

    const VkDeviceSize bytes      = VkDeviceSize( h.width ) * h.height * ATLAS_TEXEL_SIZE;
    const VkDeviceSize probeBytes = VkDeviceSize( h.probeCount ) * 6 * PROBE_FACE_SIZE;

    Buffer staging;
    staging.Init( *allocator,
                  bytes + probeBytes,
                  VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                  VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                  "Lightmap load staging" );
    f.read( static_cast< char* >( staging.Map() ), std::streamsize( bytes + probeBytes ) );
    staging.Unmap();
    if( !f )
    {
        debug::Warning( "{}: Lightmap file is truncated", layout.filePath.string() );
        staging.Destroy();
        return false;
    }

    VkCommandBuffer cmd = cmdManager->StartGraphicsCmd();
    {
        VkBufferImageCopy copy = {
            .imageSubresource = { .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT, .layerCount = 1 },
            .imageExtent      = { h.width, h.height, 1 },
        };
        vkCmdCopyBufferToImage(
            cmd, staging.GetBuffer(), atlas.image, VK_IMAGE_LAYOUT_GENERAL, 1, &copy );
        if( probeBytes > 0 )
        {
            VkBufferCopy pc = { .srcOffset = bytes, .dstOffset = 0, .size = probeBytes };
            vkCmdCopyBuffer( cmd, staging.GetBuffer(), probeBuffer.GetBuffer(), 1, &pc );
        }

        VkMemoryBarrier mb = {
            .sType         = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
            .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
            .dstAccessMask = VK_ACCESS_SHADER_READ_BIT,
        };
        vkCmdPipelineBarrier( cmd,
                              VK_PIPELINE_STAGE_TRANSFER_BIT,
                              VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                              0,
                              1,
                              &mb,
                              0,
                              nullptr,
                              0,
                              nullptr );
    }
    cmdManager->Submit( cmd );
    cmdManager->WaitGraphicsIdle();
    staging.Destroy();

    debug::Info( "{}: Loaded baked lightmap ({} samples)", layout.filePath.string(), h.samples );
    return true;
}

void RTGL1::Lightmap::Save() const
{
    if( filePath.empty() )
    {
        return;
    }

    // the bake pass of this frame is still in flight
    cmdManager->WaitDeviceIdle();

    const VkDeviceSize bytes      = VkDeviceSize( width ) * height * ATLAS_TEXEL_SIZE;
    const VkDeviceSize probeBytes = VkDeviceSize( probeCount ) * 6 * PROBE_FACE_SIZE;

    Buffer readback;
    readback.Init( *allocator,
                   bytes + probeBytes,
                   VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                   VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT |
                       VK_MEMORY_PROPERTY_HOST_CACHED_BIT,
                   "Lightmap readback" );

    VkCommandBuffer cmd = cmdManager->StartGraphicsCmd();
    {
        VkMemoryBarrier mb = {
            .sType         = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
            .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT,
            .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
        };
        vkCmdPipelineBarrier( cmd,
                              VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                              VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
                              0,
                              1,
                              &mb,
                              0,
                              nullptr,
                              0,
                              nullptr );

        // the saved (and shown) result is the denoised one
        Denoise( cmd );

        VkBufferImageCopy copy = {
            .imageSubresource = { .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT, .layerCount = 1 },
            .imageExtent      = { width, height, 1 },
        };
        vkCmdCopyImageToBuffer(
            cmd, atlas.image, VK_IMAGE_LAYOUT_GENERAL, readback.GetBuffer(), 1, &copy );
        if( probeBytes > 0 )
        {
            VkBufferCopy pc = { .srcOffset = 0, .dstOffset = bytes, .size = probeBytes };
            vkCmdCopyBuffer( cmd, probeBuffer.GetBuffer(), readback.GetBuffer(), 1, &pc );
        }
    }
    cmdManager->Submit( cmd );
    cmdManager->WaitGraphicsIdle();

    const FileHeader h = {
        .magic   = FILE_MAGIC,
        .version = FILE_VERSION,
        .width   = width,
        .height  = height,
        .hash    = layoutHash,
        .samples    = bakeSamples,
        .probeCount = probeCount,
    };

    {
        // a map from Blender may have no folder yet
        std::error_code ec;
        std::filesystem::create_directories( filePath.parent_path(), ec );
    }

    auto tmp = filePath;
    tmp += ".tmp";
    {
        std::ofstream f( tmp, std::ios::binary | std::ios::trunc );
        f.write( reinterpret_cast< const char* >( &h ), sizeof( h ) );
        f.write( static_cast< const char* >( readback.Map() ), std::streamsize( bytes + probeBytes ) );
        readback.Unmap();
        if( !f )
        {
            debug::Error( "{}: Failed to write the lightmap", tmp.string() );
            return;
        }
    }
    std::error_code ec;
    std::filesystem::rename( tmp, filePath, ec );
    if( ec )
    {
        debug::Error( "{}: Failed to save the lightmap: {}", filePath.string(), ec.message() );
        return;
    }

    debug::Info( "Lightmap bake finished: {} samples, saved to {}", bakeSamples, filePath.string() );
}

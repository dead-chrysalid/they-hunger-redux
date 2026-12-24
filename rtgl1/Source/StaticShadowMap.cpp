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

#include "StaticShadowMap.h"

#include "CmdLabel.h"
#include "DebugPrint.h"
#include "Framebuffers.h"
#include "Generated/ShaderCommonC.h"
#include "GlobalUniform.h"
#include "LightManager.h"
#include "Scene.h"
#include "Utils.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace
{
constexpr VkFormat SHADOW_ATLAS_FORMAT = VK_FORMAT_R32_SFLOAT;
constexpr float    SHADOW_MAX_DIST     = 16384.0f;

uint32_t FloatBitsToUint( float v )
{
    uint32_t u = 0;
    std::memcpy( &u, &v, sizeof( u ) );
    return u;
}

uint32_t FloatToOrderedUint( float v )
{
    const uint32_t u = FloatBitsToUint( v );
    return ( u & 0x80000000u ) != 0u ? ~u : ( u | 0x80000000u );
}

bool FloatNear( float a, float b, float eps = 1e-3f )
{
    return std::abs( a - b ) <= eps;
}
}

RTGL1::StaticShadowMap::StaticShadowMap( VkDevice                           _device,
                                         CommandBufferManager&              _cmdManager,
                                         std::shared_ptr< MemoryAllocator > _allocator,
                                         const ShaderManager&               _shaderManager,
                                         const Framebuffers&                _framebuffers,
                                         const GlobalUniform&               _uniform,
                                         const LightManager&                _lightManager )
    : device( _device ), cmdManager( &_cmdManager ), allocator( std::move( _allocator ) )
{
    VkResult r;

    {
        VkSamplerCreateInfo info = {
            .sType        = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
            .magFilter    = VK_FILTER_NEAREST,
            .minFilter    = VK_FILTER_NEAREST,
            .mipmapMode   = VK_SAMPLER_MIPMAP_MODE_NEAREST,
            .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
            .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
            .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
            .maxLod       = 0.0f,
        };
        r = vkCreateSampler( device, &info, nullptr, &sampler );
        VK_CHECKERROR( r );
        SET_DEBUG_NAME( device, sampler, VK_OBJECT_TYPE_SAMPLER, "Static shadow map sampler" );
    }

    {
        const VkShaderStageFlags stages = VK_SHADER_STAGE_RAYGEN_BIT_KHR | VK_SHADER_STAGE_COMPUTE_BIT;

        VkDescriptorSetLayoutBinding bindings[] = {
            {
                .binding         = BINDING_SHADOW_MAP_ATLAS,
                .descriptorType  = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                .descriptorCount = 1,
                .stageFlags      = stages,
            },
            {
                .binding         = BINDING_SHADOW_MAP_ATLAS_STORAGE,
                .descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,
                .descriptorCount = 1,
                .stageFlags      = stages,
            },
            {
                .binding         = BINDING_SHADOW_MAP_BAKE_JOBS,
                .descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                .descriptorCount = 1,
                .stageFlags      = stages,
            },
            {
                .binding         = BINDING_SHADOW_MAP_LIGHT_BOUNDS,
                .descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                .descriptorCount = 1,
                .stageFlags      = stages,
            },
            {
                .binding         = BINDING_SHADOW_MAP_LIGHT_TILES,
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
        SET_DEBUG_NAME( device, descLayout, VK_OBJECT_TYPE_DESCRIPTOR_SET_LAYOUT, "StaticShadowMap Desc layout" );

        VkDescriptorPoolSize poolSizes[] = {
            { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1 },
            { VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1 },
            { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 3 },
        };
        VkDescriptorPoolCreateInfo poolInfo = {
            .sType         = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
            .maxSets       = 1,
            .poolSizeCount = uint32_t( std::size( poolSizes ) ),
            .pPoolSizes    = poolSizes,
        };
        r = vkCreateDescriptorPool( device, &poolInfo, nullptr, &descPool );
        VK_CHECKERROR( r );
        SET_DEBUG_NAME( device, descPool, VK_OBJECT_TYPE_DESCRIPTOR_POOL, "StaticShadowMap Desc pool" );

        VkDescriptorSetAllocateInfo allocInfo = {
            .sType              = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
            .descriptorPool     = descPool,
            .descriptorSetCount = 1,
            .pSetLayouts        = &descLayout,
        };
        r = vkAllocateDescriptorSets( device, &allocInfo, &descSet );
        VK_CHECKERROR( r );
        SET_DEBUG_NAME( device, descSet, VK_OBJECT_TYPE_DESCRIPTOR_SET, "StaticShadowMap Desc set" );
    }

    {
        VkDescriptorSetLayout setLayouts[] = {
            _framebuffers.GetDescSetLayout(),
            _uniform.GetDescSetLayout(),
            _lightManager.GetDescSetLayout(),
            descLayout,
        };
        VkPipelineLayoutCreateInfo info = {
            .sType          = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
            .setLayoutCount = uint32_t( std::size( setLayouts ) ),
            .pSetLayouts    = setLayouts,
        };
        r = vkCreatePipelineLayout( device, &info, nullptr, &tileCullLayout );
        VK_CHECKERROR( r );
        SET_DEBUG_NAME( device, tileCullLayout, VK_OBJECT_TYPE_PIPELINE_LAYOUT, "Hybrid light tiles layout" );
    }
    CreatePipeline( &_shaderManager );

    bakeJobsBuffer = std::make_shared< AutoBuffer >( allocator );
    bakeJobsBuffer->Create( sizeof( ShShadowBakeJob ) * SHADOW_MAP_MAX_BAKE_PER_FRAME,
                            VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                            "Static shadow bake jobs" );

    lightBoundsBuffer.Init( *allocator,
                            sizeof( uint32_t ) * 8 * SHADOW_MAP_MAX_SLOTS,
                            VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                            VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                            "Static shadow light bounds" );

    // placeholder tile buffer so descriptor set is always valid
    lightTilesBuffer.Init( *allocator,
                           sizeof( uint32_t ) * HYBRID_LIGHT_TILE_STRIDE,
                           VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                           VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                           "Hybrid light tiles" );
    tileCapacity = 1;

    // 1x1 placeholder atlas so descriptor set is always valid
    CreateAtlas( 0, 0 );
}

RTGL1::StaticShadowMap::~StaticShadowMap()
{
    DestroyPipeline();
    if( tileCullLayout )
    {
        vkDestroyPipelineLayout( device, tileCullLayout, nullptr );
    }
    DestroyAtlas();
    lightTilesBuffer.Destroy();
    lightBoundsBuffer.Destroy();
    bakeJobsBuffer.reset();
    vkDestroyDescriptorPool( device, descPool, nullptr );
    vkDestroyDescriptorSetLayout( device, descLayout, nullptr );
    vkDestroySampler( device, sampler, nullptr );
}

void RTGL1::StaticShadowMap::OnShaderReload( const ShaderManager* shaderManager )
{
    DestroyPipeline();
    CreatePipeline( shaderManager );
}

void RTGL1::StaticShadowMap::CreatePipeline( const ShaderManager* shaderManager )
{
    VkComputePipelineCreateInfo info = {
        .sType  = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
        .stage  = shaderManager->GetStageInfo( "CHybridLightTiles" ),
        .layout = tileCullLayout,
    };
    VkResult r = vkCreateComputePipelines( device, VK_NULL_HANDLE, 1, &info, nullptr, &tileCullPipeline );
    VK_CHECKERROR( r );
    SET_DEBUG_NAME( device, tileCullPipeline, VK_OBJECT_TYPE_PIPELINE, "Hybrid light tiles" );
}

void RTGL1::StaticShadowMap::DestroyPipeline()
{
    if( tileCullPipeline )
    {
        vkDestroyPipeline( device, tileCullPipeline, nullptr );
        tileCullPipeline = VK_NULL_HANDLE;
    }
}

void RTGL1::StaticShadowMap::EnsureTileBuffer( uint32_t renderWidth, uint32_t renderHeight )
{
    tilesW = ( renderWidth + HYBRID_LIGHT_TILE_SIZE - 1 ) / HYBRID_LIGHT_TILE_SIZE;
    tilesH = ( renderHeight + HYBRID_LIGHT_TILE_SIZE - 1 ) / HYBRID_LIGHT_TILE_SIZE;
    const uint32_t needed = std::max( 1u, tilesW * tilesH );
    if( needed <= tileCapacity )
    {
        return;
    }
    cmdManager->WaitDeviceIdle();
    lightTilesBuffer.Destroy();
    lightTilesBuffer.Init( *allocator,
                           VkDeviceSize( needed ) * HYBRID_LIGHT_TILE_STRIDE * sizeof( uint32_t ),
                           VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                           VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                           "Hybrid light tiles" );
    tileCapacity = needed;
    UpdateDescriptors();
}

void RTGL1::StaticShadowMap::CreateAtlas( uint32_t cols, uint32_t rows )
{
    DestroyAtlas();

    atlasCols   = cols;
    atlasRows   = rows;
    atlasWidth  = cols > 0 ? cols * SHADOW_MAP_TILE_SIZE : 1;
    atlasHeight = rows > 0 ? rows * SHADOW_MAP_TILE_SIZE : 1;

    VkImageCreateInfo info = {
        .sType         = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .imageType     = VK_IMAGE_TYPE_2D,
        .format        = SHADOW_ATLAS_FORMAT,
        .extent        = { atlasWidth, atlasHeight, 1 },
        .mipLevels     = 1,
        .arrayLayers   = 1,
        .samples       = VK_SAMPLE_COUNT_1_BIT,
        .tiling        = VK_IMAGE_TILING_OPTIMAL,
        .usage         = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
    };
    VkResult r = vkCreateImage( device, &info, nullptr, &atlas.image );
    VK_CHECKERROR( r );
    SET_DEBUG_NAME( device, atlas.image, VK_OBJECT_TYPE_IMAGE, "Static shadow map atlas" );

    VkMemoryRequirements memReqs;
    vkGetImageMemoryRequirements( device, atlas.image, &memReqs );
    atlas.memory = allocator->AllocDedicated(
        memReqs, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, MemoryAllocator::AllocType::DEFAULT, "Static shadow map atlas" );
    r = vkBindImageMemory( device, atlas.image, atlas.memory, 0 );
    VK_CHECKERROR( r );

    VkImageViewCreateInfo viewInfo = {
        .sType            = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        .image            = atlas.image,
        .viewType         = VK_IMAGE_VIEW_TYPE_2D,
        .format           = SHADOW_ATLAS_FORMAT,
        .subresourceRange = { .aspectMask     = VK_IMAGE_ASPECT_COLOR_BIT,
                              .baseMipLevel   = 0,
                              .levelCount     = 1,
                              .baseArrayLayer = 0,
                              .layerCount     = 1 },
    };
    r = vkCreateImageView( device, &viewInfo, nullptr, &atlas.view );
    VK_CHECKERROR( r );
    SET_DEBUG_NAME( device, atlas.view, VK_OBJECT_TYPE_IMAGE_VIEW, "Static shadow map atlas" );

    VkCommandBuffer cmd = cmdManager->StartGraphicsCmd();
    {
        const VkImageSubresourceRange range = {
            .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT, .levelCount = 1, .layerCount = 1
        };
        Utils::BarrierImage( cmd,
                             atlas.image,
                             0,
                             VK_ACCESS_TRANSFER_WRITE_BIT,
                             VK_IMAGE_LAYOUT_UNDEFINED,
                             VK_IMAGE_LAYOUT_GENERAL,
                             range );
        const VkClearColorValue farVal = { .float32 = { 1e6f, 0.0f, 0.0f, 0.0f } };
        vkCmdClearColorImage( cmd, atlas.image, VK_IMAGE_LAYOUT_GENERAL, &farVal, 1, &range );
        Utils::BarrierImage( cmd,
                             atlas.image,
                             VK_ACCESS_TRANSFER_WRITE_BIT,
                             VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT,
                             VK_IMAGE_LAYOUT_GENERAL,
                             VK_IMAGE_LAYOUT_GENERAL,
                             range );
    }
    cmdManager->Submit( cmd );
    cmdManager->WaitGraphicsIdle();

    UpdateDescriptors();
}

void RTGL1::StaticShadowMap::DestroyAtlas()
{
    if( atlas.view )
    {
        vkDestroyImageView( device, atlas.view, nullptr );
    }
    if( atlas.image )
    {
        vkDestroyImage( device, atlas.image, nullptr );
    }
    if( atlas.memory )
    {
        MemoryAllocator::FreeDedicated( device, atlas.memory );
    }
    atlas = {};
}

void RTGL1::StaticShadowMap::UpdateDescriptors()
{
    VkDescriptorImageInfo imgs[] = {
        { .sampler = sampler, .imageView = atlas.view, .imageLayout = VK_IMAGE_LAYOUT_GENERAL },
        { .sampler = VK_NULL_HANDLE, .imageView = atlas.view, .imageLayout = VK_IMAGE_LAYOUT_GENERAL },
    };
    VkDescriptorBufferInfo bufs[] = {
        { .buffer = bakeJobsBuffer->GetDeviceLocal(), .offset = 0, .range = VK_WHOLE_SIZE },
        { .buffer = lightBoundsBuffer.GetBuffer(), .offset = 0, .range = VK_WHOLE_SIZE },
        { .buffer = lightTilesBuffer.GetBuffer(), .offset = 0, .range = VK_WHOLE_SIZE },
    };

    VkWriteDescriptorSet wrts[] = {
        {
            .sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstSet          = descSet,
            .dstBinding      = BINDING_SHADOW_MAP_ATLAS,
            .descriptorCount = 1,
            .descriptorType  = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
            .pImageInfo      = &imgs[ 0 ],
        },
        {
            .sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstSet          = descSet,
            .dstBinding      = BINDING_SHADOW_MAP_ATLAS_STORAGE,
            .descriptorCount = 1,
            .descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,
            .pImageInfo      = &imgs[ 1 ],
        },
        {
            .sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstSet          = descSet,
            .dstBinding      = BINDING_SHADOW_MAP_BAKE_JOBS,
            .descriptorCount = 1,
            .descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
            .pBufferInfo     = &bufs[ 0 ],
        },
        {
            .sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstSet          = descSet,
            .dstBinding      = BINDING_SHADOW_MAP_LIGHT_BOUNDS,
            .descriptorCount = 1,
            .descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
            .pBufferInfo     = &bufs[ 1 ],
        },
        {
            .sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstSet          = descSet,
            .dstBinding      = BINDING_SHADOW_MAP_LIGHT_TILES,
            .descriptorCount = 1,
            .descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
            .pBufferInfo     = &bufs[ 2 ],
        },
    };
    vkUpdateDescriptorSets( device, uint32_t( std::size( wrts ) ), wrts, 0, nullptr );
}

void RTGL1::StaticShadowMap::InvalidateAll()
{
    for( Slot& s : slots )
    {
        s.baked = false;
    }
}

uint32_t RTGL1::StaticShadowMap::PrepareForFrame( VkCommandBuffer  cmd,
                                                  uint32_t         frameIndex,
                                                  const Scene&     scene,
                                                  LightManager&    lightManager,
                                                  std::string_view currentMapName,
                                                  uint32_t         renderWidth,
                                                  uint32_t         renderHeight,
                                                  bool             hybridEnabled,
                                                  bool             bakedShadowsEnabled )
{
    if( hybridEnabled && renderWidth > 0 && renderHeight > 0 )
    {
        EnsureTileBuffer( renderWidth, renderHeight );
    }
    else
    {
        tilesW = 0;
        tilesH = 0;
    }

    if( !hybridEnabled || !bakedShadowsEnabled )
    {
        return 0;
    }

    const uint64_t gen = scene.GetLightmapGeneration();
    if( gen != sceneGeneration || mapName != currentMapName )
    {
        sceneGeneration = gen;
        mapName         = std::string( currentMapName );
        slots.clear();
        idToSlot.clear();
    }

    for( Slot& s : slots )
    {
        s.usedThisFrame = false;
    }

    // a map from Blender has its own lamps, until F10 saves a scene file
    const auto& staticLights =
        scene.GetActiveStaticLights().empty() ? scene.GetMapLights() : scene.GetActiveStaticLights();
    const auto& placedLights = scene.GetPlacedLights();
    for( size_t n = 0; n < staticLights.size() + placedLights.size(); n++ )
    {
        const GenericLight& gl = n < staticLights.size() ? staticLights[ n ] : placedLights[ n - staticLights.size() ];
        uint64_t uniqueID   = 0;
        uint32_t lightType  = 0;
        float    pos[ 3 ]   = {};
        float    radius     = 0.0f;
        float    dir[ 3 ]   = { 0.0f, 0.0f, -1.0f };
        float    tanHalfFov = 1.0f;

        bool eligible = false;
        if( const auto* sp = std::get_if< RgSphericalLightUploadInfo >( &gl ) )
        {
            if( sp->intensity > 0.00001f )
            {
                uniqueID  = sp->uniqueID;
                lightType = LIGHT_TYPE_SPHERE;
                pos[ 0 ]  = sp->position.data[ 0 ];
                pos[ 1 ]  = sp->position.data[ 1 ];
                pos[ 2 ]  = sp->position.data[ 2 ];
                radius    = std::max( 0.005f, sp->radius );
                eligible  = true;
            }
        }
        else if( const auto* st = std::get_if< RgSpotLightUploadInfo >( &gl ) )
        {
            if( st->intensity > 0.00001f && st->radius >= 0.0f && st->angleOuter > 0.0f )
            {
                uniqueID  = st->uniqueID;
                lightType = LIGHT_TYPE_SPOT;
                pos[ 0 ]  = st->position.data[ 0 ];
                pos[ 1 ]  = st->position.data[ 1 ];
                pos[ 2 ]  = st->position.data[ 2 ];
                radius    = std::max( 0.005f, st->radius );
                RgFloat3D d = st->direction;
                Utils::Normalize( d.data );
                dir[ 0 ] = d.data[ 0 ];
                dir[ 1 ] = d.data[ 1 ];
                dir[ 2 ] = d.data[ 2 ];
                const float clampedOuter = std::clamp( st->angleOuter, 0.001f, Utils::DegToRad( 89 ) );
                tanHalfFov               = std::tan( clampedOuter );
                eligible                 = true;
            }
        }

        if( !eligible )
        {
            continue;
        }

        auto it = idToSlot.find( uniqueID );
        if( it != idToSlot.end() )
        {
            Slot& s         = slots[ it->second ];
            s.usedThisFrame = true;
            const bool same = s.lightType == lightType &&
                              FloatNear( s.pos[ 0 ], pos[ 0 ] ) && FloatNear( s.pos[ 1 ], pos[ 1 ] ) &&
                              FloatNear( s.pos[ 2 ], pos[ 2 ] ) && FloatNear( s.radius, radius ) &&
                              FloatNear( s.dir[ 0 ], dir[ 0 ] ) && FloatNear( s.dir[ 1 ], dir[ 1 ] ) &&
                              FloatNear( s.dir[ 2 ], dir[ 2 ] ) && FloatNear( s.tanHalfFov, tanHalfFov );
            if( !same )
            {
                s.lightType  = lightType;
                std::memcpy( s.pos, pos, sizeof( pos ) );
                s.radius     = radius;
                std::memcpy( s.dir, dir, sizeof( dir ) );
                s.tanHalfFov = tanHalfFov;
                s.baked      = false;
            }
        }
        else if( slots.size() < SHADOW_MAP_MAX_SLOTS )
        {
            const uint32_t idx = uint32_t( slots.size() );
            Slot           s   = {};
            s.uniqueID         = uniqueID;
            s.lightType        = lightType;
            std::memcpy( s.pos, pos, sizeof( pos ) );
            s.radius           = radius;
            std::memcpy( s.dir, dir, sizeof( dir ) );
            s.tanHalfFov       = tanHalfFov;
            s.baked            = false;
            s.usedThisFrame    = true;
            slots.push_back( s );
            idToSlot[ uniqueID ] = idx;
        }
    }

    if( slots.empty() )
    {
        return 0;
    }

    // Resize atlas if current capacity cannot hold all slots
    const uint32_t needed = uint32_t( slots.size() );
    if( atlasCols * atlasRows < needed )
    {
        const uint32_t newCols = std::max( 1u, uint32_t( std::ceil( std::sqrt( double( needed ) ) ) ) );
        const uint32_t newRows = ( needed + newCols - 1 ) / newCols;
        cmdManager->WaitDeviceIdle();
        CreateAtlas( newCols, newRows );
        InvalidateAll();
        debug::Info( "StaticShadowMap: allocated {}x{} atlas ({}x{} tiles of {}px) for {} static lights",
                     atlasWidth,
                     atlasHeight,
                     atlasCols,
                     atlasRows,
                     SHADOW_MAP_TILE_SIZE,
                     needed );
    }

    // Queue up to SHADOW_MAP_MAX_BAKE_PER_FRAME dirty tiles for this frame
    auto*    jobs     = bakeJobsBuffer->GetMappedAs< ShShadowBakeJob* >( frameIndex );
    uint32_t jobCount = 0;
    for( uint32_t i = 0; i < uint32_t( slots.size() ) && jobCount < SHADOW_MAP_MAX_BAKE_PER_FRAME; i++ )
    {
        Slot& s = slots[ i ];
        if( s.baked || !s.usedThisFrame )
        {
            continue;
        }

        const uint32_t tileX = ( i % atlasCols ) * SHADOW_MAP_TILE_SIZE;
        const uint32_t tileY = ( i / atlasCols ) * SHADOW_MAP_TILE_SIZE;

        ShShadowBakeJob& j = jobs[ jobCount++ ];
        j.posRadius[ 0 ]   = s.pos[ 0 ];
        j.posRadius[ 1 ]   = s.pos[ 1 ];
        j.posRadius[ 2 ]   = s.pos[ 2 ];
        j.posRadius[ 3 ]   = s.radius;
        j.dirTanFov[ 0 ]   = s.dir[ 0 ];
        j.dirTanFov[ 1 ]   = s.dir[ 1 ];
        j.dirTanFov[ 2 ]   = s.dir[ 2 ];
        j.dirTanFov[ 3 ]   = s.tanHalfFov;
        j.meta[ 0 ]        = s.lightType | ( i << 16 );
        j.meta[ 1 ]        = tileX;
        j.meta[ 2 ]        = tileY;
        j.meta[ 3 ]        = FloatBitsToUint( SHADOW_MAX_DIST );

        // Reset this slot's tight lit-AABB to [pos - radius, pos + radius], unbounded = 0
        const uint32_t initBounds[ 8 ] = {
            FloatToOrderedUint( s.pos[ 0 ] - s.radius ),
            FloatToOrderedUint( s.pos[ 1 ] - s.radius ),
            FloatToOrderedUint( s.pos[ 2 ] - s.radius ),
            0u,
            FloatToOrderedUint( s.pos[ 0 ] + s.radius ),
            FloatToOrderedUint( s.pos[ 1 ] + s.radius ),
            FloatToOrderedUint( s.pos[ 2 ] + s.radius ),
            0u,
        };
        vkCmdUpdateBuffer( cmd, lightBoundsBuffer.GetBuffer(), VkDeviceSize( i ) * sizeof( initBounds ), sizeof( initBounds ), initBounds );

        // Will be baked right before BuildLightTiles + TraceDirectllumination in this frame
        s.baked = true;
    }

    if( jobCount > 0 )
    {
        bakeJobsBuffer->CopyFromStaging( cmd, frameIndex, jobCount * sizeof( ShShadowBakeJob ) );
        VkMemoryBarrier mb = {
            .sType         = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
            .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
            .dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT,
        };
        vkCmdPipelineBarrier( cmd,
                              VK_PIPELINE_STAGE_TRANSFER_BIT,
                              VK_PIPELINE_STAGE_RAY_TRACING_SHADER_BIT_KHR | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                              0,
                              1,
                              &mb,
                              0,
                              nullptr,
                              0,
                              nullptr );
    }

    // Tag ready static lights in LightManager with (slot + 1)
    for( uint32_t i = 0; i < uint32_t( slots.size() ); i++ )
    {
        const Slot& s = slots[ i ];
        if( s.baked && s.usedThisFrame )
        {
            lightManager.SetShadowSlot( frameIndex, s.uniqueID, i + 1 );
        }
    }

    return jobCount;
}

void RTGL1::StaticShadowMap::FillUniform( ShGlobalUniform& gu, bool bakedShadowsEnabled ) const
{
    gu.hybridBakedShadows = ( bakedShadowsEnabled && atlasCols > 0 ) ? 1 : 0;
    gu.shadowAtlasCols    = atlasCols;
    gu.shadowAtlasWidth   = atlasWidth;
    gu.shadowAtlasHeight  = atlasHeight;
    gu.hybridLightTilesW  = tilesW;
    gu.hybridLightTilesH  = tilesH;
}

void RTGL1::StaticShadowMap::BarrierAfterBake( VkCommandBuffer cmd ) const
{
    VkMemoryBarrier mb = {
        .sType         = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT,
        .dstAccessMask = VK_ACCESS_SHADER_READ_BIT,
    };
    vkCmdPipelineBarrier( cmd,
                          VK_PIPELINE_STAGE_RAY_TRACING_SHADER_BIT_KHR,
                          VK_PIPELINE_STAGE_RAY_TRACING_SHADER_BIT_KHR | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                          0,
                          1,
                          &mb,
                          0,
                          nullptr,
                          0,
                          nullptr );
}

void RTGL1::StaticShadowMap::BuildLightTiles( VkCommandBuffer      cmd,
                                              uint32_t             frameIndex,
                                              Framebuffers&        framebuffers,
                                              const GlobalUniform& uniform,
                                              const LightManager&  lightManager ) const
{
    if( tilesW == 0 || tilesH == 0 )
    {
        return;
    }

    CmdLabel label( cmd, "Hybrid light tiles" );

    using FI = FramebufferImageIndex;
    FI fs[]  = {
        FI::FB_IMAGE_INDEX_SURFACE_POSITION,
        FI::FB_IMAGE_INDEX_IS_SKY,
    };
    framebuffers.BarrierMultiple( cmd, frameIndex, fs );

    VkDescriptorSet sets[] = {
        framebuffers.GetDescSet( frameIndex ),
        uniform.GetDescSet( frameIndex ),
        lightManager.GetDescSet( frameIndex ),
        descSet,
    };
    vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_COMPUTE, tileCullPipeline );
    vkCmdBindDescriptorSets(
        cmd, VK_PIPELINE_BIND_POINT_COMPUTE, tileCullLayout, 0, uint32_t( std::size( sets ) ), sets, 0, nullptr );
    vkCmdDispatch( cmd, tilesW, tilesH, 1 );

    VkMemoryBarrier mb = {
        .sType         = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT,
        .dstAccessMask = VK_ACCESS_SHADER_READ_BIT,
    };
    vkCmdPipelineBarrier( cmd,
                          VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                          VK_PIPELINE_STAGE_RAY_TRACING_SHADER_BIT_KHR,
                          0,
                          1,
                          &mb,
                          0,
                          nullptr,
                          0,
                          nullptr );
}

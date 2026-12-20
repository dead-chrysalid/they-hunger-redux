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

#include "AutoBuffer.h"
#include "CommandBufferManager.h"
#include "Common.h"
#include "Containers.h"
#include "MemoryAllocator.h"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace RTGL1
{

struct ShGlobalUniform;
class Scene;
class LightManager;

// Baked static light-space shadow map atlas for the hybrid renderer.
// Each static point light gets a 512x512 octahedral linear-depth tile; each static spot light
// gets a 512x512 perspective linear-depth tile. Tiles are baked on-GPU via RtRaygenShadowBake
// against INSTANCE_MASK_WORLD_0 (static world + static instanced trunks only), so dynamic
// entities never get baked in, and thin geometry / alpha-tested cutouts match RT exactly.
class StaticShadowMap final
{
public:
    StaticShadowMap( VkDevice                           device,
                     CommandBufferManager&              cmdManager,
                     std::shared_ptr< MemoryAllocator > allocator );
    ~StaticShadowMap();

    StaticShadowMap( const StaticShadowMap& )            = delete;
    StaticShadowMap& operator=( const StaticShadowMap& ) = delete;

    // Updates slot assignments, resizes atlas on scene change if needed, uploads dirty bake jobs,
    // and writes (slot + 1) into LightManager for every ready static light.
    // Returns the number of dirty tiles to bake this frame (0 if all up to date or disabled).
    uint32_t PrepareForFrame( VkCommandBuffer  cmd,
                              uint32_t         frameIndex,
                              const Scene&     scene,
                              LightManager&    lightManager,
                              std::string_view currentMapName,
                              bool             enabled );

    void InvalidateAll();

    void FillUniform( ShGlobalUniform& gu, bool enabled ) const;
    void BarrierAfterBake( VkCommandBuffer cmd ) const;

    VkDescriptorSetLayout GetDescSetLayout() const { return descLayout; }
    VkDescriptorSet       GetDescSet() const { return descSet; }

private:
    struct Image
    {
        VkImage        image  = VK_NULL_HANDLE;
        VkImageView    view   = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
    };

    struct Slot
    {
        uint64_t uniqueID      = 0;
        uint32_t lightType     = 0;
        float    pos[ 3 ]      = {};
        float    radius        = 0.0f;
        float    dir[ 3 ]      = {};
        float    tanHalfFov    = 0.0f;
        bool     baked         = false;
        bool     usedThisFrame = false;
    };

    void CreateAtlas( uint32_t cols, uint32_t rows );
    void DestroyAtlas();
    void UpdateDescriptors();

private:
    VkDevice                           device;
    CommandBufferManager*              cmdManager;
    std::shared_ptr< MemoryAllocator > allocator;

    VkSampler             sampler    = VK_NULL_HANDLE;
    VkDescriptorSetLayout descLayout = VK_NULL_HANDLE;
    VkDescriptorPool      descPool   = VK_NULL_HANDLE;
    VkDescriptorSet       descSet    = VK_NULL_HANDLE;

    Image                         atlas;
    std::shared_ptr< AutoBuffer > bakeJobsBuffer;

    uint32_t atlasCols   = 0;
    uint32_t atlasRows   = 0;
    uint32_t atlasWidth  = 1;
    uint32_t atlasHeight = 1;

    uint64_t    sceneGeneration = UINT64_MAX;
    std::string mapName;

    std::vector< Slot >                     slots;
    rgl::unordered_map< uint64_t, uint32_t > idToSlot;
};

}

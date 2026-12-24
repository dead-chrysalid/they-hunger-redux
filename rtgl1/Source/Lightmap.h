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

#include "Vegetation.h"
#include "Buffer.h"
#include "CommandBufferManager.h"
#include "Common.h"
#include "LightmapUnwrap.h"
#include "IShaderDependency.h"
#include "MemoryAllocator.h"
#include "ShaderManager.h"

#include <filesystem>
#include <memory>

namespace RTGL1
{

struct ShGlobalUniform;

// Baked indirect light of the static scene for the hybrid renderer: an atlas over the
// lightmap UVs that the importer generated (LightmapUnwrap), progressively path traced
// in-engine (RtRaygenLightmapBake) and saved next to the scene's glTF.
class Lightmap final : public IShaderDependency
{
public:
    Lightmap( VkDevice              device,
              CommandBufferManager& cmdManager,
              MemoryAllocator&      allocator,
              const ShaderManager&  shaderManager );
    ~Lightmap() override;

    void OnShaderReload( const ShaderManager* shaderManager ) override;

    Lightmap( const Lightmap& )            = delete;
    Lightmap& operator=( const Lightmap& ) = delete;

    // Rebuilds the resources if the scene's layout changed (waits for the GPU then: on map
    // load only), and advances the bake. Returns true if the bake pass should run this frame.
    bool PrepareForFrame( const std::shared_ptr< LightmapLayout >& layout,
                          uint64_t                                 layoutGeneration,
                          bool                                     bake,
                          uint32_t                                 bakeTargetSamples,
                          bool                                     used );

    void FillUniform( ShGlobalUniform& gu ) const;

    // after the bake pass of this frame was recorded and submitted: saves the result once
    // the target sample count is reached
    void OnFrameEnd();

    // Zones with a weather and a sun of their own are baked one after the other. 1: none
    void     SetBakeZones( uint32_t count ) { bakeZones = std::max( count, 1u ); }
    uint32_t GetBakeZone() const { return bakeZone; }

    uint32_t GetWidth() const { return width; }
    bool     HasLayout() const { return layoutHash != 0; }
    bool     IsAvailable() const { return available; }
    bool     IsBaking() const { return baking; }
    uint32_t GetHeight() const { return height; }
    // the bake pass covers the atlas, then the probe faces in the rows after it
    uint32_t GetBakeLaunchHeight() const { return probeLaunchRow + ProbeRows(); }

    VkDescriptorSetLayout GetDescSetLayout() const { return descLayout; }
    VkDescriptorSet       GetDescSet() const { return descSet; }

    // the bake pass writes the atlas; make it visible to the consumers
    void BarrierAfterBake( VkCommandBuffer cmd ) const;

    // ground material transitions: the scene's floor texture grid (waits for the GPU: map load only)
    void SetGroundGrid( const GroundGrid& grid, float blendWidth );
    void SetGroundBlendWidth( float w, float ditherCell )
    {
        groundBlendWidth = w;
        groundDitherCell = ditherCell;
    }

private:
    struct Image
    {
        VkImage        image  = VK_NULL_HANDLE;
        VkImageView    view   = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
    };

    void CreateResources( uint32_t                            w,
                          uint32_t                            h,
                          const std::vector< LightmapTexel >* texels,
                          const LightmapLayout*               probeLayout );
    uint32_t ProbeRows() const { return probeCount > 0 ? ( probeCount * 6 + width - 1 ) / width : 0; }
    void DestroyResources();
    void CreateImage( Image& dst, VkFormat format, uint32_t w, uint32_t h, const char* name );
    void UpdateDescriptors();

    bool TryLoad( const LightmapLayout& layout );
    void Denoise( VkCommandBuffer cmd ) const;
    void Save() const;

    void CreatePipeline( const ShaderManager* shaderManager );
    void DestroyPipeline();

private:
    VkDevice              device;
    CommandBufferManager* cmdManager;
    MemoryAllocator*      allocator;

    VkSampler             sampler    = VK_NULL_HANDLE;
    VkDescriptorSetLayout descLayout = VK_NULL_HANDLE;
    VkDescriptorPool      descPool   = VK_NULL_HANDLE;
    VkDescriptorSet       descSet    = VK_NULL_HANDLE;

    VkPipelineLayout denoiseLayout   = VK_NULL_HANDLE;
    VkPipeline       denoisePipeline = VK_NULL_HANDLE;

    Image  atlas;
    Image  accum;
    Buffer texelBuffer;
    Buffer probeBuffer;
    Buffer groundBuffer;
    float  groundOrigin[ 2 ] = {};
    float  groundCell        = 8;
    float  groundBlendWidth  = 24;
    float  groundDitherCell  = 2;
    uint32_t groundW = 0, groundH = 0;
    Buffer probeAccumBuffer;

    uint32_t probeCount     = 0;
    uint32_t probeDims[ 3 ] = {};
    float    probeOrigin[ 3 ] = {};
    float    probeSpacing   = 1.0f;
    uint32_t probeLaunchRow = 1;

    uint32_t width  = 1;
    uint32_t height = 1;

    uint64_t              generation = UINT64_MAX;
    uint64_t              layoutHash = 0;
    float                 texelSize  = 1.0f;
    std::filesystem::path filePath;

    // atlas holds baked (or loaded) data
    bool available = false;

    bool     bakeWasRequested = false;
    bool     baking           = false;
    uint32_t bakeSamples      = 0;
    uint32_t bakeTarget       = 0;
    uint32_t bakeZones        = 1;
    uint32_t bakeZone         = 0;
    bool     saveAfterFrame   = false;
    // frames until a missing lightmap is baked: lights, sky and moving parts have to be there first
    uint32_t autoBakeIn = 0;
    bool     autoBaking = false;
};

}

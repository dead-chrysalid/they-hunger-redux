// Volumetric fire, see Shaders/Fire.h. Draws into the picture before it is exposed and upscaled.
#pragma once

#include "AutoBuffer.h"
#include "CommandBufferManager.h"
#include "Common.h"
#include "Framebuffers.h"
#include "GlobalUniform.h"
#include "ShaderManager.h"
#include "Tonemapping.h"

#include <memory>
#include <vector>

namespace RTGL1
{

class FirePass final : public IShaderDependency
{
public:
    FirePass( VkDevice                            device,
              CommandBufferManager&               cmdManager,
              std::shared_ptr< MemoryAllocator >& allocator,
              std::shared_ptr< Framebuffers >     framebuffers,
              const ShaderManager&                shaderManager,
              const GlobalUniform&                uniform,
              const Tonemapping&                  tonemapping );
    ~FirePass() override;

    FirePass( const FirePass& )            = delete;
    FirePass& operator=( const FirePass& ) = delete;

    // what burns in the next frame
    void Provide( const RgFireInfo& info );

    // Into Final. Does nothing if nothing burns
    void Draw( VkCommandBuffer cmd, uint32_t frameIndex, const GlobalUniform& uniform, const Tonemapping& tonemapping );

    void OnShaderReload( const ShaderManager* shaderManager ) override;

private:
    struct Volume
    {
        VkImage        image  = VK_NULL_HANDLE;
        VkImageView    view   = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
    };

    Volume CreateVolume( VkCommandBuffer cmd, VkFormat format, VkExtent3D size, const char* name );
    void   CreateDescriptors();
    void   CreatePipelines( const ShaderManager* shaderManager );
    void   DestroyPipelines();
    // sorts the cells into boxes and fills the buffer
    void   Prepare( uint32_t frameIndex );
    bool   ScreenRect( const ShGlobalUniform& gu, VkRect2D& rect ) const;

private:
    VkDevice                        device;
    std::shared_ptr< MemoryAllocator > allocator;
    std::shared_ptr< Framebuffers > framebuffers;

    std::unique_ptr< AutoBuffer >   buffer;
    Volume                          field;
    Volume                          noise;
    bool                            noiseReady   = false;
    VkSampler                       clampSampler = VK_NULL_HANDLE;
    VkSampler                       wrapSampler  = VK_NULL_HANDLE;

    VkDescriptorSetLayout           descLayout = VK_NULL_HANDLE;
    VkDescriptorPool                descPool   = VK_NULL_HANDLE;
    VkDescriptorSet                 descSet    = VK_NULL_HANDLE;

    VkPipelineLayout                pipelineLayout = VK_NULL_HANDLE;
    VkPipeline                      makeNoise      = VK_NULL_HANDLE;
    VkPipeline                      makeField      = VK_NULL_HANDLE;
    VkPipeline                      march          = VK_NULL_HANDLE;
    VkPipeline                      composite      = VK_NULL_HANDLE;
    VkPipeline                      embers         = VK_NULL_HANDLE;

    struct Cluster
    {
        float                  lo[ 3 ], hi[ 3 ];
        float                  scale = 0; // average width of its flames
        float                  rise  = 0;
        float                  smokeTop = 0;
        std::vector< uint32_t > cells;
    };
    std::vector< RgFireCell >       cells;
    RgFireInfo                      settings = {};
    std::vector< Cluster >          clusters;
};

}

// Copyright (c) 2026

#pragma once

#include "Common.h"
#include "Framebuffers.h"
#include "IShaderDependency.h"
#include "RasterizerPipelines.h"

namespace RTGL1
{

class CommandBufferManager;
class MemoryAllocator;
class RasterizedDataCollector;

// Renderer-owned interaction glow. Exact mesh silhouettes are rasterized at the
// internal render resolution, filtered against the scene D32 depth, converted to
// genuine exterior contour seeds, and expanded analytically before upscaling.
class InteractionOutlinePass final : public IShaderDependency
{
public:
    InteractionOutlinePass( VkDevice                    device,
                            VkPipelineLayout            maskPipelineLayout,
                            const ShaderManager&        shaderManager,
                            const RgInstanceCreateInfo& instanceInfo,
                            VkDescriptorSetLayout       framebuffersDescSetLayout );
    ~InteractionOutlinePass() override;

    InteractionOutlinePass( const InteractionOutlinePass& ) = delete;
    InteractionOutlinePass& operator=( const InteractionOutlinePass& ) = delete;

    void CreateFramebuffers( uint32_t              renderWidth,
                             uint32_t              renderHeight,
                             const VkImage*        sceneDepthImages,
                             const VkImageView*    sceneDepthViews,
                             MemoryAllocator&      allocator,
                             CommandBufferManager& cmdManager );
    void DestroyFramebuffers();

    void Process( VkCommandBuffer                              cmd,
                  uint32_t                                     frameIndex,
                  const Framebuffers&                          framebuffers,
                  const RgDrawFrameInteractionOutlineParams&   params,
                  std::span< const RasterizedDataCollector::InteractionStyle > styles,
                  uint32_t                                     displayWidth,
                  uint32_t                                     displayHeight,
                  float                                        cameraNear,
                  float                                        cameraFar );

    VkRenderPass GetFullMaskRenderPass() const;
    VkRenderPass GetVisibleMaskRenderPass() const;
    const std::shared_ptr< RasterizerPipelines >& GetMaskPipelines() const;
    VkFramebuffer GetFullMaskFramebuffer( uint32_t frameIndex ) const;
    VkFramebuffer GetVisibleMaskFramebuffer( uint32_t frameIndex ) const;
    uint32_t GetMaskWidth() const;
    uint32_t GetMaskHeight() const;

    void OnShaderReload( const ShaderManager* shaderManager ) override;

private:
    void CreateDescriptors();
    void UpdateDescriptors();
    void CreatePipelineLayout( VkDescriptorSetLayout framebuffersDescSetLayout );
    void CreatePipelines( const ShaderManager* shaderManager );
    void DestroyPipelines();
    VkRenderPass CreateMaskRenderPass( bool privateDepth ) const;
    void TransitionDepthForNextFrame( VkCommandBuffer cmd, uint32_t frameIndex );

private:
    enum ImageIndex : uint32_t
    {
        IMAGE_FULL_MASK,
        IMAGE_VISIBLE_MASK,
        IMAGE_SEED_A,
        IMAGE_SEED_B,
        IMAGE_COUNT,
    };
    static constexpr uint32_t SETS_PER_FRAME = 2;

    VkDevice device;
    uint32_t maskWidth;
    uint32_t maskHeight;

    VkRenderPass fullMaskRenderPass;
    VkRenderPass visibleMaskRenderPass;
    std::shared_ptr< RasterizerPipelines > maskPipelines;

    VkImage images[ MAX_FRAMES_IN_FLIGHT ][ IMAGE_COUNT ];
    VkImageView imageViews[ MAX_FRAMES_IN_FLIGHT ][ IMAGE_COUNT ];
    VkDeviceMemory imageMemory[ MAX_FRAMES_IN_FLIGHT ][ IMAGE_COUNT ];
    VkImage privateDepthImages[ MAX_FRAMES_IN_FLIGHT ];
    VkImageView privateDepthViews[ MAX_FRAMES_IN_FLIGHT ];
    VkDeviceMemory privateDepthMemory[ MAX_FRAMES_IN_FLIGHT ];
    VkImage sceneDepthImages[ MAX_FRAMES_IN_FLIGHT ];
    VkImageView sceneDepthViews[ MAX_FRAMES_IN_FLIGHT ];
    VkFramebuffer fullMaskFramebuffers[ MAX_FRAMES_IN_FLIGHT ];
    VkFramebuffer visibleMaskFramebuffers[ MAX_FRAMES_IN_FLIGHT ];
    VkBuffer styleBuffers[ MAX_FRAMES_IN_FLIGHT ];
    VkDeviceMemory styleMemory[ MAX_FRAMES_IN_FLIGHT ];
    void* styleMapped[ MAX_FRAMES_IN_FLIGHT ];

    VkSampler depthSampler;
    VkDescriptorSetLayout maskDescSetLayout;
    VkDescriptorPool maskDescPool;
    VkDescriptorSet maskDescSets[ MAX_FRAMES_IN_FLIGHT ][ SETS_PER_FRAME ];

    VkPipelineLayout computePipelineLayout;
    VkPipeline seedPipeline;
    VkPipeline jumpPipeline;
    VkPipeline compositePipeline;
};

}

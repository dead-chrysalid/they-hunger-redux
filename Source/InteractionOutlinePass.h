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

// Builds interaction outlines from the exact 2D projection of submitted meshes.
// The projected silhouettes are rasterized at half resolution, expanded with a
// jump-flood pass, and composited only outside the original silhouette.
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

    void CreateFramebuffers( uint32_t              fullWidth,
                             uint32_t              fullHeight,
                             MemoryAllocator&      allocator,
                             CommandBufferManager& cmdManager );
    void DestroyFramebuffers();

    void Process( VkCommandBuffer       cmd,
                  uint32_t              frameIndex,
                  FramebufferImageIndex target,
                  const Framebuffers&   framebuffers );

    VkRenderPass GetMaskRenderPass() const;
    const std::shared_ptr< RasterizerPipelines >& GetMaskPipelines() const;
    VkFramebuffer GetMaskFramebuffer( uint32_t frameIndex ) const;
    uint32_t GetMaskWidth() const;
    uint32_t GetMaskHeight() const;

    void OnShaderReload( const ShaderManager* shaderManager ) override;

private:
    void CreateDescriptors();
    void UpdateDescriptors();
    void CreatePipelineLayout( VkDescriptorSetLayout framebuffersDescSetLayout );
    void CreatePipelines( const ShaderManager* shaderManager );
    void DestroyPipelines();
    VkRenderPass CreateMaskRenderPass() const;

private:
    static constexpr uint32_t IMAGE_COUNT = 2;
    static constexpr uint32_t SETS_PER_FRAME = 2;

    VkDevice device;
    uint32_t maskWidth;
    uint32_t maskHeight;
    uint32_t outputWidth;
    uint32_t outputHeight;

    VkRenderPass maskRenderPass;
    std::shared_ptr< RasterizerPipelines > maskPipelines;

    VkImage images[ MAX_FRAMES_IN_FLIGHT ][ IMAGE_COUNT ];
    VkImageView imageViews[ MAX_FRAMES_IN_FLIGHT ][ IMAGE_COUNT ];
    VkDeviceMemory imageMemory[ MAX_FRAMES_IN_FLIGHT ][ IMAGE_COUNT ];
    VkFramebuffer maskFramebuffers[ MAX_FRAMES_IN_FLIGHT ];

    VkDescriptorSetLayout maskDescSetLayout;
    VkDescriptorPool maskDescPool;
    VkDescriptorSet maskDescSets[ MAX_FRAMES_IN_FLIGHT ][ SETS_PER_FRAME ];

    VkPipelineLayout computePipelineLayout;
    VkPipeline jumpPipeline;
    VkPipeline compositePipeline;
};

}

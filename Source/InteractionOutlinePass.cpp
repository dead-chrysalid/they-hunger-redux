// Copyright (c) 2026

#include "InteractionOutlinePass.h"

#include "CommandBufferManager.h"
#include "MemoryAllocator.h"
#include "Utils.h"

namespace
{
constexpr VkFormat MASK_FORMAT = VK_FORMAT_R32G32_UINT;
constexpr uint32_t HALF_RESOLUTION_DIVISOR = 2;

struct OutlineComputePush
{
    uint32_t maskWidth;
    uint32_t maskHeight;
    uint32_t outputWidth;
    uint32_t outputHeight;
    uint32_t step;
    uint32_t targetIsPing;
};
static_assert( sizeof( OutlineComputePush ) == 24 );
}

RTGL1::InteractionOutlinePass::InteractionOutlinePass(
    VkDevice                    _device,
    VkPipelineLayout            maskPipelineLayout,
    const ShaderManager&        shaderManager,
    const RgInstanceCreateInfo& instanceInfo,
    VkDescriptorSetLayout       framebuffersDescSetLayout )
    : device( _device )
    , maskWidth( 0 )
    , maskHeight( 0 )
    , outputWidth( 0 )
    , outputHeight( 0 )
    , maskRenderPass( VK_NULL_HANDLE )
    , images{}
    , imageViews{}
    , imageMemory{}
    , maskFramebuffers{}
    , maskDescSetLayout( VK_NULL_HANDLE )
    , maskDescPool( VK_NULL_HANDLE )
    , maskDescSets{}
    , computePipelineLayout( VK_NULL_HANDLE )
    , jumpPipeline( VK_NULL_HANDLE )
    , compositePipeline( VK_NULL_HANDLE )
{
    maskRenderPass = CreateMaskRenderPass();
    maskPipelines = std::make_shared< RasterizerPipelines >(
        device,
        maskPipelineLayout,
        maskRenderPass,
        shaderManager,
        "VertDefault",
        "FragInteractionMask",
        false,
        instanceInfo.rasterizedVertexColorGamma );

    CreateDescriptors();
    CreatePipelineLayout( framebuffersDescSetLayout );
    CreatePipelines( &shaderManager );
}

RTGL1::InteractionOutlinePass::~InteractionOutlinePass()
{
    DestroyFramebuffers();
    DestroyPipelines();
    vkDestroyPipelineLayout( device, computePipelineLayout, nullptr );
    vkDestroyDescriptorPool( device, maskDescPool, nullptr );
    vkDestroyDescriptorSetLayout( device, maskDescSetLayout, nullptr );
    maskPipelines.reset();
    vkDestroyRenderPass( device, maskRenderPass, nullptr );
}

void RTGL1::InteractionOutlinePass::CreateDescriptors()
{
    const VkDescriptorSetLayoutBinding bindings[] = {
        {
            .binding = 0,
            .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,
            .descriptorCount = 1,
            .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT,
        },
        {
            .binding = 1,
            .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,
            .descriptorCount = 1,
            .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT,
        },
    };
    const VkDescriptorSetLayoutCreateInfo layoutInfo = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount = uint32_t( std::size( bindings ) ),
        .pBindings = bindings,
    };
    VK_CHECKERROR( vkCreateDescriptorSetLayout(
        device, &layoutInfo, nullptr, &maskDescSetLayout ) );
    SET_DEBUG_NAME( device, maskDescSetLayout, VK_OBJECT_TYPE_DESCRIPTOR_SET_LAYOUT,
                    "Interaction outline mask descriptor layout" );

    const VkDescriptorPoolSize poolSize = {
        .type = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,
        .descriptorCount = MAX_FRAMES_IN_FLIGHT * SETS_PER_FRAME * 2,
    };
    const VkDescriptorPoolCreateInfo poolInfo = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .maxSets = MAX_FRAMES_IN_FLIGHT * SETS_PER_FRAME,
        .poolSizeCount = 1,
        .pPoolSizes = &poolSize,
    };
    VK_CHECKERROR( vkCreateDescriptorPool( device, &poolInfo, nullptr, &maskDescPool ) );

    VkDescriptorSetLayout layouts[ MAX_FRAMES_IN_FLIGHT * SETS_PER_FRAME ];
    std::fill( std::begin( layouts ), std::end( layouts ), maskDescSetLayout );
    const VkDescriptorSetAllocateInfo allocInfo = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool = maskDescPool,
        .descriptorSetCount = uint32_t( std::size( layouts ) ),
        .pSetLayouts = layouts,
    };
    VK_CHECKERROR( vkAllocateDescriptorSets(
        device, &allocInfo, &maskDescSets[ 0 ][ 0 ] ) );
}

void RTGL1::InteractionOutlinePass::CreatePipelineLayout(
    VkDescriptorSetLayout framebuffersDescSetLayout )
{
    const VkDescriptorSetLayout layouts[] = {
        maskDescSetLayout,
        framebuffersDescSetLayout,
    };
    const VkPushConstantRange pushRange = {
        .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT,
        .offset = 0,
        .size = sizeof( OutlineComputePush ),
    };
    const VkPipelineLayoutCreateInfo info = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount = uint32_t( std::size( layouts ) ),
        .pSetLayouts = layouts,
        .pushConstantRangeCount = 1,
        .pPushConstantRanges = &pushRange,
    };
    VK_CHECKERROR( vkCreatePipelineLayout( device, &info, nullptr, &computePipelineLayout ) );
}

void RTGL1::InteractionOutlinePass::CreatePipelines( const ShaderManager* shaderManager )
{
    VkComputePipelineCreateInfo info = {
        .sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
        .stage = shaderManager->GetStageInfo( "CInteractionOutlineJump" ),
        .layout = computePipelineLayout,
    };
    VK_CHECKERROR( vkCreateComputePipelines(
        device, VK_NULL_HANDLE, 1, &info, nullptr, &jumpPipeline ) );
    SET_DEBUG_NAME( device, jumpPipeline, VK_OBJECT_TYPE_PIPELINE,
                    "Interaction outline jump-flood pipeline" );

    info.stage = shaderManager->GetStageInfo( "CInteractionOutlineComposite" );
    VK_CHECKERROR( vkCreateComputePipelines(
        device, VK_NULL_HANDLE, 1, &info, nullptr, &compositePipeline ) );
    SET_DEBUG_NAME( device, compositePipeline, VK_OBJECT_TYPE_PIPELINE,
                    "Interaction outline composite pipeline" );
}

void RTGL1::InteractionOutlinePass::DestroyPipelines()
{
    if( jumpPipeline != VK_NULL_HANDLE )
    {
        vkDestroyPipeline( device, jumpPipeline, nullptr );
        jumpPipeline = VK_NULL_HANDLE;
    }
    if( compositePipeline != VK_NULL_HANDLE )
    {
        vkDestroyPipeline( device, compositePipeline, nullptr );
        compositePipeline = VK_NULL_HANDLE;
    }
}

VkRenderPass RTGL1::InteractionOutlinePass::CreateMaskRenderPass() const
{
    const VkAttachmentDescription attachment = {
        .format = MASK_FORMAT,
        .samples = VK_SAMPLE_COUNT_1_BIT,
        .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
        .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
        .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
        .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
        .initialLayout = VK_IMAGE_LAYOUT_GENERAL,
        .finalLayout = VK_IMAGE_LAYOUT_GENERAL,
    };
    const VkAttachmentReference colorRef = {
        .attachment = 0,
        .layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
    };
    const VkSubpassDescription subpass = {
        .pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS,
        .colorAttachmentCount = 1,
        .pColorAttachments = &colorRef,
    };
    const VkSubpassDependency dependency = {
        .srcSubpass = VK_SUBPASS_EXTERNAL,
        .dstSubpass = 0,
        .srcStageMask = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT |
                        VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
        .dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
        .srcAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT |
                         VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
        .dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
    };
    const VkRenderPassCreateInfo info = {
        .sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,
        .attachmentCount = 1,
        .pAttachments = &attachment,
        .subpassCount = 1,
        .pSubpasses = &subpass,
        .dependencyCount = 1,
        .pDependencies = &dependency,
    };
    VkRenderPass pass = VK_NULL_HANDLE;
    VK_CHECKERROR( vkCreateRenderPass( device, &info, nullptr, &pass ) );
    SET_DEBUG_NAME( device, pass, VK_OBJECT_TYPE_RENDER_PASS,
                    "Interaction outline silhouette render pass" );
    return pass;
}

void RTGL1::InteractionOutlinePass::CreateFramebuffers(
    uint32_t              fullWidth,
    uint32_t              fullHeight,
    MemoryAllocator&      allocator,
    CommandBufferManager& cmdManager )
{
    DestroyFramebuffers();

    outputWidth = fullWidth;
    outputHeight = fullHeight;
    maskWidth = std::max( 1u, ( fullWidth + HALF_RESOLUTION_DIVISOR - 1 ) /
                                  HALF_RESOLUTION_DIVISOR );
    maskHeight = std::max( 1u, ( fullHeight + HALF_RESOLUTION_DIVISOR - 1 ) /
                                   HALF_RESOLUTION_DIVISOR );

    VkCommandBuffer cmd = cmdManager.StartGraphicsCmd();
    for( uint32_t frame = 0; frame < MAX_FRAMES_IN_FLIGHT; ++frame )
    {
        for( uint32_t imageIndex = 0; imageIndex < IMAGE_COUNT; ++imageIndex )
        {
            const VkImageCreateInfo imageInfo = {
                .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
                .imageType = VK_IMAGE_TYPE_2D,
                .format = MASK_FORMAT,
                .extent = { maskWidth, maskHeight, 1 },
                .mipLevels = 1,
                .arrayLayers = 1,
                .samples = VK_SAMPLE_COUNT_1_BIT,
                .tiling = VK_IMAGE_TILING_OPTIMAL,
                .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_STORAGE_BIT,
                .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
            };
            VK_CHECKERROR( vkCreateImage(
                device, &imageInfo, nullptr, &images[ frame ][ imageIndex ] ) );

            VkMemoryRequirements requirements{};
            vkGetImageMemoryRequirements(
                device, images[ frame ][ imageIndex ], &requirements );
            imageMemory[ frame ][ imageIndex ] = allocator.AllocDedicated(
                requirements,
                VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                MemoryAllocator::AllocType::DEFAULT,
                "Interaction outline silhouette memory" );
            VK_CHECKERROR( vkBindImageMemory(
                device, images[ frame ][ imageIndex ],
                imageMemory[ frame ][ imageIndex ], 0 ) );

            const VkImageViewCreateInfo viewInfo = {
                .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
                .image = images[ frame ][ imageIndex ],
                .viewType = VK_IMAGE_VIEW_TYPE_2D,
                .format = MASK_FORMAT,
                .subresourceRange = {
                    .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                    .baseMipLevel = 0,
                    .levelCount = 1,
                    .baseArrayLayer = 0,
                    .layerCount = 1,
                },
            };
            VK_CHECKERROR( vkCreateImageView(
                device, &viewInfo, nullptr, &imageViews[ frame ][ imageIndex ] ) );

            Utils::BarrierImage(
                cmd,
                images[ frame ][ imageIndex ],
                0,
                VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT |
                    VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                VK_IMAGE_LAYOUT_UNDEFINED,
                VK_IMAGE_LAYOUT_GENERAL );
        }

        const VkFramebufferCreateInfo framebufferInfo = {
            .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
            .renderPass = maskRenderPass,
            .attachmentCount = 1,
            .pAttachments = &imageViews[ frame ][ 0 ],
            .width = maskWidth,
            .height = maskHeight,
            .layers = 1,
        };
        VK_CHECKERROR( vkCreateFramebuffer(
            device, &framebufferInfo, nullptr, &maskFramebuffers[ frame ] ) );
    }
    cmdManager.Submit( cmd );
    cmdManager.WaitGraphicsIdle();

    UpdateDescriptors();
}

void RTGL1::InteractionOutlinePass::UpdateDescriptors()
{
    for( uint32_t frame = 0; frame < MAX_FRAMES_IN_FLIGHT; ++frame )
    {
        for( uint32_t direction = 0; direction < SETS_PER_FRAME; ++direction )
        {
            const uint32_t inputIndex = direction;
            const uint32_t outputIndex = 1 - direction;
            const VkDescriptorImageInfo imageInfo[] = {
                {
                    .imageView = imageViews[ frame ][ inputIndex ],
                    .imageLayout = VK_IMAGE_LAYOUT_GENERAL,
                },
                {
                    .imageView = imageViews[ frame ][ outputIndex ],
                    .imageLayout = VK_IMAGE_LAYOUT_GENERAL,
                },
            };
            const VkWriteDescriptorSet writes[] = {
                {
                    .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                    .dstSet = maskDescSets[ frame ][ direction ],
                    .dstBinding = 0,
                    .descriptorCount = 1,
                    .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,
                    .pImageInfo = &imageInfo[ 0 ],
                },
                {
                    .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                    .dstSet = maskDescSets[ frame ][ direction ],
                    .dstBinding = 1,
                    .descriptorCount = 1,
                    .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,
                    .pImageInfo = &imageInfo[ 1 ],
                },
            };
            vkUpdateDescriptorSets(
                device, uint32_t( std::size( writes ) ), writes, 0, nullptr );
        }
    }
}

void RTGL1::InteractionOutlinePass::DestroyFramebuffers()
{
    for( uint32_t frame = 0; frame < MAX_FRAMES_IN_FLIGHT; ++frame )
    {
        if( maskFramebuffers[ frame ] != VK_NULL_HANDLE )
        {
            vkDestroyFramebuffer( device, maskFramebuffers[ frame ], nullptr );
            maskFramebuffers[ frame ] = VK_NULL_HANDLE;
        }
        for( uint32_t imageIndex = 0; imageIndex < IMAGE_COUNT; ++imageIndex )
        {
            if( imageViews[ frame ][ imageIndex ] != VK_NULL_HANDLE )
            {
                vkDestroyImageView( device, imageViews[ frame ][ imageIndex ], nullptr );
                imageViews[ frame ][ imageIndex ] = VK_NULL_HANDLE;
            }
            if( images[ frame ][ imageIndex ] != VK_NULL_HANDLE )
            {
                vkDestroyImage( device, images[ frame ][ imageIndex ], nullptr );
                images[ frame ][ imageIndex ] = VK_NULL_HANDLE;
            }
            if( imageMemory[ frame ][ imageIndex ] != VK_NULL_HANDLE )
            {
                vkFreeMemory( device, imageMemory[ frame ][ imageIndex ], nullptr );
                imageMemory[ frame ][ imageIndex ] = VK_NULL_HANDLE;
            }
        }
    }
    maskWidth = maskHeight = outputWidth = outputHeight = 0;
}

void RTGL1::InteractionOutlinePass::Process(
    VkCommandBuffer       cmd,
    uint32_t              frameIndex,
    FramebufferImageIndex target,
    const Framebuffers&   framebuffers )
{
    assert( frameIndex < MAX_FRAMES_IN_FLIGHT );
    assert( maskWidth > 0 && maskHeight > 0 );

    Utils::BarrierImage(
        cmd,
        images[ frameIndex ][ 0 ],
        VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
        VK_ACCESS_SHADER_READ_BIT,
        VK_IMAGE_LAYOUT_GENERAL,
        VK_IMAGE_LAYOUT_GENERAL,
        VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
        VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT );

    OutlineComputePush push = {
        .maskWidth = maskWidth,
        .maskHeight = maskHeight,
        .outputWidth = outputWidth,
        .outputHeight = outputHeight,
        .step = 0,
        .targetIsPing = target == FB_IMAGE_INDEX_UPSCALED_PING ? 1u : 0u,
    };

    vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_COMPUTE, jumpPipeline );
    uint32_t direction = 0;
    for( uint32_t step = 16; step >= 1; step /= 2 )
    {
        push.step = step;
        vkCmdBindDescriptorSets(
            cmd, VK_PIPELINE_BIND_POINT_COMPUTE, computePipelineLayout,
            0, 1, &maskDescSets[ frameIndex ][ direction ], 0, nullptr );
        vkCmdPushConstants(
            cmd, computePipelineLayout, VK_SHADER_STAGE_COMPUTE_BIT,
            0, sizeof( push ), &push );
        vkCmdDispatch( cmd, ( maskWidth + 15 ) / 16, ( maskHeight + 15 ) / 16, 1 );

        const uint32_t outputIndex = 1 - direction;
        Utils::BarrierImage(
            cmd,
            images[ frameIndex ][ outputIndex ],
            VK_ACCESS_SHADER_WRITE_BIT,
            VK_ACCESS_SHADER_READ_BIT,
            VK_IMAGE_LAYOUT_GENERAL,
            VK_IMAGE_LAYOUT_GENERAL,
            VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
            VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT );
        direction = outputIndex;
    }

    // Five jump passes leave the final field in image 1. Descriptor direction 1
    // therefore exposes it at binding 0 for the composite shader.
    const VkDescriptorSet compositeSets[] = {
        maskDescSets[ frameIndex ][ 1 ],
        framebuffers.GetDescSet( frameIndex ),
    };
    vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_COMPUTE, compositePipeline );
    vkCmdBindDescriptorSets(
        cmd, VK_PIPELINE_BIND_POINT_COMPUTE, computePipelineLayout,
        0, uint32_t( std::size( compositeSets ) ), compositeSets, 0, nullptr );
    vkCmdPushConstants(
        cmd, computePipelineLayout, VK_SHADER_STAGE_COMPUTE_BIT,
        0, sizeof( push ), &push );
    vkCmdDispatch( cmd, ( outputWidth + 15 ) / 16, ( outputHeight + 15 ) / 16, 1 );
}

VkRenderPass RTGL1::InteractionOutlinePass::GetMaskRenderPass() const
{
    return maskRenderPass;
}

const std::shared_ptr< RTGL1::RasterizerPipelines >&
RTGL1::InteractionOutlinePass::GetMaskPipelines() const
{
    return maskPipelines;
}

VkFramebuffer RTGL1::InteractionOutlinePass::GetMaskFramebuffer( uint32_t frameIndex ) const
{
    assert( frameIndex < MAX_FRAMES_IN_FLIGHT );
    return maskFramebuffers[ frameIndex ];
}

uint32_t RTGL1::InteractionOutlinePass::GetMaskWidth() const
{
    return maskWidth;
}

uint32_t RTGL1::InteractionOutlinePass::GetMaskHeight() const
{
    return maskHeight;
}

void RTGL1::InteractionOutlinePass::OnShaderReload( const ShaderManager* shaderManager )
{
    maskPipelines->OnShaderReload( shaderManager );
    DestroyPipelines();
    CreatePipelines( shaderManager );
}

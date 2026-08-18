// Copyright (c) 2026

#include "InteractionOutlinePass.h"

#include "CommandBufferManager.h"
#include "MemoryAllocator.h"
#include "Utils.h"

namespace
{
constexpr VkFormat MASK_FORMAT = VK_FORMAT_R8_UINT;
constexpr VkFormat SEED_FORMAT = VK_FORMAT_R32G32_UINT;
constexpr VkFormat DEPTH_FORMAT = VK_FORMAT_D32_SFLOAT;
constexpr uint32_t MAX_STYLES = 32;

struct GpuOutlineStyle
{
    float tintRed;
    float tintGreen;
    float tintBlue;
    float opacity;
    float haloWidth;
    uint32_t selected;
    uint32_t xray;
    uint32_t padding;
};
static_assert( sizeof( GpuOutlineStyle ) == 32 );

struct OutlineComputePush
{
    uint32_t width;
    uint32_t height;
    uint32_t step;
    uint32_t diagnosticView;
    float displayToInternal;
    float nearbyCoreWidth;
    float selectedCoreWidth;
    float coreIntensity;
    float haloFalloff;
    float coreRed;
    float coreGreen;
    float coreBlue;
    float cameraNear;
    float cameraFar;
    float depthTolerance;
    float padding;
};
static_assert( sizeof( OutlineComputePush ) == 64 );

constexpr VkImageSubresourceRange COLOR_RANGE = {
    .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
    .baseMipLevel = 0,
    .levelCount = 1,
    .baseArrayLayer = 0,
    .layerCount = 1,
};
constexpr VkImageSubresourceRange DEPTH_RANGE = {
    .aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT,
    .baseMipLevel = 0,
    .levelCount = 1,
    .baseArrayLayer = 0,
    .layerCount = 1,
};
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
    , fullMaskRenderPass( VK_NULL_HANDLE )
    , visibleMaskRenderPass( VK_NULL_HANDLE )
    , images{}
    , imageViews{}
    , imageMemory{}
    , privateDepthImages{}
    , privateDepthViews{}
    , privateDepthMemory{}
    , sceneDepthImages{}
    , sceneDepthViews{}
    , fullMaskFramebuffers{}
    , visibleMaskFramebuffers{}
    , styleBuffers{}
    , styleMemory{}
    , styleMapped{}
    , depthSampler( VK_NULL_HANDLE )
    , maskDescSetLayout( VK_NULL_HANDLE )
    , maskDescPool( VK_NULL_HANDLE )
    , maskDescSets{}
    , computePipelineLayout( VK_NULL_HANDLE )
    , seedPipeline( VK_NULL_HANDLE )
    , jumpPipeline( VK_NULL_HANDLE )
    , compositePipeline( VK_NULL_HANDLE )
{
    fullMaskRenderPass = CreateMaskRenderPass( true );
    visibleMaskRenderPass = CreateMaskRenderPass( false );
    maskPipelines = std::make_shared< RasterizerPipelines >(
        device,
        maskPipelineLayout,
        fullMaskRenderPass,
        shaderManager,
        "VertDefault",
        "FragInteractionMask",
        false,
        instanceInfo.rasterizedVertexColorGamma );

    const VkSamplerCreateInfo samplerInfo = {
        .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
        .magFilter = VK_FILTER_NEAREST,
        .minFilter = VK_FILTER_NEAREST,
        .mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST,
        .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .maxLod = 0.0f,
    };
    VK_CHECKERROR( vkCreateSampler( device, &samplerInfo, nullptr, &depthSampler ) );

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
    vkDestroySampler( device, depthSampler, nullptr );
    maskPipelines.reset();
    vkDestroyRenderPass( device, visibleMaskRenderPass, nullptr );
    vkDestroyRenderPass( device, fullMaskRenderPass, nullptr );
}

void RTGL1::InteractionOutlinePass::CreateDescriptors()
{
    const VkDescriptorSetLayoutBinding bindings[] = {
        { .binding = 0, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,
          .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT },
        { .binding = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,
          .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT },
        { .binding = 2, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,
          .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT },
        { .binding = 3, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,
          .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT },
        { .binding = 4, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
          .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT },
        { .binding = 5, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
          .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT },
        { .binding = 6, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
          .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT },
    };
    const VkDescriptorSetLayoutCreateInfo layoutInfo = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount = uint32_t( std::size( bindings ) ),
        .pBindings = bindings,
    };
    VK_CHECKERROR( vkCreateDescriptorSetLayout(
        device, &layoutInfo, nullptr, &maskDescSetLayout ) );

    const VkDescriptorPoolSize poolSizes[] = {
        { .type = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,
          .descriptorCount = MAX_FRAMES_IN_FLIGHT * SETS_PER_FRAME * 4 },
        { .type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
          .descriptorCount = MAX_FRAMES_IN_FLIGHT * SETS_PER_FRAME * 2 },
        { .type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
          .descriptorCount = MAX_FRAMES_IN_FLIGHT * SETS_PER_FRAME },
    };
    const VkDescriptorPoolCreateInfo poolInfo = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .maxSets = MAX_FRAMES_IN_FLIGHT * SETS_PER_FRAME,
        .poolSizeCount = uint32_t( std::size( poolSizes ) ),
        .pPoolSizes = poolSizes,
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
    const VkDescriptorSetLayout layouts[] = { maskDescSetLayout, framebuffersDescSetLayout };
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
        .stage = shaderManager->GetStageInfo( "CInteractionOutlineSeed" ),
        .layout = computePipelineLayout,
    };
    VK_CHECKERROR( vkCreateComputePipelines(
        device, VK_NULL_HANDLE, 1, &info, nullptr, &seedPipeline ) );

    info.stage = shaderManager->GetStageInfo( "CInteractionOutlineJump" );
    VK_CHECKERROR( vkCreateComputePipelines(
        device, VK_NULL_HANDLE, 1, &info, nullptr, &jumpPipeline ) );

    info.stage = shaderManager->GetStageInfo( "CInteractionOutlineComposite" );
    VK_CHECKERROR( vkCreateComputePipelines(
        device, VK_NULL_HANDLE, 1, &info, nullptr, &compositePipeline ) );
}

void RTGL1::InteractionOutlinePass::DestroyPipelines()
{
    for( VkPipeline* pipeline : { &seedPipeline, &jumpPipeline, &compositePipeline } )
    {
        if( *pipeline != VK_NULL_HANDLE )
        {
            vkDestroyPipeline( device, *pipeline, nullptr );
            *pipeline = VK_NULL_HANDLE;
        }
    }
}

VkRenderPass RTGL1::InteractionOutlinePass::CreateMaskRenderPass( bool privateDepth ) const
{
    const VkAttachmentDescription attachments[] = {
        {
            .format = MASK_FORMAT,
            .samples = VK_SAMPLE_COUNT_1_BIT,
            .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
            .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
            .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
            .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
            .initialLayout = VK_IMAGE_LAYOUT_GENERAL,
            .finalLayout = VK_IMAGE_LAYOUT_GENERAL,
        },
        {
            .format = DEPTH_FORMAT,
            .samples = VK_SAMPLE_COUNT_1_BIT,
            .loadOp = privateDepth ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD,
            .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
            .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
            .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
            .initialLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
            .finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL,
        },
    };
    const VkAttachmentReference colorRef = {
        .attachment = 0, .layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
    };
    const VkAttachmentReference depthRef = {
        .attachment = 1, .layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
    };
    const VkSubpassDescription subpass = {
        .pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS,
        .colorAttachmentCount = 1,
        .pColorAttachments = &colorRef,
        .pDepthStencilAttachment = &depthRef,
    };
    const VkSubpassDependency dependencies[] = {
        {
            .srcSubpass = VK_SUBPASS_EXTERNAL,
            .dstSubpass = 0,
            .srcStageMask = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
            .dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                            VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT,
            .srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT,
            .dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
                             VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
                             VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
        },
        {
            .srcSubpass = 0,
            .dstSubpass = VK_SUBPASS_EXTERNAL,
            .srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                            VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
            .dstStageMask = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
            .srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
                             VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
            .dstAccessMask = VK_ACCESS_SHADER_READ_BIT,
        },
    };
    const VkRenderPassCreateInfo info = {
        .sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,
        .attachmentCount = uint32_t( std::size( attachments ) ),
        .pAttachments = attachments,
        .subpassCount = 1,
        .pSubpasses = &subpass,
        .dependencyCount = uint32_t( std::size( dependencies ) ),
        .pDependencies = dependencies,
    };
    VkRenderPass pass = VK_NULL_HANDLE;
    VK_CHECKERROR( vkCreateRenderPass( device, &info, nullptr, &pass ) );
    return pass;
}

void RTGL1::InteractionOutlinePass::CreateFramebuffers(
    uint32_t              renderWidth,
    uint32_t              renderHeight,
    const VkImage*        _sceneDepthImages,
    const VkImageView*    _sceneDepthViews,
    MemoryAllocator&      allocator,
    CommandBufferManager& cmdManager )
{
    DestroyFramebuffers();
    maskWidth = std::max( 1u, renderWidth );
    maskHeight = std::max( 1u, renderHeight );

    VkCommandBuffer cmd = cmdManager.StartGraphicsCmd();
    for( uint32_t frame = 0; frame < MAX_FRAMES_IN_FLIGHT; ++frame )
    {
        sceneDepthImages[ frame ] = _sceneDepthImages[ frame ];
        sceneDepthViews[ frame ] = _sceneDepthViews[ frame ];

        for( uint32_t imageIndex = 0; imageIndex < IMAGE_COUNT; ++imageIndex )
        {
            const bool colorAttachment = imageIndex <= IMAGE_VISIBLE_MASK;
            const VkFormat imageFormat = colorAttachment ? MASK_FORMAT : SEED_FORMAT;
            const VkImageCreateInfo imageInfo = {
                .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
                .imageType = VK_IMAGE_TYPE_2D,
                .format = imageFormat,
                .extent = { maskWidth, maskHeight, 1 },
                .mipLevels = 1,
                .arrayLayers = 1,
                .samples = VK_SAMPLE_COUNT_1_BIT,
                .tiling = VK_IMAGE_TILING_OPTIMAL,
                .usage = VK_IMAGE_USAGE_STORAGE_BIT |
                         ( colorAttachment ? VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT : 0u ),
                .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
            };
            VK_CHECKERROR( vkCreateImage( device, &imageInfo, nullptr,
                                          &images[ frame ][ imageIndex ] ) );
            VkMemoryRequirements requirements{};
            vkGetImageMemoryRequirements( device, images[ frame ][ imageIndex ], &requirements );
            imageMemory[ frame ][ imageIndex ] = allocator.AllocDedicated(
                requirements, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                MemoryAllocator::AllocType::DEFAULT, "Interaction outline mask memory" );
            VK_CHECKERROR( vkBindImageMemory( device, images[ frame ][ imageIndex ],
                                              imageMemory[ frame ][ imageIndex ], 0 ) );
            const VkImageViewCreateInfo viewInfo = {
                .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
                .image = images[ frame ][ imageIndex ],
                .viewType = VK_IMAGE_VIEW_TYPE_2D,
                .format = imageFormat,
                .subresourceRange = COLOR_RANGE,
            };
            VK_CHECKERROR( vkCreateImageView( device, &viewInfo, nullptr,
                                              &imageViews[ frame ][ imageIndex ] ) );
            Utils::BarrierImage( cmd, images[ frame ][ imageIndex ], 0,
                VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT |
                    VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL,
                VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                COLOR_RANGE );
        }

        const VkImageCreateInfo depthInfo = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
            .imageType = VK_IMAGE_TYPE_2D,
            .format = DEPTH_FORMAT,
            .extent = { maskWidth, maskHeight, 1 },
            .mipLevels = 1,
            .arrayLayers = 1,
            .samples = VK_SAMPLE_COUNT_1_BIT,
            .tiling = VK_IMAGE_TILING_OPTIMAL,
            .usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
            .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        };
        VK_CHECKERROR( vkCreateImage( device, &depthInfo, nullptr, &privateDepthImages[ frame ] ) );
        VkMemoryRequirements depthRequirements{};
        vkGetImageMemoryRequirements( device, privateDepthImages[ frame ], &depthRequirements );
        privateDepthMemory[ frame ] = allocator.AllocDedicated(
            depthRequirements, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
            MemoryAllocator::AllocType::DEFAULT, "Interaction outline private depth memory" );
        VK_CHECKERROR( vkBindImageMemory( device, privateDepthImages[ frame ],
                                          privateDepthMemory[ frame ], 0 ) );
        const VkImageViewCreateInfo depthViewInfo = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
            .image = privateDepthImages[ frame ],
            .viewType = VK_IMAGE_VIEW_TYPE_2D,
            .format = DEPTH_FORMAT,
            .subresourceRange = DEPTH_RANGE,
        };
        VK_CHECKERROR( vkCreateImageView( device, &depthViewInfo, nullptr,
                                          &privateDepthViews[ frame ] ) );
        Utils::BarrierImage( cmd, privateDepthImages[ frame ], 0,
            VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
                VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
            VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
            VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
            VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT, DEPTH_RANGE );

        const VkImageView fullAttachments[] = {
            imageViews[ frame ][ IMAGE_FULL_MASK ], privateDepthViews[ frame ],
        };
        const VkFramebufferCreateInfo fullInfo = {
            .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
            .renderPass = fullMaskRenderPass,
            .attachmentCount = uint32_t( std::size( fullAttachments ) ),
            .pAttachments = fullAttachments,
            .width = maskWidth, .height = maskHeight, .layers = 1,
        };
        VK_CHECKERROR( vkCreateFramebuffer( device, &fullInfo, nullptr,
                                            &fullMaskFramebuffers[ frame ] ) );

        const VkImageView visibleAttachments[] = {
            imageViews[ frame ][ IMAGE_VISIBLE_MASK ], sceneDepthViews[ frame ],
        };
        const VkFramebufferCreateInfo visibleInfo = {
            .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
            .renderPass = visibleMaskRenderPass,
            .attachmentCount = uint32_t( std::size( visibleAttachments ) ),
            .pAttachments = visibleAttachments,
            .width = maskWidth, .height = maskHeight, .layers = 1,
        };
        VK_CHECKERROR( vkCreateFramebuffer( device, &visibleInfo, nullptr,
                                            &visibleMaskFramebuffers[ frame ] ) );

        const VkBufferCreateInfo styleBufferInfo = {
            .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
            .size = sizeof( GpuOutlineStyle ) * MAX_STYLES,
            .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
            .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
        };
        VK_CHECKERROR( vkCreateBuffer( device, &styleBufferInfo, nullptr,
                                       &styleBuffers[ frame ] ) );
        VkMemoryRequirements styleRequirements{};
        vkGetBufferMemoryRequirements( device, styleBuffers[ frame ], &styleRequirements );
        styleMemory[ frame ] = allocator.AllocDedicated(
            styleRequirements,
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
            MemoryAllocator::AllocType::DEFAULT, "Interaction outline style table memory" );
        VK_CHECKERROR( vkBindBufferMemory( device, styleBuffers[ frame ], styleMemory[ frame ], 0 ) );
        VK_CHECKERROR( vkMapMemory( device, styleMemory[ frame ], 0,
                                    VK_WHOLE_SIZE, 0, &styleMapped[ frame ] ) );
        memset( styleMapped[ frame ], 0, sizeof( GpuOutlineStyle ) * MAX_STYLES );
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
            const uint32_t inputIndex = direction == 0 ? IMAGE_SEED_A : IMAGE_SEED_B;
            const uint32_t outputIndex = direction == 0 ? IMAGE_SEED_B : IMAGE_SEED_A;
            const VkDescriptorImageInfo imageInfo[] = {
                { .imageView = imageViews[ frame ][ inputIndex ],
                  .imageLayout = VK_IMAGE_LAYOUT_GENERAL },
                { .imageView = imageViews[ frame ][ outputIndex ],
                  .imageLayout = VK_IMAGE_LAYOUT_GENERAL },
                { .imageView = imageViews[ frame ][ IMAGE_FULL_MASK ],
                  .imageLayout = VK_IMAGE_LAYOUT_GENERAL },
                { .imageView = imageViews[ frame ][ IMAGE_VISIBLE_MASK ],
                  .imageLayout = VK_IMAGE_LAYOUT_GENERAL },
                { .sampler = depthSampler, .imageView = privateDepthViews[ frame ],
                  .imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL },
                { .sampler = depthSampler, .imageView = sceneDepthViews[ frame ],
                  .imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL },
            };
            VkWriteDescriptorSet writes[ 7 ]{};
            for( uint32_t binding = 0; binding < 6; ++binding )
            {
                writes[ binding ] = {
                    .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                    .dstSet = maskDescSets[ frame ][ direction ],
                    .dstBinding = binding,
                    .descriptorCount = 1,
                    .descriptorType = binding < 4 ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE
                                                  : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                    .pImageInfo = &imageInfo[ binding ],
                };
            }
            const VkDescriptorBufferInfo styleInfo = {
                .buffer = styleBuffers[ frame ],
                .offset = 0,
                .range = sizeof( GpuOutlineStyle ) * MAX_STYLES,
            };
            writes[ 6 ] = {
                .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                .dstSet = maskDescSets[ frame ][ direction ],
                .dstBinding = 6,
                .descriptorCount = 1,
                .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                .pBufferInfo = &styleInfo,
            };
            vkUpdateDescriptorSets( device, uint32_t( std::size( writes ) ),
                                    writes, 0, nullptr );
        }
    }
}

void RTGL1::InteractionOutlinePass::DestroyFramebuffers()
{
    for( uint32_t frame = 0; frame < MAX_FRAMES_IN_FLIGHT; ++frame )
    {
        if( fullMaskFramebuffers[ frame ] )
            vkDestroyFramebuffer( device, fullMaskFramebuffers[ frame ], nullptr );
        if( visibleMaskFramebuffers[ frame ] )
            vkDestroyFramebuffer( device, visibleMaskFramebuffers[ frame ], nullptr );
        fullMaskFramebuffers[ frame ] = visibleMaskFramebuffers[ frame ] = VK_NULL_HANDLE;

        if( privateDepthViews[ frame ] )
            vkDestroyImageView( device, privateDepthViews[ frame ], nullptr );
        if( privateDepthImages[ frame ] )
            vkDestroyImage( device, privateDepthImages[ frame ], nullptr );
        if( privateDepthMemory[ frame ] )
            vkFreeMemory( device, privateDepthMemory[ frame ], nullptr );
        privateDepthViews[ frame ] = VK_NULL_HANDLE;
        privateDepthImages[ frame ] = VK_NULL_HANDLE;
        privateDepthMemory[ frame ] = VK_NULL_HANDLE;
        sceneDepthViews[ frame ] = VK_NULL_HANDLE;
        sceneDepthImages[ frame ] = VK_NULL_HANDLE;

        if( styleMapped[ frame ] )
            vkUnmapMemory( device, styleMemory[ frame ] );
        if( styleBuffers[ frame ] )
            vkDestroyBuffer( device, styleBuffers[ frame ], nullptr );
        if( styleMemory[ frame ] )
            vkFreeMemory( device, styleMemory[ frame ], nullptr );
        styleMapped[ frame ] = nullptr;
        styleBuffers[ frame ] = VK_NULL_HANDLE;
        styleMemory[ frame ] = VK_NULL_HANDLE;

        for( uint32_t imageIndex = 0; imageIndex < IMAGE_COUNT; ++imageIndex )
        {
            if( imageViews[ frame ][ imageIndex ] )
                vkDestroyImageView( device, imageViews[ frame ][ imageIndex ], nullptr );
            if( images[ frame ][ imageIndex ] )
                vkDestroyImage( device, images[ frame ][ imageIndex ], nullptr );
            if( imageMemory[ frame ][ imageIndex ] )
                vkFreeMemory( device, imageMemory[ frame ][ imageIndex ], nullptr );
            imageViews[ frame ][ imageIndex ] = VK_NULL_HANDLE;
            images[ frame ][ imageIndex ] = VK_NULL_HANDLE;
            imageMemory[ frame ][ imageIndex ] = VK_NULL_HANDLE;
        }
    }
    maskWidth = maskHeight = 0;
}

void RTGL1::InteractionOutlinePass::Process(
    VkCommandBuffer                            cmd,
    uint32_t                                   frameIndex,
    const Framebuffers&                        framebuffers,
    const RgDrawFrameInteractionOutlineParams& params,
    std::span< const RasterizedDataCollector::InteractionStyle > styles,
    uint32_t                                   displayWidth,
    uint32_t                                   displayHeight,
    float                                      cameraNear,
    float                                      cameraFar )
{
    assert( frameIndex < MAX_FRAMES_IN_FLIGHT );
    assert( styles.size() <= MAX_STYLES );
    auto* gpuStyles = static_cast< GpuOutlineStyle* >( styleMapped[ frameIndex ] );
    memset( gpuStyles, 0, sizeof( GpuOutlineStyle ) * MAX_STYLES );
    for( size_t i = 0; i < styles.size(); ++i )
    {
        const auto color = Utils::UnpackColor4DPacked32< RgFloat4D >( styles[ i ].packedColor );
        gpuStyles[ i ] = {
            .tintRed = color.data[ 0 ],
            .tintGreen = color.data[ 1 ],
            .tintBlue = color.data[ 2 ],
            .opacity = color.data[ 3 ],
            .haloWidth = styles[ i ].haloWidth,
            .selected = styles[ i ].selected,
            .xray = styles[ i ].xray,
            .padding = 0,
        };
    }
    const float displayToInternal = std::min(
        float( maskWidth ) / float( std::max( displayWidth, 1u ) ),
        float( maskHeight ) / float( std::max( displayHeight, 1u ) ) );
    OutlineComputePush push = {
        .width = maskWidth,
        .height = maskHeight,
        .step = 0,
        .diagnosticView = uint32_t( std::clamp( int( params.diagnosticView ), 0, 5 ) ),
        .displayToInternal = displayToInternal,
        .nearbyCoreWidth = std::clamp( params.nearbyCoreWidth, 0.1f, 16.0f ),
        .selectedCoreWidth = std::clamp( params.selectedCoreWidth, 0.1f, 16.0f ),
        .coreIntensity = std::clamp( params.coreIntensity, 0.0f, 8.0f ),
        .haloFalloff = std::clamp( params.haloFalloff, 0.1f, 16.0f ),
        .coreRed = std::clamp( params.coreColor.data[ 0 ], 0.0f, 1.0f ),
        .coreGreen = std::clamp( params.coreColor.data[ 1 ], 0.0f, 1.0f ),
        .coreBlue = std::clamp( params.coreColor.data[ 2 ], 0.0f, 1.0f ),
        .cameraNear = std::max( cameraNear, 0.001f ),
        .cameraFar = std::max( cameraFar, cameraNear + 0.001f ),
        .depthTolerance = 0.002f,
        .padding = 0.0f,
    };

    for( uint32_t imageIndex = IMAGE_FULL_MASK; imageIndex <= IMAGE_VISIBLE_MASK; ++imageIndex )
    {
        Utils::BarrierImage( cmd, images[ frameIndex ][ imageIndex ],
            VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
            VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL,
            VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
            VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, COLOR_RANGE );
    }

    // Seed extraction writes every texel of A. Set 1 exposes A at binding 1.
    vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_COMPUTE, seedPipeline );
    vkCmdBindDescriptorSets( cmd, VK_PIPELINE_BIND_POINT_COMPUTE,
        computePipelineLayout, 0, 1, &maskDescSets[ frameIndex ][ 1 ], 0, nullptr );
    vkCmdPushConstants( cmd, computePipelineLayout, VK_SHADER_STAGE_COMPUTE_BIT,
        0, sizeof( push ), &push );
    vkCmdDispatch( cmd, ( maskWidth + 15 ) / 16, ( maskHeight + 15 ) / 16, 1 );
    Utils::BarrierImage( cmd, images[ frameIndex ][ IMAGE_SEED_A ],
        VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
        VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL,
        VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
        COLOR_RANGE );

    uint32_t direction = 0;
    vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_COMPUTE, jumpPipeline );
    for( uint32_t step = 32; step >= 1; step /= 2 )
    {
        push.step = step;
        vkCmdBindDescriptorSets( cmd, VK_PIPELINE_BIND_POINT_COMPUTE,
            computePipelineLayout, 0, 1, &maskDescSets[ frameIndex ][ direction ], 0, nullptr );
        vkCmdPushConstants( cmd, computePipelineLayout, VK_SHADER_STAGE_COMPUTE_BIT,
            0, sizeof( push ), &push );
        vkCmdDispatch( cmd, ( maskWidth + 15 ) / 16, ( maskHeight + 15 ) / 16, 1 );
        const uint32_t outputImage = direction == 0 ? IMAGE_SEED_B : IMAGE_SEED_A;
        Utils::BarrierImage( cmd, images[ frameIndex ][ outputImage ],
            VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
            VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL,
            VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
            COLOR_RANGE );
        direction = 1 - direction;
    }

    push.step = 0;
    const VkDescriptorSet compositeSets[] = {
        maskDescSets[ frameIndex ][ direction ], framebuffers.GetDescSet( frameIndex ),
    };
    vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_COMPUTE, compositePipeline );
    vkCmdBindDescriptorSets( cmd, VK_PIPELINE_BIND_POINT_COMPUTE,
        computePipelineLayout, 0, uint32_t( std::size( compositeSets ) ),
        compositeSets, 0, nullptr );
    vkCmdPushConstants( cmd, computePipelineLayout, VK_SHADER_STAGE_COMPUTE_BIT,
        0, sizeof( push ), &push );
    vkCmdDispatch( cmd, ( maskWidth + 15 ) / 16, ( maskHeight + 15 ) / 16, 1 );

    TransitionDepthForNextFrame( cmd, frameIndex );
}

void RTGL1::InteractionOutlinePass::TransitionDepthForNextFrame(
    VkCommandBuffer cmd, uint32_t frameIndex )
{
    for( VkImage image : { privateDepthImages[ frameIndex ], sceneDepthImages[ frameIndex ] } )
    {
        Utils::BarrierImage( cmd, image, VK_ACCESS_SHADER_READ_BIT,
            VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
                VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
            VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL,
            VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
            VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
            VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT, DEPTH_RANGE );
    }
}

VkRenderPass RTGL1::InteractionOutlinePass::GetFullMaskRenderPass() const
{
    return fullMaskRenderPass;
}

VkRenderPass RTGL1::InteractionOutlinePass::GetVisibleMaskRenderPass() const
{
    return visibleMaskRenderPass;
}

const std::shared_ptr< RTGL1::RasterizerPipelines >&
RTGL1::InteractionOutlinePass::GetMaskPipelines() const
{
    return maskPipelines;
}

VkFramebuffer RTGL1::InteractionOutlinePass::GetFullMaskFramebuffer( uint32_t frameIndex ) const
{
    return fullMaskFramebuffers[ frameIndex ];
}

VkFramebuffer RTGL1::InteractionOutlinePass::GetVisibleMaskFramebuffer( uint32_t frameIndex ) const
{
    return visibleMaskFramebuffers[ frameIndex ];
}

uint32_t RTGL1::InteractionOutlinePass::GetMaskWidth() const { return maskWidth; }
uint32_t RTGL1::InteractionOutlinePass::GetMaskHeight() const { return maskHeight; }

void RTGL1::InteractionOutlinePass::OnShaderReload( const ShaderManager* shaderManager )
{
    maskPipelines->OnShaderReload( shaderManager );
    DestroyPipelines();
    CreatePipelines( shaderManager );
}

// Copyright (c) 2021 Sultim Tsyrendashiev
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

#include "SwapchainPass.h"

#include "CommandBufferManager.h"
#include "MemoryAllocator.h"
#include "RgException.h"

namespace
{
constexpr VkFormat SWAPCHAIN_DEPTH_FORMAT = VK_FORMAT_D32_SFLOAT;
}

RTGL1::SwapchainPass::SwapchainPass( VkDevice                    _device,
                                     VkPipelineLayout            _pipelineLayout,
                                     const ShaderManager&        _shaderManager,
                                     const RgInstanceCreateInfo& _instanceInfo )
    : device( _device ), swapchainRenderPass( VK_NULL_HANDLE ), fbPing{}, fbPong{}
{
    assert( ShFramebuffers_Formats[ FB_IMAGE_INDEX_UPSCALED_PING ] ==
            ShFramebuffers_Formats[ FB_IMAGE_INDEX_UPSCALED_PONG ] );

    swapchainRenderPass =
        CreateSwapchainRenderPass( ShFramebuffers_Formats[ FB_IMAGE_INDEX_UPSCALED_PING ],
			SWAPCHAIN_DEPTH_FORMAT );

    swapchainPipelines =
        std::make_shared< RasterizerPipelines >( device,
                                                 _pipelineLayout,
                                                 swapchainRenderPass,
                                                 _shaderManager,
                                                 "VertDefault",
                                                 "FragSwapchain",
                                                 false,
                                                 _instanceInfo.rasterizedVertexColorGamma );
}

RTGL1::SwapchainPass::~SwapchainPass()
{
    DestroyFramebuffers();
	vkDestroyRenderPass( device, swapchainRenderPass, nullptr );
}

void RTGL1::SwapchainPass::CreateFramebuffers(
    uint32_t                               newSwapchainWidth,
    uint32_t                               newSwapchainHeight,
    const std::shared_ptr< Framebuffers >& storageFramebuffers,
	MemoryAllocator&                        allocator,
	CommandBufferManager&                   cmdManager )
{
	CreateDepthBuffers( newSwapchainWidth, newSwapchainHeight, allocator, cmdManager );

    for( uint32_t i = 0; i < MAX_FRAMES_IN_FLIGHT; i++ )
    {
        assert( fbPing[ i ] == VK_NULL_HANDLE && fbPong[ i ] == VK_NULL_HANDLE );

        {
			VkImageView views[] = {
				storageFramebuffers->GetImageView(
					FramebufferImageIndex::FB_IMAGE_INDEX_UPSCALED_PING, 0 ),
				depthViews[ i ],
			};

            VkFramebufferCreateInfo fbInfo = {
                .sType           = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
                .renderPass      = swapchainRenderPass,
				.attachmentCount = std::size( views ),
				.pAttachments    = views,
                .width           = newSwapchainWidth,
                .height          = newSwapchainHeight,
                .layers          = 1,
            };

            VkResult r = vkCreateFramebuffer( device, &fbInfo, nullptr, &fbPing[ i ] );

            VK_CHECKERROR( r );
            SET_DEBUG_NAME( device,
                            fbPing[ i ],
                            VK_OBJECT_TYPE_FRAMEBUFFER,
                            "Rasterizer swapchain ping framebuffer" );
        }
        {
			VkImageView views[] = {
				storageFramebuffers->GetImageView(
					FramebufferImageIndex::FB_IMAGE_INDEX_UPSCALED_PONG, 0 ),
				depthViews[ i ],
			};

            VkFramebufferCreateInfo fbInfo = {
                .sType           = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
                .renderPass      = swapchainRenderPass,
				.attachmentCount = std::size( views ),
				.pAttachments    = views,
                .width           = newSwapchainWidth,
                .height          = newSwapchainHeight,
                .layers          = 1,
            };

            VkResult r = vkCreateFramebuffer( device, &fbInfo, nullptr, &fbPong[ i ] );

            VK_CHECKERROR( r );
            SET_DEBUG_NAME( device,
                            fbPong[ i ],
                            VK_OBJECT_TYPE_FRAMEBUFFER,
                            "Rasterizer swapchain pong framebuffer" );
        }
    }
}

void RTGL1::SwapchainPass::DestroyFramebuffers()
{
    for( VkFramebuffer& fb : fbPing )
    {
        if( fb != VK_NULL_HANDLE )
        {
            vkDestroyFramebuffer( device, fb, nullptr );
            fb = VK_NULL_HANDLE;
        }
    }
    for( VkFramebuffer& fb : fbPong )
    {
        if( fb != VK_NULL_HANDLE )
        {
            vkDestroyFramebuffer( device, fb, nullptr );
            fb = VK_NULL_HANDLE;
        }
    }

	DestroyDepthBuffers();
}

void RTGL1::SwapchainPass::OnShaderReload( const ShaderManager* shaderManager )
{
    swapchainPipelines->OnShaderReload( shaderManager );
}

VkRenderPass RTGL1::SwapchainPass::GetSwapchainRenderPass() const
{
    return swapchainRenderPass;
}

const std::shared_ptr< RTGL1::RasterizerPipelines >& RTGL1::SwapchainPass::GetSwapchainPipelines()
    const
{
    return swapchainPipelines;
}

VkFramebuffer RTGL1::SwapchainPass::GetSwapchainFramebuffer( FramebufferImageIndex framebufIndex,
                                                             uint32_t frameIndex ) const
{
    assert( frameIndex < MAX_FRAMES_IN_FLIGHT );

    switch( framebufIndex )
    {
        case FB_IMAGE_INDEX_UPSCALED_PING: return fbPing[ frameIndex ];
        case FB_IMAGE_INDEX_UPSCALED_PONG: return fbPong[ frameIndex ];
        default: assert( 0 ); return VK_NULL_HANDLE;
    }
}

VkRenderPass RTGL1::SwapchainPass::CreateSwapchainRenderPass( VkFormat surfaceFormat,
	VkFormat depthFormat ) const
{
    VkAttachmentDescription colorAttch = {
        .format         = surfaceFormat,
        .samples        = VK_SAMPLE_COUNT_1_BIT,
        .loadOp         = VK_ATTACHMENT_LOAD_OP_LOAD,
        .storeOp        = VK_ATTACHMENT_STORE_OP_STORE,
        .stencilLoadOp  = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
        .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
        .initialLayout  = VK_IMAGE_LAYOUT_GENERAL,
        .finalLayout    = VK_IMAGE_LAYOUT_GENERAL,
    };

    VkAttachmentReference colorRef = {
        .attachment = 0,
        .layout     = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
    };
	VkAttachmentDescription depthAttch = {
		.format         = depthFormat,
		.samples        = VK_SAMPLE_COUNT_1_BIT,
		.loadOp         = VK_ATTACHMENT_LOAD_OP_CLEAR,
		.storeOp        = VK_ATTACHMENT_STORE_OP_DONT_CARE,
		.stencilLoadOp  = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
		.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
		.initialLayout  = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
		.finalLayout    = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
	};
	VkAttachmentReference depthRef = {
		.attachment = 1,
		.layout     = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
	};

    VkSubpassDescription subpass = {
        .pipelineBindPoint       = VK_PIPELINE_BIND_POINT_GRAPHICS,
        .colorAttachmentCount    = 1,
        .pColorAttachments       = &colorRef,
		.pDepthStencilAttachment = &depthRef,
    };

    VkSubpassDependency dependency = {
        .srcSubpass    = VK_SUBPASS_EXTERNAL,
        .dstSubpass    = 0,
		.srcStageMask  = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
			VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT,
		.dstStageMask  = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
			VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT,
        .srcAccessMask = 0,
		.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT |
			VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
			VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
			VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
    };
	const VkAttachmentDescription attachments[] = { colorAttch, depthAttch };

    VkRenderPassCreateInfo passInfo = {
        .sType           = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,
		.attachmentCount = std::size( attachments ),
		.pAttachments    = attachments,
        .subpassCount    = 1,
        .pSubpasses      = &subpass,
        .dependencyCount = 1,
        .pDependencies   = &dependency,
    };

    VkRenderPass renderPass;
    VkResult     r = vkCreateRenderPass( device, &passInfo, nullptr, &renderPass );

    VK_CHECKERROR( r );
    SET_DEBUG_NAME(
        device, renderPass, VK_OBJECT_TYPE_RENDER_PASS, "Rasterizer swapchain render pass" );
    return renderPass;
}

void RTGL1::SwapchainPass::CreateDepthBuffers( uint32_t width, uint32_t height,
	MemoryAllocator& allocator, CommandBufferManager& cmdManager )
{
	for( uint32_t i = 0; i < MAX_FRAMES_IN_FLIGHT; ++i )
	{
		assert( depthImages[ i ] == VK_NULL_HANDLE );
		VkImageCreateInfo imageInfo = {
			.sType         = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
			.imageType     = VK_IMAGE_TYPE_2D,
			.format        = SWAPCHAIN_DEPTH_FORMAT,
			.extent        = { width, height, 1 },
			.mipLevels     = 1,
			.arrayLayers   = 1,
			.samples       = VK_SAMPLE_COUNT_1_BIT,
			.tiling        = VK_IMAGE_TILING_OPTIMAL,
			.usage         = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
			.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
		};
		VK_CHECKERROR( vkCreateImage( device, &imageInfo, nullptr, &depthImages[ i ] ) );
		SET_DEBUG_NAME( device, depthImages[ i ], VK_OBJECT_TYPE_IMAGE,
			"Interaction outline depth image" );

		VkMemoryRequirements requirements;
		vkGetImageMemoryRequirements( device, depthImages[ i ], &requirements );
		depthMemory[ i ] = allocator.AllocDedicated( requirements,
			VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, MemoryAllocator::AllocType::DEFAULT,
			"Interaction outline depth memory" );
		if( depthMemory[ i ] == VK_NULL_HANDLE )
			throw RgException( RG_RESULT_GRAPHICS_API_ERROR,
				"Failed to allocate interaction outline depth memory" );
		VK_CHECKERROR( vkBindImageMemory( device, depthImages[ i ], depthMemory[ i ], 0 ) );

		VkImageViewCreateInfo viewInfo = {
			.sType      = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
			.image      = depthImages[ i ],
			.viewType   = VK_IMAGE_VIEW_TYPE_2D,
			.format     = SWAPCHAIN_DEPTH_FORMAT,
			.subresourceRange = {
				.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT,
				.baseMipLevel = 0,
				.levelCount = 1,
				.baseArrayLayer = 0,
				.layerCount = 1,
			},
		};
		VK_CHECKERROR( vkCreateImageView( device, &viewInfo, nullptr, &depthViews[ i ] ) );

		VkCommandBuffer cmd = cmdManager.StartGraphicsCmd();
		VkImageMemoryBarrier barrier = {
			.sType         = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
			.srcAccessMask = 0,
			.dstAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
				VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
			.oldLayout           = VK_IMAGE_LAYOUT_UNDEFINED,
			.newLayout           = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
			.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
			.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
			.image               = depthImages[ i ],
			.subresourceRange = {
				.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT,
				.baseMipLevel = 0,
				.levelCount = 1,
				.baseArrayLayer = 0,
				.layerCount = 1,
			},
		};
		vkCmdPipelineBarrier( cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
			VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier );
		cmdManager.Submit( cmd );
		cmdManager.WaitGraphicsIdle();
	}
}

void RTGL1::SwapchainPass::DestroyDepthBuffers()
{
	for( uint32_t i = 0; i < MAX_FRAMES_IN_FLIGHT; ++i )
	{
		if( depthImages[ i ] != VK_NULL_HANDLE )
		{
			vkDestroyImageView( device, depthViews[ i ], nullptr );
			vkDestroyImage( device, depthImages[ i ], nullptr );
			vkFreeMemory( device, depthMemory[ i ], nullptr );
			depthImages[ i ] = VK_NULL_HANDLE;
			depthViews[ i ] = VK_NULL_HANDLE;
			depthMemory[ i ] = VK_NULL_HANDLE;
		}
	}
}

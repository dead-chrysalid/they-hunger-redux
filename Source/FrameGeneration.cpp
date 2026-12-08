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

#include "FrameGeneration.h"

#include "PhysicalDevice.h"
#include "Queues.h"
#include "Swapchain.h"
#include "Utils.h"

#ifdef RG_USE_AMD_FSR

#include <ffx_api.h>
#include <ffx_api_types.h>
#include <ffx_framegeneration.h>
#include <vk/ffx_api_framegeneration_vk.h>
#include <vk/ffx_api_vk.h>

namespace
{
constexpr float VIEW_SPACE_TO_METERS = 0.025f;

ffxReturnCode_t OnGenerateFrame( ffxDispatchDescFrameGeneration* params, void* userCtx )
{
    auto* self = static_cast< std::pair< RTGL1::FfxApi*, void** >* >( userCtx );
    return self->first->Dispatch( self->second, &params->header );
}

FfxApiResource ImageResource( VkImage image, VkFormat format, VkExtent2D size, uint32_t state )
{
    FfxApiResourceDescription desc = {};
    desc.type     = FFX_API_RESOURCE_TYPE_TEXTURE2D;
    desc.format   = ffxApiGetSurfaceFormatVK( format );
    desc.width    = size.width;
    desc.height   = size.height;
    desc.depth    = 1;
    desc.mipCount = 1;
    desc.flags    = FFX_API_RESOURCE_FLAGS_NONE;
    desc.usage    = FFX_API_RESOURCE_USAGE_READ_ONLY;
    return ffxApiGetResourceVK( image, desc, state );
}
}

struct RTGL1::FrameGeneration::Functions
{
    ffxQueryDescSwapchainReplacementFunctionsVK table = {};
    // user context for the frame generation callback: (api, &fgContext)
    std::pair< FfxApi*, void** >                callbackCtx = {};
};

RTGL1::FrameGeneration::FrameGeneration( VkDevice                          _device,
                                         std::shared_ptr< PhysicalDevice > _physDevice,
                                         std::shared_ptr< Queues >         _queues )
    : device( _device )
    , physDevice( std::move( _physDevice ) )
    , queues( std::move( _queues ) )
    , api( FfxApi::Get() )
    , fn( std::make_unique< Functions >() )
{
    fn->callbackCtx = { api.get(), &fgContext };
}

RTGL1::FrameGeneration::~FrameGeneration()
{
    OnSwapchainDestroy();
    DestroyProxySwapchain();
}

bool RTGL1::FrameGeneration::IsAvailable() const
{
    return api && api->Valid() && queues && queues->HasFrameGenerationQueues();
}

bool RTGL1::FrameGeneration::IsProxy( VkSwapchainKHR swapchain ) const
{
    return swapchain != VK_NULL_HANDLE && swapchain == proxy;
}

VkResult RTGL1::FrameGeneration::CreateProxySwapchain( const VkSwapchainCreateInfoKHR& info,
                                                       VkSwapchainKHR                  replace,
                                                       VkSwapchainKHR*                 pOut )
{
    if( swapchainContext )
    {
        // recreate in place (resize / present mode change)
        VkSwapchainCreateInfoKHR i = info;
        i.oldSwapchain             = VK_NULL_HANDLE;
        VkResult r = fn->table.pOutCreateSwapchainFFXAPI( device, &i, nullptr, pOut, proxy );
        if( r == VK_SUCCESS )
        {
            proxy = *pOut;
        }
        return r;
    }

    auto queueInfo = []( VkQueue q, uint32_t family ) {
        return VkQueueInfoFFXAPI{ .queue = q, .familyIndex = family, .submitFunc = nullptr };
    };

    ffxCreateContextDescFrameGenerationSwapChainVersionVK versionDesc = {
        .header  = { .type = FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATIONSWAPCHAIN_VERSION_VK },
        .version = FFX_FRAMEGENERATION_SWAPCHAIN_VK_VERSION,
    };

    VkSwapchainKHR swapchain = replace;

    ffxCreateContextDescFrameGenerationSwapChainVK desc = {
        .header            = { .type  = FFX_API_CREATE_CONTEXT_DESC_TYPE_FGSWAPCHAIN_VK,
                               .pNext = &versionDesc.header },
        .physicalDevice    = physDevice->Get(),
        .device            = device,
        .swapchain         = &swapchain,
        .allocator         = nullptr,
        .createInfo        = info,
        .gameQueue         = queueInfo( queues->GetGraphics(), queues->GetIndexGraphics() ),
        .asyncComputeQueue = queueInfo( queues->GetFgAsyncCompute().queue, queues->GetFgAsyncCompute().family ),
        .presentQueue      = queueInfo( queues->GetFgPresent().queue, queues->GetFgPresent().family ),
        .imageAcquireQueue = queueInfo( queues->GetFgImageAcquire().queue, queues->GetFgImageAcquire().family ),
    };
    desc.createInfo.oldSwapchain = replace;

    ffxReturnCode_t r = api->CreateContext( &swapchainContext, &desc.header, nullptr );
    if( r != FFX_API_RETURN_OK || !swapchainContext )
    {
        debug::Warning( "Frame generation: proxy swapchain creation failed, code={}", r );
        swapchainContext = nullptr;
        return VK_ERROR_INITIALIZATION_FAILED;
    }

    fn->table = { .header = { .type = FFX_API_QUERY_DESC_TYPE_FGSWAPCHAIN_FUNCTIONS_VK } };
    r         = api->Query( &swapchainContext, &fn->table.header );
    if( r != FFX_API_RETURN_OK || !fn->table.pOutQueuePresentKHR ||
        !fn->table.pOutAcquireNextImageKHR || !fn->table.pOutGetSwapchainImagesKHR ||
        !fn->table.pOutCreateSwapchainFFXAPI || !fn->table.pOutDestroySwapchainFFXAPI )
    {
        debug::Warning( "Frame generation: can't query swapchain replacement functions, code={}", r );
        api->DestroyContext( &swapchainContext, nullptr );
        swapchainContext = nullptr;
        return VK_ERROR_INITIALIZATION_FAILED;
    }

    proxy = swapchain;
    *pOut = swapchain;
    debug::Info( "Frame generation: proxy swapchain created" );
    return VK_SUCCESS;
}

void RTGL1::FrameGeneration::DestroyProxySwapchain()
{
    if( !swapchainContext )
    {
        return;
    }

    ffxDispatchDescFrameGenerationSwapChainWaitForPresentsVK waitDesc = {
        .header = { .type = FFX_API_DISPATCH_DESC_TYPE_FGSWAPCHAIN_WAIT_FOR_PRESENTS_VK },
    };
    api->Dispatch( &swapchainContext, &waitDesc.header );

    // The proxy swapchain outlives its context; destroy it through the replacement function
    auto destroyFn = fn->table.pOutDestroySwapchainFFXAPI;
    api->DestroyContext( &swapchainContext, nullptr );
    swapchainContext = nullptr;

    if( destroyFn && proxy != VK_NULL_HANDLE )
    {
        destroyFn( device, proxy, nullptr, nullptr );
    }
    proxy     = VK_NULL_HANDLE;
    fn->table = {};
}

VkResult RTGL1::FrameGeneration::GetSwapchainImages( VkSwapchainKHR swapchain,
                                                     uint32_t*      pCount,
                                                     VkImage*       pImages )
{
    return fn->table.pOutGetSwapchainImagesKHR( device, swapchain, pCount, pImages );
}

VkResult RTGL1::FrameGeneration::AcquireNextImage( VkSwapchainKHR swapchain,
                                                   uint64_t       timeout,
                                                   VkSemaphore    semaphore,
                                                   uint32_t*      pIndex )
{
    return fn->table.pOutAcquireNextImageKHR(
        device, swapchain, timeout, semaphore, VK_NULL_HANDLE, pIndex );
}

VkResult RTGL1::FrameGeneration::QueuePresent( VkQueue queue, const VkPresentInfoKHR* pInfo )
{
    return fn->table.pOutQueuePresentKHR( queue, pInfo );
}

uint64_t RTGL1::FrameGeneration::GetPresentCount() const
{
    if( !swapchainContext || proxy == VK_NULL_HANDLE || !fn->table.pOutGetLastPresentCountFFXAPI )
    {
        return 0;
    }
    return fn->table.pOutGetLastPresentCountFFXAPI( proxy );
}

void RTGL1::FrameGeneration::OnSwapchainCreate( const Swapchain* pSwapchain )
{
    if( !IsProxy( pSwapchain->GetHandle() ) )
    {
        return;
    }

    displaySize = { pSwapchain->GetWidth(), pSwapchain->GetHeight() };
    CreateHudless( pSwapchain->GetSurfaceFormat(), displaySize );

    ffxCreateBackendVKDesc backendDesc = {
        .header        = { .type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_VK },
        .deviceContext = {
            .vkDevice         = device,
            .vkPhysicalDevice = physDevice->Get(),
            .vkDeviceProcAddr = vkGetDeviceProcAddr,
        },
    };
    ffxCreateContextDescFrameGenerationVersion versionDesc = {
        .header  = { .type  = FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION_VERSION,
                     .pNext = &backendDesc.header },
        .version = FFX_FRAMEGENERATION_VERSION,
    };
    ffxCreateContextDescFrameGeneration createDesc = {
        .header           = { .type  = FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION,
                              .pNext = &versionDesc.header },
        .flags            = 0,
        .displaySize      = { displaySize.width, displaySize.height },
        // render resolution varies with the upscaler mode; display size is the upper bound
        .maxRenderSize    = { displaySize.width, displaySize.height },
        .backBufferFormat = ffxApiGetSurfaceFormatVK( pSwapchain->GetSurfaceFormat() ),
    };

    ffxReturnCode_t r = api->CreateContext( &fgContext, &createDesc.header, nullptr );
    if( r != FFX_API_RETURN_OK || !fgContext )
    {
        debug::Warning( "Frame generation: context creation failed, code={}", r );
        fgContext = nullptr;
        return;
    }

    ffxQueryGetProviderVersion providerDesc = {
        .header = { .type = FFX_API_QUERY_DESC_TYPE_GET_PROVIDER_VERSION },
    };
    providerName = "";
    if( api->Query( &fgContext, &providerDesc.header ) == FFX_API_RETURN_OK && providerDesc.versionName )
    {
        providerName = providerDesc.versionName;
    }
    frameID = 0;
    debug::Info( "Frame generation: using {} at {}x{}", providerName, displaySize.width, displaySize.height );
}

void RTGL1::FrameGeneration::OnSwapchainDestroy()
{
    if( fgContext )
    {
        // Disabling waits for in-flight interpolation / composition work
        ffxConfigureDescFrameGeneration cfg = {
            .header                 = { .type = FFX_API_CONFIGURE_DESC_TYPE_FRAMEGENERATION },
            .swapChain              = proxy,
            .frameGenerationEnabled = false,
        };
        api->Configure( &fgContext, &cfg.header );
        api->DestroyContext( &fgContext, nullptr );
        fgContext = nullptr;
    }
    if( swapchainContext )
    {
        ffxDispatchDescFrameGenerationSwapChainWaitForPresentsVK waitDesc = {
            .header = { .type = FFX_API_DISPATCH_DESC_TYPE_FGSWAPCHAIN_WAIT_FOR_PRESENTS_VK },
        };
        api->Dispatch( &swapchainContext, &waitDesc.header );
    }
    DestroyHudless();
}

void RTGL1::FrameGeneration::CreateHudless( VkFormat format, VkExtent2D size )
{
    DestroyHudless();

    VkImageCreateInfo info = {
        .sType         = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .imageType     = VK_IMAGE_TYPE_2D,
        .format        = format,
        .extent        = { size.width, size.height, 1 },
        .mipLevels     = 1,
        .arrayLayers   = 1,
        .samples       = VK_SAMPLE_COUNT_1_BIT,
        .tiling        = VK_IMAGE_TILING_OPTIMAL,
        .usage         = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
    };
    VkResult r = vkCreateImage( device, &info, nullptr, &hudless );
    VK_CHECKERROR( r );
    SET_DEBUG_NAME( device, hudless, VK_OBJECT_TYPE_IMAGE, "Frame generation HUD-less color" );

    VkMemoryRequirements reqs = {};
    vkGetImageMemoryRequirements( device, hudless, &reqs );
    VkMemoryAllocateInfo allocInfo = {
        .sType           = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .allocationSize  = reqs.size,
        .memoryTypeIndex = physDevice->GetMemoryTypeIndex( reqs.memoryTypeBits,
                                                           VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT ),
    };
    r = vkAllocateMemory( device, &allocInfo, nullptr, &hudlessMemory );
    VK_CHECKERROR( r );
    r = vkBindImageMemory( device, hudless, hudlessMemory, 0 );
    VK_CHECKERROR( r );

    hudlessFormat = format;
    hudlessValid  = false;
}

void RTGL1::FrameGeneration::DestroyHudless()
{
    if( hudless != VK_NULL_HANDLE )
    {
        vkDestroyImage( device, hudless, nullptr );
    }
    if( hudlessMemory != VK_NULL_HANDLE )
    {
        vkFreeMemory( device, hudlessMemory, nullptr );
    }
    hudless       = VK_NULL_HANDLE;
    hudlessMemory = VK_NULL_HANDLE;
    hudlessValid  = false;
}

void RTGL1::FrameGeneration::CopyHudless( VkCommandBuffer cmd, VkImage src, VkExtent2D srcSize )
{
    if( !fgContext || hudless == VK_NULL_HANDLE )
    {
        return;
    }

    Utils::BarrierImage( cmd,
                         src,
                         VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                         VK_ACCESS_TRANSFER_READ_BIT,
                         VK_IMAGE_LAYOUT_GENERAL,
                         VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                         VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT );
    Utils::BarrierImage( cmd,
                         hudless,
                         VK_ACCESS_SHADER_READ_BIT,
                         VK_ACCESS_TRANSFER_WRITE_BIT,
                         hudlessValid ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED,
                         VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                         VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT );

    // blit converts linear float to the sRGB-encoded backbuffer format, like the present blit
    VkImageBlit region = {
        .srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
        .srcOffsets     = { { 0, 0, 0 }, { int32_t( srcSize.width ), int32_t( srcSize.height ), 1 } },
        .dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
        .dstOffsets     = { { 0, 0, 0 }, { int32_t( displaySize.width ), int32_t( displaySize.height ), 1 } },
    };
    vkCmdBlitImage( cmd,
                    src,
                    VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                    hudless,
                    VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                    1,
                    &region,
                    srcSize.width == displaySize.width && srcSize.height == displaySize.height
                        ? VK_FILTER_NEAREST
                        : VK_FILTER_LINEAR );

    Utils::BarrierImage( cmd,
                         hudless,
                         VK_ACCESS_TRANSFER_WRITE_BIT,
                         VK_ACCESS_SHADER_READ_BIT,
                         VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                         VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                         VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_ALL_COMMANDS_BIT );
    Utils::BarrierImage( cmd,
                         src,
                         VK_ACCESS_TRANSFER_READ_BIT,
                         VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT |
                             VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_TRANSFER_READ_BIT,
                         VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                         VK_IMAGE_LAYOUT_GENERAL,
                         VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_ALL_COMMANDS_BIT );
    hudlessValid = true;
}

void RTGL1::FrameGeneration::Prepare( VkCommandBuffer                        cmd,
                                      uint32_t                               frameIndex,
                                      const std::shared_ptr< Framebuffers >& framebuffers,
                                      const ResolutionState&                 res,
                                      const PrepareInfo&                     info )
{
    if( !fgContext )
    {
        return;
    }

    const bool generate = info.enableGeneration && hudlessValid;

    ffxConfigureDescFrameGeneration cfg = {
        .header                             = { .type = FFX_API_CONFIGURE_DESC_TYPE_FRAMEGENERATION },
        .swapChain                          = proxy,
        .presentCallback                    = nullptr,
        .presentCallbackUserContext         = nullptr,
        .frameGenerationCallback            = &OnGenerateFrame,
        .frameGenerationCallbackUserContext = &fn->callbackCtx,
        .frameGenerationEnabled             = generate,
        .allowAsyncWorkloads                = false,
        .HUDLessColor = hudlessValid ? ImageResource( hudless, hudlessFormat, displaySize, FFX_API_RESOURCE_STATE_COMPUTE_READ )
                                     : FfxApiResource{},
        .flags                = 0,
        .onlyPresentGenerated = false,
        .generationRect       = { 0, 0, int32_t( displaySize.width ), int32_t( displaySize.height ) },
        .frameID              = frameID,
    };
    ffxReturnCode_t r = api->Configure( &fgContext, &cfg.header );
    if( r != FFX_API_RETURN_OK )
    {
        debug::Warning( "Frame generation: configure failed, code={}", r );
        return;
    }

    using FI = FramebufferImageIndex;
    const FI inputs[] = { FI::FB_IMAGE_INDEX_DEPTH_NDC, FI::FB_IMAGE_INDEX_MOTION_DLSS };

    auto barrier = [ & ]( bool toRead ) {
        VkImageMemoryBarrier2 b[ 2 ];
        for( int i = 0; i < 2; i++ )
        {
            b[ i ] = {
                .sType         = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
                .srcStageMask  = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                .srcAccessMask = VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_SHADER_READ_BIT,
                .dstStageMask  = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                .dstAccessMask = VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT,
                .oldLayout     = toRead ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                .newLayout     = toRead ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_GENERAL,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image               = framebuffers->GetImage( inputs[ i ], frameIndex ),
                .subresourceRange    = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
            };
        }
        VkDependencyInfoKHR dep = {
            .sType                   = VK_STRUCTURE_TYPE_DEPENDENCY_INFO_KHR,
            .imageMemoryBarrierCount = 2,
            .pImageMemoryBarriers    = b,
        };
        svkCmdPipelineBarrier2KHR( cmd, &dep );
    };

    auto resource = [ & ]( FI index ) {
        auto [ image, view, format, sz ] = framebuffers->GetImageHandles( index, frameIndex, res );
        return ImageResource( image, format, sz, FFX_API_RESOURCE_STATE_COMPUTE_READ );
    };

    const float* m = info.invView;

    ffxDispatchDescFrameGenerationPrepareV2 prep = {
        .header                  = { .type = FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION_PREPARE_V2 },
        .frameID                 = frameID,
        .flags                   = 0,
        .commandList             = cmd,
        .renderSize              = { res.renderWidth, res.renderHeight },
        .jitterOffset            = { -info.jitter.data[ 0 ], -info.jitter.data[ 1 ] },
        .motionVectorScale       = { float( res.renderWidth ), float( res.renderHeight ) },
        .frameTimeDelta          = info.timeDeltaMs,
        .reset                   = info.reset,
        .cameraNear              = info.cameraNear,
        .cameraFar               = info.cameraFar,
        .cameraFovAngleVertical  = info.fovYRadians,
        .viewSpaceToMetersFactor = VIEW_SPACE_TO_METERS,
        .depth                   = resource( FI::FB_IMAGE_INDEX_DEPTH_NDC ),
        .motionVectors           = resource( FI::FB_IMAGE_INDEX_MOTION_DLSS ),
        // view looks along -Z: right = col0, up = col1, forward = -col2, position = col3
        .cameraPosition = { m[ 12 ], m[ 13 ], m[ 14 ] },
        .cameraUp       = { m[ 4 ], m[ 5 ], m[ 6 ] },
        .cameraRight    = { m[ 0 ], m[ 1 ], m[ 2 ] },
        .cameraForward  = { -m[ 8 ], -m[ 9 ], -m[ 10 ] },
    };

    barrier( true );
    r = api->Dispatch( &fgContext, &prep.header );
    barrier( false );
    if( r != FFX_API_RETURN_OK )
    {
        debug::Warning( "Frame generation: prepare failed, code={}", r );
    }

    frameID++;
}

#else

struct RTGL1::FrameGeneration::Functions
{
};

RTGL1::FrameGeneration::FrameGeneration( VkDevice                          _device,
                                         std::shared_ptr< PhysicalDevice > _physDevice,
                                         std::shared_ptr< Queues >         _queues )
    : device( _device ), physDevice( std::move( _physDevice ) ), queues( std::move( _queues ) )
{
}
RTGL1::FrameGeneration::~FrameGeneration() = default;
bool     RTGL1::FrameGeneration::IsAvailable() const { return false; }
bool     RTGL1::FrameGeneration::IsProxy( VkSwapchainKHR ) const { return false; }
VkResult RTGL1::FrameGeneration::CreateProxySwapchain( const VkSwapchainCreateInfoKHR&, VkSwapchainKHR, VkSwapchainKHR* ) { return VK_ERROR_FEATURE_NOT_PRESENT; }
void     RTGL1::FrameGeneration::DestroyProxySwapchain() {}
VkResult RTGL1::FrameGeneration::GetSwapchainImages( VkSwapchainKHR, uint32_t*, VkImage* ) { return VK_ERROR_FEATURE_NOT_PRESENT; }
VkResult RTGL1::FrameGeneration::AcquireNextImage( VkSwapchainKHR, uint64_t, VkSemaphore, uint32_t* ) { return VK_ERROR_FEATURE_NOT_PRESENT; }
VkResult RTGL1::FrameGeneration::QueuePresent( VkQueue, const VkPresentInfoKHR* ) { return VK_ERROR_FEATURE_NOT_PRESENT; }
void     RTGL1::FrameGeneration::OnSwapchainCreate( const Swapchain* ) {}
void     RTGL1::FrameGeneration::OnSwapchainDestroy() {}
void     RTGL1::FrameGeneration::CopyHudless( VkCommandBuffer, VkImage, VkExtent2D ) {}
void     RTGL1::FrameGeneration::Prepare( VkCommandBuffer, uint32_t, const std::shared_ptr< Framebuffers >&, const ResolutionState&, const PrepareInfo& ) {}
void     RTGL1::FrameGeneration::CreateHudless( VkFormat, VkExtent2D ) {}
void     RTGL1::FrameGeneration::DestroyHudless() {}
uint64_t RTGL1::FrameGeneration::GetPresentCount() const { return 0; }

#endif

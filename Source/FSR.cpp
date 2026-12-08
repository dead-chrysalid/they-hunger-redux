// Copyright (c) 2022 Sultim Tsyrendashiev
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

#include "FSR.h"

#include "RenderResolutionHelper.h"
#include "RgException.h"

#include <cmath>
#include <vector>

#ifdef RG_USE_AMD_FSR

#if !defined( _WIN32 )
#error "FidelityFX SDK runtime loading is implemented for Windows only"
#endif

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

#include <ffx_api.h>
#include <ffx_api_types.h>
#include <ffx_upscale.h>
#include <vk/ffx_api_vk.h>

namespace
{
// Half-Life / Quake units, see QUAKEUNIT_IN_METERS in the engine
constexpr float VIEW_SPACE_TO_METERS = 0.025f;

constexpr RTGL1::FramebufferImageIndex OUTPUT_IMAGE_INDEX = RTGL1::FB_IMAGE_INDEX_UPSCALED_PONG;

constexpr wchar_t LOADER_DLL[] = L"amd_fidelityfx_loader_vk.dll";

std::string Narrow( const wchar_t* w )
{
    if( !w )
    {
        return {};
    }
    int n = WideCharToMultiByte( CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr );
    if( n <= 1 )
    {
        return {};
    }
    std::string s( size_t( n - 1 ), '\0' );
    WideCharToMultiByte( CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr );
    return s;
}

void OnFfxMessage( uint32_t type, const wchar_t* message )
{
    if( type == FFX_API_MESSAGE_TYPE_ERROR )
    {
        RTGL1::debug::Error( "FSR: {}", Narrow( message ) );
    }
    else
    {
        RTGL1::debug::Warning( "FSR: {}", Narrow( message ) );
    }
}

// Directory of the module containing this code (RayTracedGL1.dll)
std::wstring ThisModuleDirectory()
{
    HMODULE self = nullptr;
    if( !GetModuleHandleExW( GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                 GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                             reinterpret_cast< LPCWSTR >( &ThisModuleDirectory ),
                             &self ) )
    {
        return {};
    }
    wchar_t path[ MAX_PATH ] = {};
    DWORD   len              = GetModuleFileNameW( self, path, MAX_PATH );
    if( len == 0 || len >= MAX_PATH )
    {
        return {};
    }
    std::wstring dir( path, len );
    size_t       slash = dir.find_last_of( L"\\/" );
    return slash == std::wstring::npos ? std::wstring{} : dir.substr( 0, slash + 1 );
}

float Halton( int32_t index, int32_t base )
{
    float f = 1.0f, result = 0.0f;
    for( int32_t i = index; i > 0; )
    {
        f /= float( base );
        result += f * float( i % base );
        i = int32_t( std::floor( float( i ) / float( base ) ) );
    }
    return result;
}
}

struct RTGL1::FSR::Loader
{
    HMODULE              module         = nullptr;
    PfnFfxCreateContext  CreateContext  = nullptr;
    PfnFfxDestroyContext DestroyContext = nullptr;
    PfnFfxConfigure      Configure      = nullptr;
    PfnFfxQuery          Query          = nullptr;
    PfnFfxDispatch       Dispatch       = nullptr;

    Loader()
    {
        // Load from the renderer's own directory first, so a foreign copy elsewhere
        // on the search path (e.g. an injector) is never picked up by accident.
        std::wstring dir = ThisModuleDirectory();
        if( !dir.empty() )
        {
            module = LoadLibraryExW(
                ( dir + LOADER_DLL ).c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH );
        }
        if( !module )
        {
            module = LoadLibraryW( LOADER_DLL );
        }
        if( !module )
        {
            debug::Warning( "FSR: {} not found, AMD FSR is unavailable", Narrow( LOADER_DLL ) );
            return;
        }

        CreateContext  = reinterpret_cast< PfnFfxCreateContext >( GetProcAddress( module, "ffxCreateContext" ) );
        DestroyContext = reinterpret_cast< PfnFfxDestroyContext >( GetProcAddress( module, "ffxDestroyContext" ) );
        Configure      = reinterpret_cast< PfnFfxConfigure >( GetProcAddress( module, "ffxConfigure" ) );
        Query          = reinterpret_cast< PfnFfxQuery >( GetProcAddress( module, "ffxQuery" ) );
        Dispatch       = reinterpret_cast< PfnFfxDispatch >( GetProcAddress( module, "ffxDispatch" ) );

        if( !Valid() )
        {
            debug::Warning( "FSR: {} has missing exports", Narrow( LOADER_DLL ) );
            FreeLibrary( module );
            module = nullptr;
        }
    }

    ~Loader()
    {
        if( module )
        {
            FreeLibrary( module );
        }
    }

    bool Valid() const
    {
        return module && CreateContext && DestroyContext && Configure && Query && Dispatch;
    }
};

RTGL1::FSR::FSR( VkDevice _device, VkPhysicalDevice _physDevice )
    : device( _device ), physDevice( _physDevice ), loader( std::make_unique< Loader >() )
{
    if( !loader->Valid() )
    {
        return;
    }

    ffxConfigureDescGlobalDebug debugDesc = {
        .header     = { .type = FFX_API_CONFIGURE_DESC_TYPE_GLOBALDEBUG },
        .effectId   = 0,
        .fpMessage  = &OnFfxMessage,
        .debugLevel = FFX_API_CONFIGURE_GLOBALDEBUG_LEVEL_WARNINGS,
    };
    loader->Configure( nullptr, &debugDesc.header );

    // Log every upscaler version the loader / driver offers
    VkDeviceContext devCtx = {
        .vkDevice         = device,
        .vkPhysicalDevice = physDevice,
        .vkDeviceProcAddr = vkGetDeviceProcAddr,
    };

    uint64_t                versionCount = 0;
    ffxQueryDescGetVersions versionsDesc = {
        .header         = { .type = FFX_API_QUERY_DESC_TYPE_GET_VERSIONS },
        .createDescType = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE,
        .device         = &devCtx,
        .outputCount    = &versionCount,
    };
    if( loader->Query( nullptr, &versionsDesc.header ) == FFX_API_RETURN_OK && versionCount > 0 )
    {
        std::vector< uint64_t >    ids( versionCount );
        std::vector< const char* > names( versionCount );
        versionsDesc.versionIds   = ids.data();
        versionsDesc.versionNames = names.data();
        if( loader->Query( nullptr, &versionsDesc.header ) == FFX_API_RETURN_OK )
        {
            for( uint64_t i = 0; i < versionCount; i++ )
            {
                debug::Info( "FSR: available upscaler: {}", names[ i ] ? names[ i ] : "?" );
            }
        }
    }
    else
    {
        debug::Warning( "FSR: no upscaler providers reported for this device" );
    }
}

RTGL1::FSR::~FSR()
{
    DestroyContext();
}

bool RTGL1::FSR::IsAvailable() const
{
    return loader && loader->Valid();
}

void RTGL1::FSR::DestroyContext()
{
    if( context && loader && loader->Valid() )
    {
        loader->DestroyContext( &context, nullptr );
    }
    context = nullptr;
}

void RTGL1::FSR::OnFramebuffersSizeChange( const ResolutionState& resolutionState )
{
    DestroyContext();
    providerName.clear();

    if( !IsAvailable() )
    {
        return;
    }

    ffxCreateBackendVKDesc backendDesc = {
        .header        = { .type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_VK },
        .deviceContext = {
            .vkDevice         = device,
            .vkPhysicalDevice = physDevice,
            .vkDeviceProcAddr = vkGetDeviceProcAddr,
        },
    };

    ffxCreateContextDescUpscaleVersion versionDesc = {
        .header  = { .type  = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE_VERSION,
                     .pNext = &backendDesc.header },
        .version = FFX_UPSCALER_VERSION,
    };

    ffxCreateContextDescUpscale createDesc = {
        .header         = { .type  = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE,
                            .pNext = &versionDesc.header },
        // input color is linear, tonemapped LDR; depth is standard [0..1]; motion vectors
        // are at render resolution in UV space, without jitter
        .flags          = 0,
        .maxRenderSize  = { resolutionState.renderWidth, resolutionState.renderHeight },
        .maxUpscaleSize = { resolutionState.upscaledWidth, resolutionState.upscaledHeight },
        .fpMessage      = &OnFfxMessage,
    };

    ffxReturnCode_t r = loader->CreateContext( &context, &createDesc.header, nullptr );
    if( r != FFX_API_RETURN_OK || !context )
    {
        context = nullptr;
        debug::Error( "FSR: context creation failed, code={}", r );
        throw RgException( RG_RESULT_GRAPHICS_API_ERROR, "Can't initialize AMD FSR" );
    }

    ffxQueryGetProviderVersion providerDesc = {
        .header = { .type = FFX_API_QUERY_DESC_TYPE_GET_PROVIDER_VERSION },
    };
    if( loader->Query( &context, &providerDesc.header ) == FFX_API_RETURN_OK &&
        providerDesc.versionName )
    {
        providerName = providerDesc.versionName;
    }
    else
    {
        providerName = "AMD FSR";
    }

    debug::Info( "FSR: using {} ({}x{} -> {}x{})",
                 providerName,
                 resolutionState.renderWidth,
                 resolutionState.renderHeight,
                 resolutionState.upscaledWidth,
                 resolutionState.upscaledHeight );
}

namespace
{
FfxApiResource ToFfxResource( RTGL1::FramebufferImageIndex  fbImage,
                              uint32_t                      frameIndex,
                              const RTGL1::Framebuffers&    framebuffers,
                              const RTGL1::ResolutionState& resolutionState )
{
    auto [ image, view, format, sz ] =
        framebuffers.GetImageHandles( fbImage, frameIndex, resolutionState );

    // Mirrors the VkImageCreateInfo used in Framebuffers::CreateImages
    FfxApiResourceDescription desc = {};
    desc.type     = FFX_API_RESOURCE_TYPE_TEXTURE2D;
    desc.format   = ffxApiGetSurfaceFormatVK( format );
    desc.width    = sz.width;
    desc.height   = sz.height;
    desc.depth    = 1;
    desc.mipCount = 1;
    desc.flags    = FFX_API_RESOURCE_FLAGS_NONE;
    desc.usage    = FFX_API_RESOURCE_USAGE_READ_ONLY | FFX_API_RESOURCE_USAGE_UAV;

    return ffxApiGetResourceVK( image,
                                desc,
                                fbImage == OUTPUT_IMAGE_INDEX ? FFX_API_RESOURCE_STATE_UNORDERED_ACCESS
                                                              : FFX_API_RESOURCE_STATE_COMPUTE_READ );
}

template< size_t N >
void InsertBarriers( VkCommandBuffer      cmd,
                     uint32_t             frameIndex,
                     RTGL1::Framebuffers& framebuffers,
                     const RTGL1::FramebufferImageIndex ( &inputsAndOutput )[ N ],
                     bool isBackwards )
{
    VkImageMemoryBarrier2 barriers[ N ];

    for( size_t i = 0; i < N; i++ )
    {
        const bool isOutput = inputsAndOutput[ i ] == OUTPUT_IMAGE_INDEX;

        barriers[ i ] = {
            .sType               = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
            .srcStageMask        = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
            .srcAccessMask       = VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_SHADER_READ_BIT |
                                   VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT,
            .dstStageMask        = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
            .dstAccessMask       = isOutput ? VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_SHADER_READ_BIT
                                            : VK_ACCESS_2_SHADER_READ_BIT,
            .oldLayout           = VK_IMAGE_LAYOUT_GENERAL,
            .newLayout           = isOutput ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image               = framebuffers.GetImage( inputsAndOutput[ i ], frameIndex ),
            .subresourceRange    = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
        };

        if( isBackwards )
        {
            auto& b = barriers[ i ];
            b.srcStageMask  = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
            b.srcAccessMask = VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_SHADER_READ_BIT;
            b.dstStageMask  = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
            b.dstAccessMask = VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_SHADER_READ_BIT |
                              VK_ACCESS_2_TRANSFER_READ_BIT;
            std::swap( b.oldLayout, b.newLayout );
        }
    }

    VkDependencyInfoKHR dependencyInfo = {
        .sType                   = VK_STRUCTURE_TYPE_DEPENDENCY_INFO_KHR,
        .imageMemoryBarrierCount = uint32_t( N ),
        .pImageMemoryBarriers    = barriers,
    };

    RTGL1::svkCmdPipelineBarrier2KHR( cmd, &dependencyInfo );
}
}

RTGL1::FramebufferImageIndex RTGL1::FSR::Apply( VkCommandBuffer                        cmd,
                                                uint32_t                               frameIndex,
                                                const std::shared_ptr< Framebuffers >& framebuffers,
                                                const RenderResolutionHelper& renderResolution,
                                                RgFloat2D                     jitterOffset,
                                                double                        timeDelta,
                                                float                         nearPlane,
                                                float                         farPlane,
                                                float                         fovVerticalRad,
                                                bool                          resetAccumulation )
{
    assert( nearPlane > 0.0f && nearPlane < farPlane );

    if( !context )
    {
        return FramebufferImageIndex::FB_IMAGE_INDEX_FINAL;
    }

    using FI = FramebufferImageIndex;

    const FI rs[] = {
        FI::FB_IMAGE_INDEX_FINAL,      FI::FB_IMAGE_INDEX_DEPTH_NDC, FI::FB_IMAGE_INDEX_MOTION_DLSS,
        FI::FB_IMAGE_INDEX_REACTIVITY, OUTPUT_IMAGE_INDEX,
    };
    InsertBarriers( cmd, frameIndex, *framebuffers, rs, false );

    const ResolutionState& res = renderResolution.GetResolutionState();

    ffxDispatchDescUpscale info = {
        .header                     = { .type = FFX_API_DISPATCH_DESC_TYPE_UPSCALE },
        .commandList                = cmd,
        .color                      = ToFfxResource( FI::FB_IMAGE_INDEX_FINAL, frameIndex, *framebuffers, res ),
        .depth                      = ToFfxResource( FI::FB_IMAGE_INDEX_DEPTH_NDC, frameIndex, *framebuffers, res ),
        .motionVectors              = ToFfxResource( FI::FB_IMAGE_INDEX_MOTION_DLSS, frameIndex, *framebuffers, res ),
        .exposure                   = {},
        .reactive                   = ToFfxResource( FI::FB_IMAGE_INDEX_REACTIVITY, frameIndex, *framebuffers, res ),
        .transparencyAndComposition = {},
        .output                     = ToFfxResource( OUTPUT_IMAGE_INDEX, frameIndex, *framebuffers, res ),
        .jitterOffset               = { -jitterOffset.data[ 0 ], -jitterOffset.data[ 1 ] },
        .motionVectorScale          = { float( res.renderWidth ), float( res.renderHeight ) },
        .renderSize                 = { res.renderWidth, res.renderHeight },
        .upscaleSize                = { res.upscaledWidth, res.upscaledHeight },
        .enableSharpening           = renderResolution.IsCASInsideFSR(),
        .sharpness                  = renderResolution.GetSharpeningIntensity(),
        .frameTimeDelta             = float( timeDelta * 1000.0 ),
        .preExposure                = 1.0f,
        .reset                      = resetAccumulation,
        .cameraNear                 = nearPlane,
        .cameraFar                  = farPlane,
        .cameraFovAngleVertical     = fovVerticalRad,
        .viewSpaceToMetersFactor    = VIEW_SPACE_TO_METERS,
        .flags                      = 0,
    };

    ffxReturnCode_t r = loader->Dispatch( &context, &info.header );
    if( r != FFX_API_RETURN_OK )
    {
        debug::Error( "FSR: dispatch failed, code={}", r );
    }

    InsertBarriers( cmd, frameIndex, *framebuffers, rs, true );

    return r == FFX_API_RETURN_OK ? OUTPUT_IMAGE_INDEX : FI::FB_IMAGE_INDEX_FINAL;
}

RgFloat2D RTGL1::FSR::GetJitter( const ResolutionState& resolutionState, uint32_t frameId )
{
    const float ratio =
        float( resolutionState.upscaledWidth ) / float( std::max( 1u, resolutionState.renderWidth ) );
    const int32_t phaseCount = std::max( 1, int32_t( 8.0f * ratio * ratio ) );
    const int32_t index      = int32_t( frameId % uint32_t( phaseCount ) ) + 1;

    return RgFloat2D{ Halton( index, 2 ) - 0.5f, Halton( index, 3 ) - 0.5f };
}

#else

struct RTGL1::FSR::Loader
{
};

RTGL1::FSR::FSR( VkDevice _device, VkPhysicalDevice _physDevice )
    : device( _device ), physDevice( _physDevice )
{
}

RTGL1::FSR::~FSR() = default;

void RTGL1::FSR::DestroyContext() {}

void RTGL1::FSR::OnFramebuffersSizeChange( const ResolutionState& ) {}

RTGL1::FramebufferImageIndex RTGL1::FSR::Apply( VkCommandBuffer,
                                                uint32_t,
                                                const std::shared_ptr< Framebuffers >&,
                                                const RenderResolutionHelper&,
                                                RgFloat2D,
                                                double,
                                                float,
                                                float,
                                                float,
                                                bool )
{
    return FramebufferImageIndex::FB_IMAGE_INDEX_FINAL;
}

RgFloat2D RTGL1::FSR::GetJitter( const ResolutionState&, uint32_t )
{
    return RgFloat2D{ 0, 0 };
}

bool RTGL1::FSR::IsAvailable() const
{
    return false;
}

#endif

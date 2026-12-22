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

#include "NrdDenoiser.h"

#include "CmdLabel.h"
#include "Generated/ShaderCommonC.h"
#include "Utils.h"

#include <cstring>

#ifdef RG_USE_NVIDIA_NRD

#include <NRD.h>
#include <NRI.h>
#include <Extensions/NRIHelper.h>
#include <Extensions/NRIWrapperVK.h>

#include <NRDIntegration.hpp>

namespace
{
constexpr nrd::Identifier RELAX_ID = 0;

void FlipClipY( float* dst, const float* src )
{
    // NRD expects D3D-style clip space (y up); RTGL1 projection is Vulkan-style
    memcpy( dst, src, 16 * sizeof( float ) );
    dst[ 1 ] = -dst[ 1 ];
    dst[ 5 ] = -dst[ 5 ];
    dst[ 9 ] = -dst[ 9 ];
    dst[ 13 ] = -dst[ 13 ];
}
}

void NRI_CALL OnNriMessage( nri::Message type, const char* file, uint32_t line, const char* message, void* )
{
    // note: "ERROR" can't be named here, wingdi.h defines it
    if( type == nri::Message::INFO )
    {
        RTGL1::debug::Info( "NRI: {}", message ? message : "" );
    }
    else if( type == nri::Message::WARNING )
    {
        RTGL1::debug::Warning( "NRI: {}", message ? message : "" );
    }
    else
    {
        // not debug::Error: the host treats renderer errors as fatal, while a failed
        // NRD initialization only falls back to SVGF
        RTGL1::debug::Warning( "NRI error: {} ({}:{})", message ? message : "", file ? file : "", line );
    }
}

struct RTGL1::NrdDenoiser::Impl
{
    nrd::Integration integration;
    bool             valid = false;
    float            jitterPrev[ 2 ] = {};
};

#else

struct RTGL1::NrdDenoiser::Impl
{
};

#endif

RTGL1::NrdDenoiser::NrdDenoiser( VulkanContext                   _vk,
                                 std::shared_ptr< Framebuffers > _framebuffers,
                                 const ShaderManager&            shaderManager,
                                 const GlobalUniform&            uniform )
    : vk( std::move( _vk ) ), framebuffers( std::move( _framebuffers ) )
{
#ifdef RG_USE_NVIDIA_NRD
    impl = std::make_unique< Impl >();

    VkDescriptorSetLayout setLayouts[] = {
        framebuffers->GetDescSetLayout(),
        uniform.GetDescSetLayout(),
    };
    VkPipelineLayoutCreateInfo layoutInfo = {
        .sType          = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount = uint32_t( std::size( setLayouts ) ),
        .pSetLayouts    = setLayouts,
    };
    VkResult r = vkCreatePipelineLayout( vk.device, &layoutInfo, nullptr, &pipelineLayout );
    VK_CHECKERROR( r );
    SET_DEBUG_NAME( vk.device, pipelineLayout, VK_OBJECT_TYPE_PIPELINE_LAYOUT, "NRD pipeline layout" );

    CreatePipelines( &shaderManager );
#endif
}

RTGL1::NrdDenoiser::~NrdDenoiser()
{
#ifdef RG_USE_NVIDIA_NRD
    if( impl )
    {
        vkDeviceWaitIdle( vk.device );
        impl->integration.Destroy();
    }
    DestroyPipelines();
    if( pipelineLayout != VK_NULL_HANDLE )
    {
        vkDestroyPipelineLayout( vk.device, pipelineLayout, nullptr );
    }
#endif
}

bool RTGL1::NrdDenoiser::IsAvailable() const
{
#ifdef RG_USE_NVIDIA_NRD
    return !failed;
#else
    return false;
#endif
}

void RTGL1::NrdDenoiser::OnShaderReload( const ShaderManager* shaderManager )
{
    DestroyPipelines();
    CreatePipelines( shaderManager );
}

void RTGL1::NrdDenoiser::CreatePipelines( const ShaderManager* shaderManager )
{
#ifdef RG_USE_NVIDIA_NRD
    auto make = [ & ]( const char* shader, const char* name, VkPipeline* out ) {
        VkComputePipelineCreateInfo info = {
            .sType  = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
            .stage  = shaderManager->GetStageInfo( shader ),
            .layout = pipelineLayout,
        };
        VkResult r = vkCreateComputePipelines( vk.device, VK_NULL_HANDLE, 1, &info, nullptr, out );
        VK_CHECKERROR( r );
        SET_DEBUG_NAME( vk.device, *out, VK_OBJECT_TYPE_PIPELINE, name );
    };
    make( "CNrdPrepare", "NRD prepare pipeline", &prepare );
    make( "CNrdComposite", "NRD composite pipeline", &composite );
#endif
}

void RTGL1::NrdDenoiser::DestroyPipelines()
{
    for( VkPipeline* p : { &prepare, &composite } )
    {
        if( *p != VK_NULL_HANDLE )
        {
            vkDestroyPipeline( vk.device, *p, nullptr );
            *p = VK_NULL_HANDLE;
        }
    }
}

void RTGL1::NrdDenoiser::OnFramebuffersSizeChange( const ResolutionState& resolutionState )
{
    // recreated lazily on the next Denoise, when the device is known to be idle-able
    if( resolutionState.renderWidth != width || resolutionState.renderHeight != height )
    {
        width  = resolutionState.renderWidth;
        height = resolutionState.renderHeight;
#ifdef RG_USE_NVIDIA_NRD
        if( impl )
        {
            impl->valid = false;
        }
#endif
    }
}

bool RTGL1::NrdDenoiser::RecreateIntegration( uint32_t w, uint32_t h )
{
#ifdef RG_USE_NVIDIA_NRD
    const nrd::LibraryDesc* lib = nrd::GetLibraryDesc();

    std::vector< const char* > instExts, devExts;
    for( const auto& e : vk.instanceExtensions )
    {
        instExts.push_back( e.c_str() );
    }
    for( const auto& e : vk.deviceExtensions )
    {
        // NRD is compute-only: hide ray tracing / swapchain extensions, otherwise NRI
        // expects their companion extensions (e.g. ray tracing maintenance) to be enabled
        if( e.find( "ray_tracing" ) != std::string::npos ||
            e.find( "acceleration_structure" ) != std::string::npos ||
            e.find( "swapchain" ) != std::string::npos ||
            e.find( "deferred_host_operations" ) != std::string::npos ||
            e.find( "pipeline_library" ) != std::string::npos )
        {
            continue;
        }
        devExts.push_back( e.c_str() );
    }

    nri::QueueFamilyVKDesc families[] = {
        { .queueNum = 1, .queueType = nri::QueueType::GRAPHICS, .familyIndex = vk.graphicsFamily },
    };

    nri::DeviceCreationVKDesc deviceDesc = {};
    deviceDesc.callbackInterface.MessageCallback = &OnNriMessage;
    deviceDesc.vkBindingOffsets = {
        .sRegister = lib->spirvBindingOffsets.samplerOffset,
        .tRegister = lib->spirvBindingOffsets.textureOffset,
        .bRegister = lib->spirvBindingOffsets.constantBufferOffset,
        .uRegister = lib->spirvBindingOffsets.storageTextureAndBufferOffset,
    };
    deviceDesc.vkExtensions = {
        .instanceExtensions   = instExts.data(),
        .instanceExtensionNum = uint32_t( instExts.size() ),
        .deviceExtensions     = devExts.data(),
        .deviceExtensionNum   = uint32_t( devExts.size() ),
    };
    deviceDesc.vkInstance       = vk.instance;
    deviceDesc.vkDevice         = vk.device;
    deviceDesc.vkPhysicalDevice = vk.physicalDevice;
    deviceDesc.queueFamilies    = families;
    deviceDesc.queueFamilyNum   = uint32_t( std::size( families ) );
    deviceDesc.minorVersion     = uint8_t( vk.apiMinorVersion );

    const nrd::DenoiserDesc denoisers[] = {
        { RELAX_ID, nrd::Denoiser::RELAX_DIFFUSE_SPECULAR },
    };
    nrd::InstanceCreationDesc instanceDesc = {};
    instanceDesc.denoisers                 = denoisers;
    instanceDesc.denoisersNum              = uint32_t( std::size( denoisers ) );

    nrd::IntegrationCreationDesc integrationDesc = {};
    strcpy( integrationDesc.name, "RTGL1 NRD" );
    integrationDesc.resourceWidth                        = uint16_t( w );
    integrationDesc.resourceHeight                       = uint16_t( h );
    integrationDesc.queuedFrameNum                       = MAX_FRAMES_IN_FLIGHT;
    integrationDesc.enableWholeLifetimeDescriptorCaching = false;
    // NRI's DeviceWaitIdle on a wrapped device is avoided; the caller waits instead
    integrationDesc.autoWaitForIdle                      = false;

    vkDeviceWaitIdle( vk.device );
    if( impl->integration.RecreateVK( integrationDesc, instanceDesc, deviceDesc ) !=
        nrd::Result::SUCCESS )
    {
        debug::Warning( "NRD: integration creation failed; falling back to SVGF" );
        impl->integration.Destroy();
        return false;
    }

    debug::Info( "NRD: {}.{}.{} ReLAX diffuse+specular at {}x{}",
                 lib->versionMajor,
                 lib->versionMinor,
                 lib->versionBuild,
                 w,
                 h );
    return true;
#else
    return false;
#endif
}

void RTGL1::NrdDenoiser::Denoise( VkCommandBuffer                               cmd,
                                  uint32_t                                      frameIndex,
                                  const std::shared_ptr< const GlobalUniform >& uniform,
                                  const ResolutionState&                        resolution,
                                  const DenoiseInfo&                            info )
{
#ifdef RG_USE_NVIDIA_NRD
    using FI = FramebufferImageIndex;

    if( failed )
    {
        return;
    }
    if( !impl->valid )
    {
        if( !RecreateIntegration( resolution.renderWidth, resolution.renderHeight ) )
        {
            failed = true;
            return;
        }
        width        = resolution.renderWidth;
        height       = resolution.renderHeight;
        impl->valid  = true;
        needsRestart = true;
    }

    const ShGlobalUniform* gu = uniform->GetData();

    const uint32_t wgX = Utils::GetWorkGroupCount( gu->renderWidth, COMPUTE_SVGF_TEMPORAL_GROUP_SIZE_X );
    const uint32_t wgY = Utils::GetWorkGroupCount( gu->renderHeight, COMPUTE_SVGF_TEMPORAL_GROUP_SIZE_X );

    auto bindOurSets = [ & ]() {
        VkDescriptorSet sets[] = {
            framebuffers->GetDescSet( frameIndex ),
            uniform->GetDescSet( frameIndex ),
        };
        vkCmdBindDescriptorSets( cmd,
                                 VK_PIPELINE_BIND_POINT_COMPUTE,
                                 pipelineLayout,
                                 0,
                                 uint32_t( std::size( sets ) ),
                                 sets,
                                 0,
                                 nullptr );
    };

    // 1. path tracer output -> NRD inputs
    {
        CmdLabel label( cmd, "NRD prepare" );

        FI fs[] = {
            FI::FB_IMAGE_INDEX_MOTION,
            FI::FB_IMAGE_INDEX_DEPTH_WORLD,
            FI::FB_IMAGE_INDEX_NORMAL,
            FI::FB_IMAGE_INDEX_METALLIC_ROUGHNESS,
            FI::FB_IMAGE_INDEX_VIEW_DIRECTION,
            FI::FB_IMAGE_INDEX_UNFILTERED_DIRECT,
            FI::FB_IMAGE_INDEX_UNFILTERED_SPECULAR,
            FI::FB_IMAGE_INDEX_UNFILTERED_INDIR,
            FI::FB_IMAGE_INDEX_INDIR_HIT_DIST,
        };
        framebuffers->BarrierMultiple( cmd, frameIndex, fs );

        bindOurSets();
        vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_COMPUTE, prepare );
        vkCmdDispatch( cmd, wgX, wgY, 1 );
    }

    // 2. ReLAX
    {
        CmdLabel label( cmd, "NRD ReLAX" );

        nrd::Integration& nrdi = impl->integration;
        nrdi.NewFrame();

        nrd::CommonSettings common = {};
        FlipClipY( common.viewToClipMatrix, gu->projection );
        FlipClipY( common.viewToClipMatrixPrev, gu->projectionPrev );
        memcpy( common.worldToViewMatrix, gu->view, sizeof( common.worldToViewMatrix ) );
        memcpy( common.worldToViewMatrixPrev, gu->viewPrev, sizeof( common.worldToViewMatrixPrev ) );
        common.motionVectorScale[ 0 ] = 1.0f;
        common.motionVectorScale[ 1 ] = 1.0f;
        common.motionVectorScale[ 2 ] = 0.0f;
        common.cameraJitter[ 0 ]      = gu->jitterX;
        common.cameraJitter[ 1 ]      = gu->jitterY;
        common.cameraJitterPrev[ 0 ]  = impl->jitterPrev[ 0 ];
        common.cameraJitterPrev[ 1 ]  = impl->jitterPrev[ 1 ];
        common.resourceSize[ 0 ] = common.resourceSizePrev[ 0 ] = uint16_t( width );
        common.resourceSize[ 1 ] = common.resourceSizePrev[ 1 ] = uint16_t( height );
        common.rectSize[ 0 ] = common.rectSizePrev[ 0 ] = uint16_t( gu->renderWidth );
        common.rectSize[ 1 ] = common.rectSizePrev[ 1 ] = uint16_t( gu->renderHeight );
        common.timeDeltaBetweenFrames = info.timeDeltaMs;
        common.denoisingRange         = MAX_RAY_LENGTH;
        common.frameIndex             = nrdFrame++;
        common.accumulationMode       = ( info.resetHistory || needsRestart )
                                            ? nrd::AccumulationMode::CLEAR_AND_RESTART
                                            : nrd::AccumulationMode::CONTINUE;
        common.isMotionVectorInWorldSpace = false;
        nrdi.SetCommonSettings( common );

        impl->jitterPrev[ 0 ] = gu->jitterX;
        impl->jitterPrev[ 1 ] = gu->jitterY;
        needsRestart          = false;

        nrd::RelaxSettings relax = {};
        relax.enableAntiFirefly  = true;
        // glossy reflections lag behind under camera translation with the default 30 frames
        relax.specularMaxAccumulatedFrameNum     = 12;
        relax.specularMaxFastAccumulatedFrameNum = 3;
        nrdi.SetDenoiserSettings( RELAX_ID, &relax );

        nrd::ResourceSnapshot snapshot = {};
        snapshot.restoreInitialState   = true;

        auto add = [ & ]( nrd::ResourceType slot, FI fb ) {
            auto [ image, view, format, size ] = framebuffers->GetImageHandles( fb, frameIndex, resolution );

            nrd::Resource res = {};
            res.vk.image      = reinterpret_cast< VKNonDispatchableHandle >( image );
            res.vk.format     = VKEnum( format );
            res.state         = {
                        .access = nri::AccessBits::SHADER_RESOURCE_STORAGE,
                        .layout = nri::Layout::GENERAL,
                        .stages = nri::StageBits::ALL,
            };
            snapshot.SetResource( slot, res );
        };
        add( nrd::ResourceType::IN_MV, FI::FB_IMAGE_INDEX_NRD_MOTION );
        add( nrd::ResourceType::IN_NORMAL_ROUGHNESS, FI::FB_IMAGE_INDEX_NRD_NORMAL_ROUGHNESS );
        add( nrd::ResourceType::IN_VIEWZ, FI::FB_IMAGE_INDEX_NRD_VIEW_Z );
        add( nrd::ResourceType::IN_DIFF_RADIANCE_HITDIST, FI::FB_IMAGE_INDEX_NRD_DIFF_IN );
        add( nrd::ResourceType::IN_SPEC_RADIANCE_HITDIST, FI::FB_IMAGE_INDEX_NRD_SPEC_IN );
        add( nrd::ResourceType::OUT_DIFF_RADIANCE_HITDIST, FI::FB_IMAGE_INDEX_NRD_DIFF_OUT );
        add( nrd::ResourceType::OUT_SPEC_RADIANCE_HITDIST, FI::FB_IMAGE_INDEX_NRD_SPEC_OUT );

        const nri::CommandBufferVKDesc cmdDesc = {
            .vkCommandBuffer = cmd,
            .queueType       = nri::QueueType::GRAPHICS,
        };
        nrdi.DenoiseVK( &RELAX_ID, 1, cmdDesc, snapshot );
    }

    // 3. materials -> PreFinal (NRD bound its own pipeline and sets)
    {
        CmdLabel label( cmd, "NRD composite" );

        FI fs[] = {
            FI::FB_IMAGE_INDEX_NRD_DIFF_OUT,
            FI::FB_IMAGE_INDEX_NRD_SPEC_OUT,
        };
        framebuffers->BarrierMultiple( cmd, frameIndex, fs );

        bindOurSets();
        vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_COMPUTE, composite );
        vkCmdDispatch( cmd, wgX, wgY, 1 );
    }
#endif
}

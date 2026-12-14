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

#include "HybridComposite.h"

#include "CmdLabel.h"
#include "Generated/ShaderCommonC.h"
#include "Utils.h"

RTGL1::HybridComposite::HybridComposite( VkDevice                        _device,
                                         std::shared_ptr< Framebuffers > _framebuffers,
                                         std::shared_ptr< Lightmap >     _lightmap,
                                         const ShaderManager&            shaderManager,
                                         const GlobalUniform&            uniform )
    : device( _device ), framebuffers( std::move( _framebuffers ) ), lightmap( std::move( _lightmap ) )
{
    VkDescriptorSetLayout setLayouts[] = {
        framebuffers->GetDescSetLayout(),
        uniform.GetDescSetLayout(),
        lightmap->GetDescSetLayout(),
    };

    VkPipelineLayoutCreateInfo layoutInfo = {
        .sType          = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount = uint32_t( std::size( setLayouts ) ),
        .pSetLayouts    = setLayouts,
    };
    VkResult r = vkCreatePipelineLayout( device, &layoutInfo, nullptr, &pipelineLayout );
    VK_CHECKERROR( r );
    SET_DEBUG_NAME( device, pipelineLayout, VK_OBJECT_TYPE_PIPELINE_LAYOUT, "Hybrid composite pipeline layout" );

    CreatePipelines( &shaderManager );
}

RTGL1::HybridComposite::~HybridComposite()
{
    DestroyPipelines();
    vkDestroyPipelineLayout( device, pipelineLayout, nullptr );
}

void RTGL1::HybridComposite::OnShaderReload( const ShaderManager* shaderManager )
{
    DestroyPipelines();
    CreatePipelines( shaderManager );
}

void RTGL1::HybridComposite::CreatePipelines( const ShaderManager* shaderManager )
{
    auto make = [ & ]( const char* shader, const char* name, VkPipeline* out ) {
        VkComputePipelineCreateInfo info = {
            .sType  = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
            .stage  = shaderManager->GetStageInfo( shader ),
            .layout = pipelineLayout,
        };
        VkResult r = vkCreateComputePipelines( device, VK_NULL_HANDLE, 1, &info, nullptr, out );
        VK_CHECKERROR( r );
        SET_DEBUG_NAME( device, *out, VK_OBJECT_TYPE_PIPELINE, name );
    };
    make( "CHybridTemporal", "Hybrid temporal pipeline", &temporal );
    make( "CHybridBlurH", "Hybrid blur pipeline", &blurH );
    make( "CHybridComposite", "Hybrid composite pipeline", &composite );
}

void RTGL1::HybridComposite::DestroyPipelines()
{
    for( VkPipeline* p : { &temporal, &blurH, &composite } )
    {
        if( *p != VK_NULL_HANDLE )
        {
            vkDestroyPipeline( device, *p, nullptr );
            *p = VK_NULL_HANDLE;
        }
    }
}

void RTGL1::HybridComposite::Composite( VkCommandBuffer                               cmd,
                                        uint32_t                                      frameIndex,
                                        const std::shared_ptr< const GlobalUniform >& uniform )
{
    CmdLabel label( cmd, "Hybrid composite" );

    using FI = FramebufferImageIndex;
    FI fs[] = {
        FI::FB_IMAGE_INDEX_ALBEDO,
        FI::FB_IMAGE_INDEX_THROUGHPUT,
        FI::FB_IMAGE_INDEX_METALLIC_ROUGHNESS,
        FI::FB_IMAGE_INDEX_UNFILTERED_DIRECT,
        FI::FB_IMAGE_INDEX_UNFILTERED_SPECULAR,
        FI::FB_IMAGE_INDEX_UNFILTERED_INDIR,
        FI::FB_IMAGE_INDEX_INDIR_HIT_DIST,
        FI::FB_IMAGE_INDEX_DEPTH_WORLD,
        FI::FB_IMAGE_INDEX_NORMAL,
        FI::FB_IMAGE_INDEX_NRD_DIFF_IN,
        FI::FB_IMAGE_INDEX_RESERVOIRS_INITIAL,
        FI::FB_IMAGE_INDEX_MOTION,
        FI::FB_IMAGE_INDEX_SURFACE_POSITION,
    };
    framebuffers->BarrierMultiple( cmd, frameIndex, fs );

    VkDescriptorSet sets[] = {
        framebuffers->GetDescSet( frameIndex ),
        uniform->GetDescSet( frameIndex ),
        lightmap->GetDescSet(),
    };
    vkCmdBindDescriptorSets( cmd,
                             VK_PIPELINE_BIND_POINT_COMPUTE,
                             pipelineLayout,
                             0,
                             uint32_t( std::size( sets ) ),
                             sets,
                             0,
                             nullptr );
    const ShGlobalUniform* gu  = uniform->GetData();
    const uint32_t         wgX = Utils::GetWorkGroupCount( gu->renderWidth, COMPUTE_SVGF_ATROUS_GROUP_SIZE_X );
    const uint32_t         wgY = Utils::GetWorkGroupCount( gu->renderHeight, COMPUTE_SVGF_ATROUS_GROUP_SIZE_X );

    // temporal accumulation of shadow / occlusion -> AccumHistoryLength (+ length in DiffAccumMoments);
    // in hybrid mode the SVGF images are free, and they already keep the previous frame
    vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_COMPUTE, temporal );
    vkCmdDispatch( cmd, wgX, wgY, 1 );

    {
        FI accumulated[] = { FI::FB_IMAGE_INDEX_ACCUM_HISTORY_LENGTH, FI::FB_IMAGE_INDEX_DIFF_ACCUM_MOMENTS };
        framebuffers->BarrierMultiple( cmd, frameIndex, accumulated );
    }

    // horizontal blur of shadow / occlusion -> NrdSpecIn
    vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_COMPUTE, blurH );
    vkCmdDispatch( cmd, wgX, wgY, 1 );

    {
        FI blurred[] = { FI::FB_IMAGE_INDEX_NRD_SPEC_IN };
        framebuffers->BarrierMultiple( cmd, frameIndex, blurred );
    }

    // vertical blur + materials -> PreFinal
    vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_COMPUTE, composite );
    vkCmdDispatch( cmd, wgX, wgY, 1 );
}

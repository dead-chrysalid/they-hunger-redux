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

#pragma once

#include "Common.h"
#include "Framebuffers.h"
#include "GlobalUniform.h"
#include "Lightmap.h"
#include "ShaderManager.h"

#include <memory>

namespace RTGL1
{

// Hybrid lighting: the direct pass output is already noise-free, so instead of
// a denoiser, CmHybridComposite applies materials into PreFinal directly.
class HybridComposite final : public IShaderDependency
{
public:
    HybridComposite( VkDevice                        device,
                     std::shared_ptr< Framebuffers > framebuffers,
                     std::shared_ptr< Lightmap >     lightmap,
                     const ShaderManager&            shaderManager,
                     const GlobalUniform&            uniform );
    ~HybridComposite() override;

    HybridComposite( const HybridComposite& )            = delete;
    HybridComposite& operator=( const HybridComposite& ) = delete;

    void Composite( VkCommandBuffer                               cmd,
                    uint32_t                                      frameIndex,
                    const std::shared_ptr< const GlobalUniform >& uniform );

    void OnShaderReload( const ShaderManager* shaderManager ) override;

private:
    void CreatePipelines( const ShaderManager* shaderManager );
    void DestroyPipelines();

private:
    VkDevice                        device;
    std::shared_ptr< Framebuffers > framebuffers;
    std::shared_ptr< Lightmap >     lightmap;

    VkPipelineLayout pipelineLayout = VK_NULL_HANDLE;
    VkPipeline       temporal       = VK_NULL_HANDLE;
    VkPipeline       blurH          = VK_NULL_HANDLE;
    VkPipeline       composite      = VK_NULL_HANDLE;
};

}

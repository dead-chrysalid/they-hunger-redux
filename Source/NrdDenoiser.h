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
#include "ShaderManager.h"

#include <memory>
#include <string>
#include <vector>

namespace RTGL1
{

// NVIDIA NRD ReLAX (diffuse + specular) as an alternative to SVGF.
//
// CmNrdPrepare converts path tracer output into NRD inputs (regular pixel
// space), NRD runs through its NRI integration layer wrapping our VkDevice,
// and CmNrdComposite re-applies materials into PreFinal, like the last SVGF pass.
class NrdDenoiser final : public IShaderDependency, public IFramebuffersDependency
{
public:
    struct VulkanContext
    {
        VkInstance                 instance;
        VkPhysicalDevice           physicalDevice;
        VkDevice                   device;
        uint32_t                   graphicsFamily;
        uint32_t                   computeFamily;
        uint32_t                   apiMinorVersion;
        std::vector< std::string > instanceExtensions;
        std::vector< std::string > deviceExtensions;
    };

    NrdDenoiser( VulkanContext                   vk,
                 std::shared_ptr< Framebuffers > framebuffers,
                 const ShaderManager&            shaderManager,
                 const GlobalUniform&            uniform );
    ~NrdDenoiser() override;

    NrdDenoiser( const NrdDenoiser& )            = delete;
    NrdDenoiser& operator=( const NrdDenoiser& ) = delete;

    bool IsAvailable() const;

    struct DenoiseInfo
    {
        bool  resetHistory;
        float timeDeltaMs;
    };
    void Denoise( VkCommandBuffer                               cmd,
                  uint32_t                                      frameIndex,
                  const std::shared_ptr< const GlobalUniform >& uniform,
                  const ResolutionState&                        resolution,
                  const DenoiseInfo&                            info );

    void OnShaderReload( const ShaderManager* shaderManager ) override;
    void OnFramebuffersSizeChange( const ResolutionState& resolutionState ) override;

private:
    void CreatePipelines( const ShaderManager* shaderManager );
    void DestroyPipelines();
    bool RecreateIntegration( uint32_t width, uint32_t height );

private:
    VulkanContext                   vk;
    std::shared_ptr< Framebuffers > framebuffers;

    VkPipelineLayout pipelineLayout = VK_NULL_HANDLE;
    VkPipeline       prepare        = VK_NULL_HANDLE;
    VkPipeline       composite      = VK_NULL_HANDLE;

    struct Impl;
    std::unique_ptr< Impl > impl;

    uint32_t width        = 0;
    uint32_t height       = 0;
    uint32_t nrdFrame     = 0;
    bool     needsRestart = true;
    bool     failed       = false;
};

}

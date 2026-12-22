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

#pragma once

#include <memory>
#include <string>

#include "FfxApi.h"
#include "Framebuffers.h"

namespace RTGL1
{
class RenderResolutionHelper;

// AMD FidelityFX upscaling through the FidelityFX SDK 2.x API (ffx_api).
// The signed AMD DLLs are loaded at runtime from the renderer's directory:
// amd_fidelityfx_loader_vk.dll (+ amd_fidelityfx_upscaler_vk.dll), so the renderer
// works without them; the upscaler is then reported as unavailable.
// The newest provider is selected (FSR 4 on supported GPUs, otherwise FSR 3.1).
class FSR : public IFramebuffersDependency
{
public:
    FSR( VkDevice device, VkPhysicalDevice physDevice );
    ~FSR() override;

    FSR( const FSR& other )                = delete;
    FSR( FSR&& other ) noexcept            = delete;
    FSR& operator=( const FSR& other )     = delete;
    FSR& operator=( FSR&& other ) noexcept = delete;

    void OnFramebuffersSizeChange( const ResolutionState& resolutionState ) override;

    FramebufferImageIndex Apply( VkCommandBuffer                        cmd,
                                 uint32_t                               frameIndex,
                                 const std::shared_ptr< Framebuffers >& framebuffers,
                                 const RenderResolutionHelper&          renderResolution,
                                 RgFloat2D                              jitterOffset,
                                 double                                 timeDelta,
                                 float                                  nearPlane,
                                 float                                  farPlane,
                                 float                                  fovVerticalRad,
                                 bool                                   resetAccumulation );

    // Same sequence as the SDK's jitter query (Halton 2,3 with 8*ratio^2 phases),
    // computed locally so it is valid before a context exists.
    static RgFloat2D GetJitter( const ResolutionState& resolutionState, uint32_t frameId );

    bool        IsAvailable() const;
    const char* GetProviderName() const { return providerName.c_str(); }

private:
    void DestroyContext();

private:
    VkDevice         device;
    VkPhysicalDevice physDevice;

    std::shared_ptr< FfxApi > loader;

    void*       context = nullptr;  // ffxContext
    std::string providerName;
};
}

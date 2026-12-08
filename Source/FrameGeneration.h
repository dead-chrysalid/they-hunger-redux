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
#include "FfxApi.h"
#include "Framebuffers.h"
#include "ISwapchainDependency.h"

#include <memory>

namespace RTGL1
{

class PhysicalDevice;
class Queues;
class Swapchain;

// AMD FSR frame generation (FidelityFX SDK 2.x) on Vulkan.
//
// When requested, the application swapchain is replaced by AMD's proxy swapchain,
// which owns presentation: Swapchain routes create/acquire/present through the
// functions below. Every rendered frame then provides depth, motion vectors and a
// HUD-less copy of the final image; the proxy interpolates and paces an extra
// frame between rendered frames.
class FrameGeneration : public ISwapchainDependency
{
public:
    FrameGeneration( VkDevice                          device,
                     std::shared_ptr< PhysicalDevice > physDevice,
                     std::shared_ptr< Queues >         queues );
    ~FrameGeneration() override;

    FrameGeneration( const FrameGeneration& )            = delete;
    FrameGeneration& operator=( const FrameGeneration& ) = delete;

    bool IsAvailable() const;

    // From draw params; swapchain switches to/from the proxy when this changes.
    void SetRequested( bool requested ) { isRequested = requested && IsAvailable(); }
    bool WantsProxy() const { return isRequested; }

    // --- proxy swapchain (called by Swapchain) ---
    // Creates the proxy (replacing 'replace', which may be null) or recreates it in place.
    VkResult CreateProxySwapchain( const VkSwapchainCreateInfoKHR& info,
                                   VkSwapchainKHR                  replace,
                                   VkSwapchainKHR*                 pOut );
    void     DestroyProxySwapchain();
    bool     IsProxy( VkSwapchainKHR swapchain ) const;
    VkResult GetSwapchainImages( VkSwapchainKHR swapchain, uint32_t* pCount, VkImage* pImages );
    VkResult AcquireNextImage( VkSwapchainKHR swapchain,
                               uint64_t       timeout,
                               VkSemaphore    semaphore,
                               uint32_t*      pIndex );
    VkResult QueuePresent( VkQueue queue, const VkPresentInfoKHR* pInfo );

    // --- per frame (called by VulkanDevice) ---
    bool IsActive() const { return fgContext != nullptr; }

    // Copies the final image before HUD/UI is drawn; used to keep UI out of interpolation.
    void CopyHudless( VkCommandBuffer cmd, VkImage src, VkExtent2D srcSize );

    struct PrepareInfo
    {
        bool       enableGeneration;
        bool       reset;
        RgFloat2D  jitter;
        float      timeDeltaMs;
        float      cameraNear;
        float      cameraFar;
        float      fovYRadians;
        const float* invView;  // 4x4 column-major
    };
    void Prepare( VkCommandBuffer                        cmd,
                  uint32_t                               frameIndex,
                  const std::shared_ptr< Framebuffers >& framebuffers,
                  const ResolutionState&                 resolution,
                  const PrepareInfo&                     info );

    void OnSwapchainCreate( const Swapchain* pSwapchain ) override;
    void OnSwapchainDestroy() override;

    const char* GetProviderName() const { return providerName; }
    // Number of frames presented by the proxy (rendered + generated); 0 if no proxy.
    uint64_t    GetPresentCount() const;

private:
    void CreateHudless( VkFormat format, VkExtent2D size );
    void DestroyHudless();

private:
    VkDevice                          device;
    std::shared_ptr< PhysicalDevice > physDevice;
    std::shared_ptr< Queues >         queues;
    std::shared_ptr< FfxApi >         api;

    bool isRequested = false;

    void*          swapchainContext = nullptr;  // ffxContext
    void*          fgContext        = nullptr;  // ffxContext
    VkSwapchainKHR proxy            = VK_NULL_HANDLE;

    struct Functions;
    std::unique_ptr< Functions > fn;

    VkImage        hudless       = VK_NULL_HANDLE;
    VkDeviceMemory hudlessMemory = VK_NULL_HANDLE;
    VkFormat       hudlessFormat = VK_FORMAT_UNDEFINED;
    VkExtent2D     displaySize   = {};
    bool           hudlessValid  = false;

    uint64_t    frameID      = 0;
    const char* providerName = "";
};

}

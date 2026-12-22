// Copyright (c) 2020-2021 Sultim Tsyrendashiev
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

#include <vector>
#include "Common.h"

namespace RTGL1
{

class Queues
{
public:
    explicit Queues( VkPhysicalDevice physDevice, VkSurfaceKHR surface );
    ~Queues() = default;

    Queues( const Queues& other )                  = delete;
    Queues( Queues&& other ) noexcept              = delete;
    Queues&                                operator=( const Queues& other ) = delete;
    Queues&                                operator=( Queues&& other ) noexcept = delete;

    void                                   SetDevice( VkDevice device );

    std::vector< VkDeviceQueueCreateInfo > GetDeviceQueueCreateInfos() const;

    uint32_t                               GetIndexGraphics() const;
    uint32_t                               GetIndexCompute() const;
    uint32_t                               GetIndexTransfer() const;
    VkQueue                                GetGraphics() const;
    VkQueue                                GetCompute() const;
    VkQueue                                GetTransfer() const;

    // Dedicated queues for the FidelityFX frame generation swapchain proxy.
    // Valid only if HasFrameGenerationQueues().
    struct DedicatedQueue
    {
        uint32_t family = UINT32_MAX;
        uint32_t index  = 0;
        VkQueue  queue  = VK_NULL_HANDLE;
    };
    bool                                   HasFrameGenerationQueues() const;
    const DedicatedQueue&                  GetFgPresent() const { return fgPresent; }
    const DedicatedQueue&                  GetFgImageAcquire() const { return fgImageAcquire; }
    const DedicatedQueue&                  GetFgAsyncCompute() const { return fgAsyncCompute; }

private:
    std::vector< VkQueueFamilyProperties > queueFamilyProperties;
    float                                  defaultQueuePriority;

    uint32_t                               indexGraphics;
    uint32_t                               indexCompute;
    uint32_t                               indexTransfer;

    VkQueue                                graphics;
    VkQueue                                compute;
    VkQueue                                transfer;

    DedicatedQueue                         fgPresent;
    DedicatedQueue                         fgImageAcquire;
    DedicatedQueue                         fgAsyncCompute;

    // queues requested per family and their priorities (pointers must stay valid)
    std::vector< std::vector< float > >    familyPriorities;
};

}
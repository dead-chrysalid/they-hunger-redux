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

#include <array>
#include <memory>
#include <string>
#include <vector>

namespace RTGL1
{

class PhysicalDevice;

// GPU timestamp profiling and final-image capture used by the benchmark harness.
// Always cheap: a handful of timestamps per frame. Statistics are only accumulated
// between Begin() and End(), and a capture is only performed when requested.
class Benchmark
{
public:
    enum Mark : uint32_t
    {
        MARK_FRAME_BEGIN = 0,
        MARK_SCENE_PRE,      // textures, lights
        MARK_SCENE_DYN,      // dynamic geometry: BLAS builds
        MARK_SCENE_WIND,     // grass wind + refit
        MARK_SCENE_AS,       // geometry, wind, acceleration structures
        MARK_SCENE_END,      // geometry upload, wind, acceleration structures, lights
        MARK_PRIMARY_END,    // primary rays (G-buffer) + decals
        MARK_REFL_END,       // reflection / refraction rays
        MARK_DIRECT_END,     // direct light (hybrid: shadow + AO rays)
        MARK_VOLUME_END,     // volumetrics
        MARK_COMPOSITE_END,  // hybrid composite / denoisers
        MARK_LIGHTING_END,  // path tracing + denoise + composition done
        MARK_UPSCALE_END,
        MARK_POST_END,  // effects + HUD, right before present blit
        MARK_COUNT
    };

    Benchmark( VkDevice device, std::shared_ptr< PhysicalDevice > physDevice );
    ~Benchmark();

    Benchmark( const Benchmark& )            = delete;
    Benchmark& operator=( const Benchmark& ) = delete;

    // Call after the frame fence of frameIndex was waited: collects that slot's
    // timestamps and finishes any capture recorded into it.
    void OnFrameFenceWaited( uint32_t frameIndex, double cpuFrameDeltaMs );

    void BeginCmd( VkCommandBuffer cmd, uint32_t frameIndex );
    void WriteMark( VkCommandBuffer cmd, uint32_t frameIndex, Mark mark );

    // If a capture was requested, copy the image (expected in VK_IMAGE_LAYOUT_GENERAL,
    // format B10G11R11_UFLOAT, linear color) to a host buffer. Layout is restored.
    void TryCapture( VkCommandBuffer cmd,
                     uint32_t        frameIndex,
                     VkImage         image,
                     VkFormat        format,
                     uint32_t        width,
                     uint32_t        height );

    void Begin( std::string_view label );
    // Appends a summary row to csvPath. Returns false if nothing was recorded.
    bool End( std::string_view csvPath, std::string_view mapName, std::string_view config );
    void RequestCapture( std::string_view pngPath );

    float LastGpuFrameMs() const { return lastGpuMs; }

private:
    struct Sample
    {
        float gpuTotal;
        float lighting;
        float upscale;
        float post;
        float cpuDelta;
        float scene, primary, refl, direct, volume, composite;
        float scenePre, sceneAs, sceneRest, sceneDyn, sceneWind;
        float lights;
    };

    struct Readback
    {
        VkBuffer       buffer = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        VkDeviceSize   size   = 0;
        uint32_t       width  = 0;
        uint32_t       height = 0;
        std::string    path;
        bool           pending = false;
    };

    void EnsureReadback( Readback& rb, VkDeviceSize size );
    void DestroyReadback( Readback& rb );
    void WritePng( Readback& rb );

private:
    VkDevice                          device;
    std::shared_ptr< PhysicalDevice > physDevice;
    VkQueryPool                       queryPool = VK_NULL_HANDLE;
    float                             timestampPeriodNs;
    bool                              timestampsSupported;

    std::array< bool, MAX_FRAMES_IN_FLIGHT >     slotWritten{};
    std::array< Readback, MAX_FRAMES_IN_FLIGHT > readbacks{};

    bool                  recording = false;
    std::string           label;
    std::vector< Sample > samples;
    std::string           capturePath;
    float                 lastGpuMs = 0;

public:
    uint32_t lightCount = 0;
};

// for marks inside subsystems (set by VulkanDevice)
inline Benchmark* g_benchmark = nullptr;
}

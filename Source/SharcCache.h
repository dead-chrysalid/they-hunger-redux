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

#include "Buffer.h"
#include "GlobalUniform.h"
#include "IShaderDependency.h"

namespace RTGL1
{

struct ShGlobalUniform;

// NVIDIA SHaRC: world-space hash grid radiance cache. Filled by a sparse path
// tracing pass (RGenSharcUpdate), merged by CSharcResolve, read by the indirect
// illumination pass at the second bounce.
class SharcCache final : public IShaderDependency
{
public:
    SharcCache( VkDevice                           device,
                std::shared_ptr< MemoryAllocator > allocator,
                const ShaderManager&               shaderManager,
                const GlobalUniform&               uniform,
                bool                               deviceSupportsInt64Atomics );
    ~SharcCache() override;

    SharcCache( const SharcCache& )            = delete;
    SharcCache& operator=( const SharcCache& ) = delete;

    // compiled with SHaRC shaders and supported by the device
    bool IsAvailable() const;

    void FillUniform( ShGlobalUniform& gu, bool enable ) const;
    void RequestReset();

    // before the update pass: clear the cache if requested, order against the previous frame
    void PrepareForUpdate( VkCommandBuffer cmd );
    // after the update pass: merge new samples, make the cache readable for the queries
    void Resolve( VkCommandBuffer cmd, uint32_t frameIndex, const GlobalUniform& uniform );

    void OnShaderReload( const ShaderManager* shaderManager ) override;

private:
    void CreatePipeline( const ShaderManager* shaderManager );
    void DestroyPipeline();

private:
    VkDevice device;
    bool     available;
    bool     needsClear;

    Buffer hashEntries;
    Buffer accumulation;
    Buffer resolved;

    VkPipelineLayout pipelineLayout;
    VkPipeline       resolvePipeline;
};

}

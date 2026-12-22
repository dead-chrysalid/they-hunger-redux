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

#ifdef RG_USE_AMD_FSR
#include <ffx_api.h>
#endif

namespace RTGL1
{

// Runtime-loaded AMD FidelityFX SDK 2.x entry points (amd_fidelityfx_loader_vk.dll),
// shared by the upscaler and frame generation. The DLL is looked up next to
// RayTracedGL1.dll first. All function pointers are null if loading failed.
struct FfxApi
{
#ifdef RG_USE_AMD_FSR
    PfnFfxCreateContext  CreateContext  = nullptr;
    PfnFfxDestroyContext DestroyContext = nullptr;
    PfnFfxConfigure      Configure      = nullptr;
    PfnFfxQuery          Query          = nullptr;
    PfnFfxDispatch       Dispatch       = nullptr;
#endif

    bool Valid() const;

    // Returns the process-wide instance; never null, but may be !Valid().
    static std::shared_ptr< FfxApi > Get();

    ~FfxApi();

private:
    FfxApi();
    void* module = nullptr;
};

#ifdef RG_USE_AMD_FSR
// Routes runtime messages into the renderer's log
void FfxOnMessage( uint32_t type, const wchar_t* message );
#endif

}

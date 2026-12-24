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

#include "RTGL1/RTGL1.h"

#include <cstdint>
#include <filesystem>
#include <span>
#include <string_view>
#include <vector>

namespace RTGL1
{

// One static primitive of the imported scene. Unwrapping may split vertices along chart
// seams: 'vertices' and 'indices' are replaced, and 'lightmapUV' gets one entry per vertex.
struct LightmapPrimitive
{
    std::vector< RgPrimitiveVertex > vertices;
    std::vector< uint32_t >          indices;
    RgTransform                      transform; // to world space
    std::vector< RgFloat2D >         lightmapUV; // normalized to the atlas
};

// A texel of the atlas that a triangle covers: where the bake starts its rays.
struct LightmapTexel
{
    float    position[ 3 ];
    uint32_t packedNormal;
};

struct LightmapLayout
{
    uint32_t width  = 0;
    uint32_t height = 0;
    // identifies the geometry + unwrap: a baked lightmap is valid only for the same value
    uint64_t hash = 0;
    // atlas texels per world unit
    float texelsPerUnit = 1.0f;
    // width * height, x-major; texels no triangle covers have packedNormal == 0
    std::vector< LightmapTexel > texels;
    // where the baked result is stored
    std::filesystem::path filePath;
    // bake by itself if there is no result for this hash yet
    bool bakeIfMissing = false;

    // Light probes over the scene's bounds, for surfaces without lightmap UVs (models):
    // probeDims[0] * probeDims[1] * probeDims[2] probes, x-major, at
    // probeOrigin + (x, y, z) * probeSpacing
    float    probeOrigin[ 3 ] = {};
    float    probeSpacing     = 1.0f;
    uint32_t probeDims[ 3 ]   = {};

    uint32_t ProbeCount() const { return probeDims[ 0 ] * probeDims[ 1 ] * probeDims[ 2 ]; }
};

// Generates the lightmap UVs for all primitives at once (one shared atlas), and rasterizes
// their world-space positions / normals into the atlas. Returns false if nothing to unwrap.
bool UnwrapLightmap( std::span< LightmapPrimitive > primitives,
                     uint32_t                       maxResolution,
                     std::string_view               debugName,
                     LightmapLayout&                outLayout,
                     bool                           mayDouble = false );  // twice maxResolution, if the light would be coarse

}

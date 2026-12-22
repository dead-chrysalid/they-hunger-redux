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

// NVIDIA SHaRC (spatially hashed radiance cache) glue.
// The SDK headers are not part of this repository: they are included from the
// SHaRC SDK when shaders are compiled with RG_SHARC=1 (see GenerateShaders.py -sharc).
// Expects globalUniform to be declared. Define SHARC_UPDATE / SHARC_QUERY before including.

#ifndef RG_SHARC_H_
#define RG_SHARC_H_

#if RG_SHARC

#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference_uvec2 : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require
#extension GL_EXT_shader_explicit_arithmetic_types_float16 : require
#extension GL_EXT_shader_atomic_int64 : require
#extension GL_EXT_shader_16bit_storage : require
#extension GL_EXT_control_flow_attributes : require

#ifndef SHARC_UPDATE
#define SHARC_UPDATE 0
#endif
#ifndef SHARC_QUERY
#define SHARC_QUERY 0
#endif

#define SHARC_ENABLE_GLSL 1
#define SHARC_ENABLE_64_BIT_ATOMICS 1

#include "SharcGlsl.h"
#include "SharcCommon.h"

SharcParameters rgSharcParameters()
{
    SharcParameters p;
    p.gridParameters.cameraPosition = globalUniform.cameraPosition.xyz;
    p.gridParameters.logarithmBase  = SHARC_GRID_LOGARITHM_BASE;
    p.gridParameters.sceneScale     = globalUniform.sharcSceneScale;
    p.gridParameters.levelBias      = SHARC_GRID_LEVEL_BIAS;

    p.hashMapData.capacity          = globalUniform.sharcCapacity;
    p.hashMapData.hashEntriesBuffer = RWStructuredBuffer_uint64_t(
        uvec2( globalUniform.sharcHashEntriesAddrLo, globalUniform.sharcHashEntriesAddrHi ) );

    p.radianceScale           = globalUniform.sharcRadianceScale;
    p.enableAntiFireflyFilter = true;

    p.accumulationBuffer = RWStructuredBuffer_SharcAccumulationData(
        uvec2( globalUniform.sharcAccumulationAddrLo, globalUniform.sharcAccumulationAddrHi ) );
    p.resolvedBuffer = RWStructuredBuffer_SharcPackedData(
        uvec2( globalUniform.sharcResolvedAddrLo, globalUniform.sharcResolvedAddrHi ) );
    return p;
}

SharcHitData rgSharcHitData( const vec3 position, const vec3 normal )
{
    SharcHitData h;
    h.positionWorld = position;
    h.normalWorld   = normal;
    return h;
}

float rgSharcVoxelSize( SharcParameters p, const vec3 position )
{
    return HashGridGetVoxelSize( HashGridGetLevel( position, p.gridParameters ), p.gridParameters );
}

// SDK's HLSL compatibility macros must not leak into the renderer's code
#undef float2
#undef float3
#undef float4
#undef uint2
#undef uint3
#undef uint4
#undef int2
#undef int3
#undef int4
#undef float16_t2
#undef float16_t3
#undef float16_t4
#undef lerp
#undef rcp
#undef saturate
#undef countbits
#undef asfloat
#undef asuint
#undef f32tof16
#undef f16tof32
#undef InterlockedAdd
#undef InterlockedCompareExchange

#endif // RG_SHARC

#endif // RG_SHARC_H_

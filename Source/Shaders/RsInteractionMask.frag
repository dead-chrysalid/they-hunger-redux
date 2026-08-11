#version 460

layout(location = 1) in vec2 vertTexCoord;
layout(location = 0) out uvec2 outMask;

#define DESC_SET_TEXTURES 0
#define DESC_SET_FRAMEBUFFERS 1
#include "ShaderCommonGLSLFunc.h"

layout(push_constant) uniform RasterizerFrag_BT
{
    layout(offset = 64) uint packedColor;
	layout(offset = 68) uint textureIndex;
	layout(offset = 80) float outlineWidth;
	layout(offset = 84) float inverseViewportWidth;
	layout(offset = 88) float inverseViewportHeight;
	layout(offset = 92) uint outlineOccluded;
} rasterizerFragInfo;

layout(constant_id = 0) const uint alphaTest = 0;

const uint COORD_MASK = 0x1FFFu;
const uint COVERAGE_BIT = 0x80000000u;

void main()
{
	if (alphaTest != 0u &&
		getTextureSample(rasterizerFragInfo.textureIndex, vertTexCoord).a < 0.5)
    {
		discard;
	}

	if (rasterizerFragInfo.outlineOccluded != 0u)
	{
		vec2 uv = gl_FragCoord.xy * vec2(rasterizerFragInfo.inverseViewportWidth,
		                                  rasterizerFragInfo.inverseViewportHeight);
		ivec2 depthSize = textureSize(framebufDepthNdc_Sampler, 0);
		ivec2 depthPixel = clamp(ivec2(uv * vec2(depthSize)), ivec2(0), depthSize - ivec2(1));
		float sceneDepth = texelFetch(framebufDepthNdc_Sampler, depthPixel, 0).r;
		const float depthBias = 0.00002;
		if (gl_FragCoord.z > sceneDepth + depthBias)
		{
			discard;
		}
	}

    uint x = uint(gl_FragCoord.x) & COORD_MASK;
    uint y = uint(gl_FragCoord.y) & COORD_MASK;
    uint radius = uint(clamp(ceil(rasterizerFragInfo.outlineWidth * 0.5), 1.0, 16.0));
    uint metadata = x | (y << 13u) | (radius << 26u) | COVERAGE_BIT;
    outMask = uvec2(rasterizerFragInfo.packedColor, metadata);
}

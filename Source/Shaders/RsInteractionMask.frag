#version 460

layout(location = 1) in vec2 vertTexCoord;
layout(location = 0) out uint outStyleId;

#define DESC_SET_TEXTURES 0
#include "ShaderCommonGLSLFunc.h"

layout(push_constant) uniform RasterizerFrag_BT
{
    layout(offset = 68) uint textureIndex;
    layout(offset = 96) uint outlineStyleId;
} rasterizerFragInfo;

layout(constant_id = 0) const uint alphaTest = 0;

void main()
{
    if (rasterizerFragInfo.outlineStyleId == 0u ||
        (alphaTest != 0u &&
         getTextureSample(rasterizerFragInfo.textureIndex, vertTexCoord).a < 0.5))
    {
        discard;
    }
    outStyleId = rasterizerFragInfo.outlineStyleId;
}

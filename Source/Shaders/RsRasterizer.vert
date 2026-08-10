// Copyright (c) 2021 Sultim Tsyrendashiev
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

#version 460

layout (location = 0) in vec3 position;
layout (location = 1) in vec4 color;
layout (location = 2) in vec2 texCoord;
layout (location = 3) in vec3 normal;

layout (location = 0) out vec4 outColor;
layout (location = 1) out vec2 outTexCoord;

layout(push_constant) uniform RasterizerVert_BT 
{
    layout(offset = 0) mat4 viewProj;
    layout(offset = 80) float outlineWidth;
    layout(offset = 84) float inverseViewportWidth;
    layout(offset = 88) float inverseViewportHeight;
} rasterizerVertInfo;

layout (constant_id = 0) const uint applyVertexColorGamma = 0;

void main()
{
    if (rasterizerVertInfo.outlineWidth > 0.0)
    {
        outColor = vec4(1.0);
    }
    else if (applyVertexColorGamma != 0)
    {
        outColor = vec4(pow(color.rgb, vec3(2.2)), color.a);
    }
    else
    {
        outColor = color;
    }

    outTexCoord = texCoord;

    vec4 clipPosition = rasterizerVertInfo.viewProj * vec4(position, 1.0);

    if (rasterizerVertInfo.outlineWidth > 0.0)
    {
        vec4 normalPosition = rasterizerVertInfo.viewProj * vec4(position + normal, 1.0);
        vec2 projectedPosition = clipPosition.xy / max(abs(clipPosition.w), 0.00001);
        vec2 projectedNormal = normalPosition.xy / max(abs(normalPosition.w), 0.00001)
                             - projectedPosition;

        if (dot(projectedNormal, projectedNormal) > 0.00000001)
        {
            vec2 pixelToNdc = vec2(2.0 * rasterizerVertInfo.inverseViewportWidth,
                                   2.0 * rasterizerVertInfo.inverseViewportHeight);
            clipPosition.xy -= normalize(projectedNormal)
                             * pixelToNdc
                             * rasterizerVertInfo.outlineWidth
                             * clipPosition.w;
        }
    }

    // Interaction masks and their expanded shells share a small local depth buffer.
    // Fixed depths make hollowing independent of the source camera's depth convention:
    // mask (1.0) blocks the shell (0.5), while cleared pixels (0.0) admit its exterior.
    if (rasterizerVertInfo.outlineWidth < 0.0)
    {
        clipPosition.z = clipPosition.w;
    }
    else if (rasterizerVertInfo.outlineWidth > 0.0)
    {
        clipPosition.z = 0.5 * clipPosition.w;
    }

    gl_Position = clipPosition;
}

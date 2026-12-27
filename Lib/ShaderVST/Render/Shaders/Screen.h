#pragma once

#include <eacp/GPU/GPU.h>

namespace ShaderVST
{

struct ScreenVertex
{
    float position[2];
};

// Two triangles over the whole target, in clip space.
inline constexpr ScreenVertex screenQuad[] = {
    {{-1.f, -1.f}},
    {{1.f, -1.f}},
    {{-1.f, 1.f}},
    {{-1.f, 1.f}},
    {{1.f, -1.f}},
    {{1.f, 1.f}},
};

// From 0 to 1, with y up.
inline eacp::GPU::Float2 getScreenPosition(const eacp::GPU::Float2& clipPosition)
{
    return clipPosition * 0.5f + 0.5f;
}

// From 0 to 1, with y down, for sampling a render target.
inline eacp::GPU::Float2 getTextureCoordinates(const eacp::GPU::Float2& clipPosition)
{
    return eacp::GPU::float2(clipPosition.x() * 0.5f + 0.5f,
                             0.5f - clipPosition.y() * 0.5f);
}

} // namespace ShaderVST

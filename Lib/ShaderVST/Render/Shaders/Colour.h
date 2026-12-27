#pragma once

#include "../Palette.h"

#include <eacp/GPU/GPU.h>

namespace ShaderVST
{

// SceneFrame::paletteColours at a position from 0 to 1. Place it by frequency, so that
// bass is the first colour and treble the last.
inline eacp::GPU::Float3 getPaletteColour(const eacp::GPU::InputBuffer& palette,
                                          const eacp::GPU::Float& position)
{
    constexpr auto last = static_cast<float>(paletteTableSize - 1);
    auto along = eacp::GPU::clamp(position, 0.f, 1.f) * last;
    auto below = eacp::GPU::floor(along);
    auto above = eacp::GPU::min(below + 1.f, last);

    return eacp::GPU::mix(palette.read4(eacp::GPU::toUInt(below)).xyz(),
                          palette.read4(eacp::GPU::toUInt(above)).xyz(),
                          along - below);
}

inline eacp::GPU::Float3
    getTint(const eacp::GPU::Float& amount, float red, float green, float blue)
{
    return eacp::GPU::float3(amount * red, amount * green, amount * blue);
}

inline eacp::GPU::Float getLuminance(const eacp::GPU::Float3& colour)
{
    return colour.x() * 0.2126f + colour.y() * 0.7152f + colour.z() * 0.0722f;
}

// 0 is grey and 1 unchanged.
inline eacp::GPU::Float3 getSaturated(const eacp::GPU::Float3& colour,
                                      const eacp::GPU::Float& saturation)
{
    auto grey = getLuminance(colour) * (1.f - saturation);
    return eacp::GPU::max(colour * saturation + grey, 0.f);
}

} // namespace ShaderVST

#pragma once

#include <array>
#include <span>
#include <string_view>

namespace ShaderVST
{

// Linear light.
struct Colour
{
    float red = 0.f;
    float green = 0.f;
    float blue = 0.f;
};

// Five colours blended evenly, all bright enough to be multiplied by a brightness.
// Scenes place them by frequency: the first is bass and the last treble.
struct Palette
{
    // The position is from 0 to 1.
    Colour getColour(float position) const noexcept;

    // Saved in sessions: never change or reuse one.
    std::string_view id;
    std::string_view name;

    // 0xRRGGBB, in sRGB.
    std::array<unsigned, 5> stops;
};

// The first is the default. Static.
std::span<const Palette> getPalettes() noexcept;

const Palette* findPalette(std::string_view id) noexcept;

// What a shader's getPaletteColour() reads: this many of four floats, the last unused.
inline constexpr auto paletteTableSize = 64;
using PaletteTable = std::array<float, 4 * paletteTableSize>;

PaletteTable getPaletteTable(const Palette& palette) noexcept;

} // namespace ShaderVST

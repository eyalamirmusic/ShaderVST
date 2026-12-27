#include "Palette.h"

#include <algorithm>
#include <cmath>

namespace ShaderVST
{
namespace
{
// Blending in Oklab keeps the colours between two stops as vivid as the stops.
struct Lab
{
    float lightness = 0.f;
    float a = 0.f;
    float b = 0.f;
};

float toLinear(unsigned channel)
{
    auto encoded = static_cast<float>(channel & 0xffu) / 255.f;
    return encoded <= 0.04045f ? encoded / 12.92f
                               : std::pow((encoded + 0.055f) / 1.055f, 2.4f);
}

Lab toLab(unsigned rgb)
{
    auto red = toLinear(rgb >> 16u);
    auto green = toLinear(rgb >> 8u);
    auto blue = toLinear(rgb);

    auto l = std::cbrt(0.4122214708f * red + 0.5363325363f * green
                       + 0.0514459929f * blue);
    auto m = std::cbrt(0.2119034982f * red + 0.6806995451f * green
                       + 0.1073969566f * blue);
    auto s = std::cbrt(0.0883024619f * red + 0.2817188376f * green
                       + 0.6299787005f * blue);

    return {.lightness = 0.2104542553f * l + 0.7936177850f * m - 0.0040720468f * s,
            .a = 1.9779984951f * l - 2.4285922050f * m + 0.4505937099f * s,
            .b = 0.0259040371f * l + 0.7827717662f * m - 0.8086757660f * s};
}

Colour toColour(const Lab& lab)
{
    auto cube = [](float value) { return value * value * value; };
    auto l = cube(lab.lightness + 0.3963377774f * lab.a + 0.2158037573f * lab.b);
    auto m = cube(lab.lightness - 0.1055613458f * lab.a - 0.0638541728f * lab.b);
    auto s = cube(lab.lightness - 0.0894841775f * lab.a - 1.2914855480f * lab.b);

    auto limit = [](float value) { return std::clamp(value, 0.f, 1.f); };
    return {
        .red = limit(4.0767416621f * l - 3.3077115913f * m + 0.2309699292f * s),
        .green = limit(-1.2684380046f * l + 2.6097574011f * m - 0.3413193965f * s),
        .blue = limit(-0.0041960863f * l - 0.7034186147f * m + 1.7076147010f * s)};
}
} // namespace

Colour Palette::getColour(float position) const noexcept
{
    auto limited = std::isfinite(position) ? std::clamp(position, 0.f, 1.f) : 0.f;
    auto along = limited * static_cast<float>(stops.size() - 1);
    auto index = std::min(static_cast<std::size_t>(along), stops.size() - 2);
    auto blend = along - static_cast<float>(index);

    auto from = toLab(stops[index]);
    auto to = toLab(stops[index + 1]);

    return toColour({.lightness = std::lerp(from.lightness, to.lightness, blend),
                     .a = std::lerp(from.a, to.a, blend),
                     .b = std::lerp(from.b, to.b, blend)});
}

std::span<const Palette> getPalettes() noexcept
{
    static constexpr Palette palettes[] = {
        {"neon", "Neon", {0xff3295, 0xac3fff, 0x3b81ff, 0x00dcf3, 0x6fffad}},
        {"ember", "Ember", {0xff2a1a, 0xff5a14, 0xff8f1f, 0xffc247, 0xfff0b8}},
        {"ocean", "Ocean", {0x2b4dff, 0x1f7dff, 0x12b0f0, 0x25dcd2, 0xb8fff0}},
        {"aurora", "Aurora", {0x7a3cff, 0x2f7bff, 0x10d8b0, 0x55f27a, 0xd4ff6a}},
        {"sunset", "Sunset", {0x7b2ff7, 0xe02f8f, 0xff4f5e, 0xff8c42, 0xffd56b}},
        {"synthwave",
         "Synthwave",
         {0xff8a3c, 0xff3d81, 0xd12fe0, 0x7540ff, 0x25d5ff}},
        {"forest", "Forest", {0xf0a030, 0xc8c832, 0x6fce3a, 0x26b56a, 0x4fe0c0}},
        {"glacier", "Glacier", {0x4a6cff, 0x5fa0ff, 0x86ccff, 0xb9e8ff, 0xf4fcff}},
        {"candy", "Candy", {0xff5fa8, 0xff8fc7, 0xc79bff, 0x8fb8ff, 0x86f0e4}},
        {"spectrum", "Spectrum", {0xff3030, 0xffc21a, 0x35e060, 0x20a8ff, 0xb04cff}},
        {"gold", "Gold", {0xd9691e, 0xf08c28, 0xffb648, 0xffd98a, 0xfff6de}},
        {"mono", "Mono", {0xa8aebc, 0xbec4d0, 0xd2d7e0, 0xe6e9ef, 0xffffff}},
    };

    return palettes;
}

const Palette* findPalette(std::string_view id) noexcept
{
    for (auto& palette: getPalettes())
        if (palette.id == id)
            return &palette;

    return nullptr;
}

PaletteTable getPaletteTable(const Palette& palette) noexcept
{
    auto table = PaletteTable {};

    for (auto entry = 0; entry < paletteTableSize; ++entry)
    {
        auto colour = palette.getColour(static_cast<float>(entry)
                                        / static_cast<float>(paletteTableSize - 1));
        auto first = static_cast<std::size_t>(entry) * 4;
        table[first] = colour.red;
        table[first + 1] = colour.green;
        table[first + 2] = colour.blue;
    }

    return table;
}

} // namespace ShaderVST

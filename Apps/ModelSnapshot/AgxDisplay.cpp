#include "AgxDisplay.h"

#include <eacp/Core/Maths/Mat4.h>
#include <eacp/GPU/Codegen/PackedScalars.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace ShaderVST
{
using eacp::Maths::dot;
using eacp::Maths::Vec3;

namespace
{
template <typename Function>
Vec3 mapChannels(const Vec3& colour, Function&& function)
{
    return {function(colour.x), function(colour.y), function(colour.z)};
}

Vec3 multiplyRows(const Vec3& r, const Vec3& g, const Vec3& b, const Vec3& colour)
{
    return {dot(r, colour), dot(g, colour), dot(b, colour)};
}

// Troy Sobotka's AgX by Benjamin Wrensch's polynomial fit.
float contrastCurve(float x)
{
    auto x2 = x * x;
    auto x4 = x2 * x2;
    return 15.5f * x4 * x2 - 40.14f * x4 * x + 31.96f * x4 - 6.868f * x2 * x
           + 0.4298f * x2 + 0.1191f * x - 0.00232f;
}

Vec3 agx(const Vec3& light)
{
    constexpr auto darkest = -12.47393f;
    constexpr auto brightest = 4.026069f;
    constexpr auto lookPower = 1.35f;
    constexpr auto lookSaturation = 1.3f;

    auto inset = multiplyRows({0.842479f, 0.0784336f, 0.0792237f},
                              {0.0423282f, 0.878469f, 0.0791661f},
                              {0.0423757f, 0.0784336f, 0.879143f},
                              light);
    auto curved = mapChannels(
        inset,
        [&](float value)
        {
            auto stops = std::log2(std::max(value, 1e-10f));
            auto place =
                std::clamp((stops - darkest) / (brightest - darkest), 0.f, 1.f);
            return std::pow(std::max(contrastCurve(place), 0.f), lookPower);
        });
    auto grey = dot({0.2126f, 0.7152f, 0.0722f}, curved);
    curved = mapChannels(
        curved, [&](float value) { return grey + (value - grey) * lookSaturation; });
    return multiplyRows({1.19688f, -0.0980209f, -0.0990297f},
                        {-0.0528969f, 1.1519f, -0.0989612f},
                        {-0.0529716f, -0.0980435f, 1.15107f},
                        curved);
}
} // namespace

eacp::Graphics::Image developWithAgx(const eacp::GPU::Texture& light)
{
    constexpr auto channels = 4;
    auto width = light.width();
    auto height = light.height();
    auto halves = eacp::Vector<std::uint16_t> {};
    halves.resize(width * height * channels);
    light.read(halves.data());

    auto image = eacp::Graphics::Image {};
    auto* pixels = image.prepareForOverwrite(width, height);

    for (auto i = 0; i < width * height; ++i)
    {
        auto channel = [&](int index)
        { return eacp::GPU::halfToFloat(halves[i * channels + index]); };
        auto shown = agx({channel(0), channel(1), channel(2)});
        auto toByte = [](float value)
        {
            return static_cast<std::uint8_t>(
                std::lround(std::clamp(value, 0.f, 1.f) * 255.f));
        };

        pixels[i * channels] = toByte(shown.x);
        pixels[i * channels + 1] = toByte(shown.y);
        pixels[i * channels + 2] = toByte(shown.z);
        pixels[i * channels + 3] = 255;
    }

    return image;
}

} // namespace ShaderVST

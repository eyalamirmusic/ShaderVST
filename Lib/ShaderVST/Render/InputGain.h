#pragma once

#include <MakeASound/MakeASoundCore.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace ShaderVST
{

// A gain that glides, so that turning it is not heard as a click by the analysis.
class InputGain
{
public:
    void setDecibels(float decibels) noexcept
    {
        target = std::pow(10.f, decibels / 20.f);
    }

    // Calls use(left, right) with one block after another, allocating nothing. Of
    // channels that differ in length, the longer one's end is dropped.
    template <typename Use>
    void apply(MakeASound::ConstChannel left,
               MakeASound::ConstChannel right,
               double sampleRate,
               const Use& use) noexcept
    {
        auto smoothing =
            static_cast<float>(1.0 - std::exp(-1.0 / (glideSeconds * sampleRate)));
        auto numSamples = std::min(left.size(), right.size());

        for (auto start = 0; start < numSamples; start += blockSize)
        {
            auto count = std::min(blockSize, numSamples - start);

            for (auto i = 0; i < count; ++i)
            {
                gain += (target - gain) * smoothing;
                leftBlock[static_cast<std::size_t>(i)] = left[start + i] * gain;
                rightBlock[static_cast<std::size_t>(i)] = right[start + i] * gain;
            }

            use(MakeASound::ConstChannel {leftBlock.data(), count},
                MakeASound::ConstChannel {rightBlock.data(), count});
        }
    }

private:
    static constexpr auto blockSize = 512;
    static constexpr auto glideSeconds = 0.01;

    std::array<float, blockSize> leftBlock {};
    std::array<float, blockSize> rightBlock {};
    float gain = 1.f;
    float target = 1.f;
};

} // namespace ShaderVST

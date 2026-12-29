#include "Decimator.h"

#include <array>
#include <cmath>
#include <numbers>

namespace ShaderVST
{
namespace
{
constexpr auto tapsPerOutputFrame = 128;

// Of the new rate, in the middle of the slope between 0.455 and 0.5.
constexpr auto cutoff = 0.4775;

// Of a Kaiser window, for 90 dB.
constexpr auto windowShape = 8.96;

// The modified Bessel function I0, which not every standard library has.
double getBessel(double x)
{
    auto sum = 1.0;
    auto term = 1.0;

    for (auto k = 1; term > sum * 1e-12; ++k)
    {
        auto ratio = x / (2.0 * k);
        term *= ratio * ratio;
        sum += term;
    }

    return sum;
}

double getSinc(double x)
{
    auto angle = std::numbers::pi * x;
    return x == 0.0 ? 1.0 : std::sin(angle) / angle;
}

eacp::Vector<float> makeLowPass(int factor)
{
    auto taps = eacp::Vector<float> {};
    taps.resize(tapsPerOutputFrame * factor);

    auto centre = (taps.size() - 1) / 2.0;
    auto width = 2.0 * cutoff / factor;
    auto sum = 0.0;

    auto getTap = [&](int n)
    {
        auto offset = n - centre;
        auto across = offset / centre;
        return getSinc(width * offset)
               * getBessel(windowShape * std::sqrt(1.0 - across * across));
    };

    for (auto n = 0; n < taps.size(); ++n)
        sum += getTap(n);

    for (auto n = 0; n < taps.size(); ++n)
        taps[n] = static_cast<float>(getTap(n) / sum);

    return taps;
}

// Sums in lanes, which the compiler can turn into vectors without reordering anything.
// The size is a multiple of their number.
float multiplyAndSum(const float* a, const float* b, int size) noexcept
{
    constexpr auto numLanes = std::size_t {8};
    auto lanes = std::array<float, numLanes> {};

    for (auto n = std::size_t {0}; n < static_cast<std::size_t>(size); n += numLanes)
        for (auto lane = std::size_t {0}; lane < numLanes; ++lane)
            lanes[lane] += a[n + lane] * b[n + lane];

    auto sum = 0.f;

    for (auto lane: lanes)
        sum += lane;

    return sum;
}
} // namespace

Decimator::Decimator(int factorToUse, int numChannels)
    : factor(factorToUse)
    , taps(makeLowPass(factorToUse))
    , numUntilOutput(factorToUse)
{
    histories.resize(numChannels);

    for (auto& history: histories)
    {
        history.resize(2 * taps.size());
        history.fill(0.f);
    }
}

int Decimator::process(const float* const* input,
                       int numFrames,
                       float* const* output) noexcept
{
    auto size = taps.size();
    auto position = writePosition;
    auto untilOutput = numUntilOutput;
    auto numWritten = 0;

    for (auto channel = 0; channel < histories.size(); ++channel)
    {
        auto* history = histories[channel].data();
        position = writePosition;
        untilOutput = numUntilOutput;
        numWritten = 0;

        for (auto n = 0; n < numFrames; ++n)
        {
            history[position] = history[position + size] = input[channel][n];
            ++position;

            if (--untilOutput == 0)
            {
                output[channel][numWritten++] =
                    multiplyAndSum(taps.data(), history + position, size);
                untilOutput = factor;
            }

            if (position == size)
                position = 0;
        }
    }

    writePosition = position;
    numUntilOutput = untilOutput;
    return numWritten;
}

} // namespace ShaderVST

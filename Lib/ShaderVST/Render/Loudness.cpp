#include "Loudness.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace ShaderVST
{
namespace
{
constexpr auto lowestMid = 250.0;
constexpr auto lowestHigh = 4000.0;
constexpr auto attackSeconds = 0.004;
constexpr auto releaseSeconds = 0.16;
constexpr auto quietest = 1.0e-6f;

float getSmoothing(double seconds, double sampleRate)
{
    return static_cast<float>(1.0 - std::exp(-1.0 / (seconds * sampleRate)));
}

float getLowPass(double frequency, double sampleRate)
{
    return getSmoothing(1.0 / (2.0 * std::numbers::pi * frequency), sampleRate);
}

float getLevel(float amplitude, float minDecibels, float maxDecibels)
{
    auto decibels = 20.f * std::log10(std::max(amplitude, quietest));
    return std::clamp(
        (decibels - minDecibels) / (maxDecibels - minDecibels), 0.f, 1.f);
}
} // namespace

LoudnessFollower::Bands LoudnessFollower::Crossover::split(float sample,
                                                           float lowPass,
                                                           float highPass) noexcept
{
    auto finite = std::isfinite(sample) ? sample : 0.f;
    belowLow += (finite - belowLow) * lowPass;
    belowHigh += (finite - belowHigh) * highPass;

    return {.low = belowLow,
            .mid = belowHigh - belowLow,
            .high = finite - belowHigh,
            .all = finite};
}

void LoudnessFollower::Envelope::follow(float left,
                                        float right,
                                        float attack,
                                        float release) noexcept
{
    auto target = std::sqrt((left * left + right * right) * 0.5f);
    value += (target - value) * (target > value ? attack : release);
}

void LoudnessFollower::addSamples(MakeASound::ConstChannel monoSamples,
                                  double sampleRate) noexcept
{
    addSamples(monoSamples, monoSamples, sampleRate);
}

void LoudnessFollower::addSamples(MakeASound::ConstChannel leftSamples,
                                  MakeASound::ConstChannel rightSamples,
                                  double sampleRate) noexcept
{
    if (sampleRate <= 0.0)
        return;

    auto lowPass = getLowPass(lowestMid, sampleRate);
    auto highPass = getLowPass(lowestHigh, sampleRate);
    auto attack = getSmoothing(attackSeconds, sampleRate);
    auto release = getSmoothing(releaseSeconds, sampleRate);
    auto numSamples = std::min(leftSamples.size(), rightSamples.size());

    for (auto i = 0; i < numSamples; ++i)
    {
        auto leftBands = left.split(leftSamples[i], lowPass, highPass);
        auto rightBands = right.split(rightSamples[i], lowPass, highPass);

        low.follow(leftBands.low, rightBands.low, attack, release);
        mid.follow(leftBands.mid, rightBands.mid, attack, release);
        high.follow(leftBands.high, rightBands.high, attack, release);
        all.follow(leftBands.all, rightBands.all, attack, release);
        leftAll.follow(leftBands.all, leftBands.all, attack, release);
        rightAll.follow(rightBands.all, rightBands.all, attack, release);
    }
}

Loudness LoudnessFollower::getLoudness() const noexcept
{
    constexpr auto quietestOfAll = -44.f;
    constexpr auto loudestOfAll = -6.f;

    return {.low = getLevel(low.value, -40.f, -6.f),
            .mid = getLevel(mid.value, -46.f, -12.f),
            .high = getLevel(high.value, -56.f, -20.f),
            .all = getLevel(all.value, quietestOfAll, loudestOfAll),
            .left = getLevel(leftAll.value, quietestOfAll, loudestOfAll),
            .right = getLevel(rightAll.value, quietestOfAll, loudestOfAll)};
}

} // namespace ShaderVST

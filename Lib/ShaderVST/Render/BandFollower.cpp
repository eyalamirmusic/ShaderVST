#include "BandFollower.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace ShaderVST
{
namespace
{
constexpr auto quietestPower = 1.0e-20f;
constexpr auto smallestMemory = 1.0e-15f;
constexpr auto highestTunedPart = 0.49;

// Of a sine at full scale on both channels.
constexpr auto fullScalePower = 0.5f;

// Each of the two stages loses half of the 3 dB at a band's edge.
constexpr auto edgeLossPerStage = 0.4125;

constexpr auto shortestPowerSeconds = 0.004;

float getSmoothing(double seconds, double step)
{
    return static_cast<float>(1.0 - std::exp(-step / std::max(seconds, 1.0e-6)));
}

float withoutDenormals(float value)
{
    return std::abs(value) < smallestMemory ? 0.f : value;
}
} // namespace

float getBandLevel(std::span<const float> levels, float position) noexcept
{
    if (levels.empty())
        return 0.f;

    auto last = levels.size() - 1;
    auto place = std::clamp(position, 0.f, 1.f) * static_cast<float>(last);
    auto lower = static_cast<std::size_t>(place);
    auto upper = std::min(lower + 1, last);
    return std::lerp(
        levels[lower], levels[upper], place - static_cast<float>(lower));
}

BandFollower::BandFollower(int numBandsToUse)
{
    bands.resize(std::max(numBandsToUse, 1));
    levels.resize(bands.size());
}

float BandFollower::Band::process(Memory& memory, float input) const noexcept
{
    auto high = input - memory.second;
    auto band = a1 * memory.first + a2 * high;
    auto low = memory.second + a2 * memory.first + a3 * high;
    memory.first = 2.f * band - memory.first;
    memory.second = 2.f * low - memory.second;
    return damping * band;
}

void BandFollower::Band::follow(float left, float right) noexcept
{
    const float inputs[] = {left, right};
    auto sum = 0.f;

    for (auto channel = 0; channel < numChannels; ++channel)
    {
        auto value = inputs[channel];

        for (auto& memory: memories[channel])
            value = process(memory, value);

        sum += value * value;
    }

    auto mean = sum / static_cast<float>(numChannels);
    power += (mean - power) * powerSmoothing;
}

void BandFollower::tune(double sampleRate, const AnalyzerOptions& options) noexcept
{
    if (sampleRate == tunedSampleRate && options.minFrequency == tunedMinFrequency
        && options.maxFrequency == tunedMaxFrequency)
        return;

    tunedSampleRate = sampleRate;
    tunedMinFrequency = options.minFrequency;
    tunedMaxFrequency = options.maxFrequency;

    auto octaves = std::log2(options.maxFrequency / options.minFrequency);
    auto octavesPerBand = octaves / bands.size();
    auto edge = std::exp2(octavesPerBand / 2.0);
    auto resonance = std::sqrt(edgeLossPerStage) / (edge - 1.0 / edge);

    for (auto i = 0; i < bands.size(); ++i)
    {
        auto& band = bands[i];
        band = {};

        auto frequency =
            options.minFrequency * std::exp2(octavesPerBand * (i + 0.5));

        // Left silent by its zero coefficients.
        if (frequency >= sampleRate * highestTunedPart)
            continue;

        auto g = std::tan(std::numbers::pi * frequency / sampleRate);
        auto damping = 1.0 / resonance;
        auto a1 = 1.0 / (1.0 + g * (g + damping));
        band.damping = static_cast<float>(damping);
        band.a1 = static_cast<float>(a1);
        band.a2 = static_cast<float>(g * a1);
        band.a3 = static_cast<float>(g * g * a1);
        band.powerSmoothing = getSmoothing(
            std::max(shortestPowerSeconds, 0.5 / frequency), 1.0 / sampleRate);
        band.tiltDecibels =
            static_cast<float>(std::log2(frequency / Analyzer::tiltPivotFrequency));
    }
}

void BandFollower::addSamples(MakeASound::ConstChannel left,
                              MakeASound::ConstChannel right,
                              double sampleRate,
                              const AnalyzerOptions& options) noexcept
{
    auto numSamples = std::min(left.size(), right.size());

    if (sampleRate <= 0.0 || numSamples <= 0 || !options.isValid())
        return;

    tune(sampleRate, options);

    for (auto& band: bands)
        for (auto i = 0; i < numSamples; ++i)
            band.follow(std::isfinite(left[i]) ? left[i] : 0.f,
                        std::isfinite(right[i]) ? right[i] : 0.f);

    updateLevels(numSamples / sampleRate, options);
}

void BandFollower::updateLevels(double seconds,
                                const AnalyzerOptions& options) noexcept
{
    auto attack = getSmoothing(options.attackSeconds, seconds);
    auto release = getSmoothing(options.releaseSeconds, seconds);
    auto lowest = static_cast<float>(options.minDecibels);
    auto range = static_cast<float>(options.maxDecibels) - lowest;
    auto tilt = static_cast<float>(options.tiltDecibelsPerOctave);

    for (auto i = 0; i < bands.size(); ++i)
    {
        auto& band = bands[i];

        for (auto& channel: band.memories)
            for (auto& memory: channel)
                memory = {withoutDenormals(memory.first),
                          withoutDenormals(memory.second)};

        auto power = std::max(band.power / fullScalePower, quietestPower);
        auto decibels = 10.f * std::log10(power) + band.tiltDecibels * tilt;
        auto target = std::clamp((decibels - lowest) / range, 0.f, 1.f);
        auto& level = levels[i];
        level += (target - level) * (target > level ? attack : release);
    }
}

std::span<const float> BandFollower::getLevels() const noexcept
{
    return {levels.data(), static_cast<std::size_t>(levels.size())};
}

} // namespace ShaderVST

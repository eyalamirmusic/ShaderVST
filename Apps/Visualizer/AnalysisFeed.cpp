#include "AnalysisFeed.h"

#include <ShaderVST/Render/Renderer.h>

#include <algorithm>
#include <cmath>

namespace ShaderVST
{
namespace
{
constexpr auto scratchSize = 4096;

// The slowest host still processing: 6000 samples at 44.1 kHz.
constexpr auto longestBlockSeconds = 0.15;
constexpr auto mostSilenceSeconds = 0.25;
} // namespace

AnalysisFeed::AnalysisFeed(AudioTap& tapToUse)
    : tap(tapToUse)
    , scratch(2, scratchSize)
{
}

void AnalysisFeed::restart() noexcept
{
    position = tap.getPosition();
    secondsWithoutAudio = 0.0;
}

void AnalysisFeed::feed(Renderer& renderer, double elapsedSeconds) noexcept
{
    if (addNewAudio(renderer) > 0)
    {
        secondsWithoutAudio = 0.0;
        return;
    }

    secondsWithoutAudio += elapsedSeconds;

    if (secondsWithoutAudio > longestBlockSeconds)
        addSilence(renderer, elapsedSeconds);
}

int AnalysisFeed::addNewAudio(Renderer& renderer) noexcept
{
    auto left = scratch[0];
    auto right = scratch[1];
    auto total = 0;

    while (auto size = tap.read(position, left, right))
    {
        renderer.addSamples(
            {left.data(), size}, {right.data(), size}, tap.getSampleRate());
        total += size;
    }

    return total;
}

void AnalysisFeed::addSilence(Renderer& renderer, double seconds) noexcept
{
    auto sampleRate = tap.getSampleRate();
    auto remaining = static_cast<int>(
        std::lround(std::min(seconds, mostSilenceSeconds) * sampleRate));

    for (auto channel: scratch)
        std::fill(channel.begin(), channel.end(), 0.f);

    while (remaining > 0)
    {
        auto size = std::min(remaining, scratchSize);
        renderer.addSamples(
            {scratch[0].data(), size}, {scratch[1].data(), size}, sampleRate);
        remaining -= size;
    }
}

} // namespace ShaderVST

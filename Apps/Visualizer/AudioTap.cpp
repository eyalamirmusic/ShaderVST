#include "AudioTap.h"

#include <algorithm>
#include <array>

namespace ShaderVST
{
namespace
{
constexpr auto numSides = 2;

// Per channel, over a second at 48 kHz. A power of two.
constexpr auto tapCapacity = 1 << 16;
constexpr auto pushSize = 256;
constexpr auto defaultSampleRate = 48000.0;

// As for PerformanceRecorder::pushAudio(), less than this is jitter.
constexpr auto longestPause = std::int64_t {200'000'000};
} // namespace

AudioTap::AudioTap()
    : fifo(numSides * tapCapacity)
    , sampleRate(defaultSampleRate)
{
    recent.resize(numSides * tapCapacity);
}

void AudioTap::setSampleRate(double newRate) noexcept
{
    auto rate = newRate > 0.0 ? newRate : defaultSampleRate;

    if (sampleRate.exchange(rate, std::memory_order_relaxed) != rate)
        lastPush = 0;
}

double AudioTap::getSampleRate() const noexcept
{
    return sampleRate.load(std::memory_order_relaxed);
}

void AudioTap::push(const MakeASound::Buffer& audio) noexcept
{
    if (audio.getNumChannels() < 1)
        return;

    auto left = audio[0];
    auto right = audio[audio.getNumChannels() > 1 ? 1 : 0];
    auto pairs = std::array<float, numSides * pushSize> {};

    auto now = clock().nanoseconds;

    if (now - lastPush.exchange(now) > longestPause)
        gapEnd = numPushed;

    for (auto start = 0; start < audio.getNumSamples(); start += pushSize)
    {
        auto size = std::min(audio.getNumSamples() - start, pushSize);

        for (auto n = 0; n < size; ++n)
        {
            auto pair = static_cast<std::size_t>(numSides * n);
            pairs[pair] = left[start + n];
            pairs[pair + 1] = right[start + n];
        }

        auto numTaken = fifo.push({pairs.data(), numSides * size}) / numSides;
        numPushed += numTaken;

        if (numTaken < size)
            gapEnd = numPushed;
    }
}

std::int64_t AudioTap::getPosition() noexcept
{
    fifo.popAll([this](MakeASound::ConstChannel samples) { keep(samples); });
    return numKept / numSides;
}

std::int64_t AudioTap::getStartOfRecent() noexcept
{
    auto end = getPosition();

    if (clock().nanoseconds - lastPush > longestPause)
        return end;

    return std::clamp(
        gapEnd.load(), std::max(end - tapCapacity, std::int64_t {0}), end);
}

int AudioTap::read(std::int64_t& position,
                   MakeASound::Channel left,
                   MakeASound::Channel right) noexcept
{
    auto end = getPosition();
    auto start = std::max(position, end - tapCapacity);
    auto size = static_cast<int>(std::min<std::int64_t>(end - start, left.size()));

    for (auto n = 0; n < size; ++n)
    {
        auto pair = numSides * static_cast<int>((start + n) % tapCapacity);
        left[n] = recent[pair];
        right[n] = recent[pair + 1];
    }

    position = start + size;
    return size;
}

void AudioTap::keep(MakeASound::ConstChannel interleaved) noexcept
{
    for (auto sample: interleaved)
    {
        recent[static_cast<int>(numKept % recent.size())] = sample;
        ++numKept;
    }
}

} // namespace ShaderVST

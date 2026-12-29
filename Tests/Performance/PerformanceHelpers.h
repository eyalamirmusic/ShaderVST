#pragma once

#include "../Common/TestClock.h"
#include "../Common/TestFolder.h"

#include <ShaderVST/Performance/PerformanceRecorder.h>

#include <eacp/Core/Utils/Time.h>

#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <random>
#include <vector>

namespace ShaderVST
{

// Ends the wait only where something is stuck.
template <typename Function>
bool waitUntil(Function&& isDone)
{
    constexpr auto longestWait = 60000.0;
    auto stopwatch = eacp::Time::Stopwatch {};

    while (!isDone())
    {
        if (stopwatch.elapsedMilliseconds() > longestWait)
            return false;

        eacp::Time::sleep(eacp::Time::MS {1});
    }

    return true;
}

// A scene, which is a choice, and a knob.
struct TestControls : ControlSource
{
    static constexpr auto scene = 0;
    static constexpr auto knob = 1;

    int getNumControls() const override { return 2; }

    std::string getId(int index) const override
    {
        return index == scene ? "scene" : "look.knob";
    }

    float getValue(int index) const noexcept override
    {
        ++numReads;
        return values[static_cast<std::size_t>(index)];
    }

    std::string getText(int index, float value) const override
    {
        if (index != scene)
            return {};

        return value == 0.f ? "spectrum" : "hifi";
    }

    void set(int index, float value)
    {
        values[static_cast<std::size_t>(index)] = value;
    }

    // Until the recorder has taken down every change so far: it has gone through all
    // controls once more from the start, and has begun another round.
    bool waitUntilSeen() const
    {
        auto enough = numReads + 2 * getNumControls() + 1;
        return waitUntil([&] { return numReads >= enough; });
    }

    std::array<std::atomic<float>, 2> values {};
    mutable std::atomic<int> numReads {0};
};

// Any bits at all, so also what is not a number.
inline PlanarAudio makeNoise(int numChannels, int numFrames, unsigned seed = 1)
{
    auto random = std::mt19937 {seed};
    auto audio = PlanarAudio(static_cast<std::size_t>(numChannels));

    for (auto& channel: audio)
        for (auto frame = 0; frame < numFrames; ++frame)
            channel.push_back(
                std::bit_cast<float>(static_cast<std::uint32_t>(random())));

    return audio;
}

inline std::vector<const float*> getPointers(const PlanarAudio& audio, int start = 0)
{
    auto pointers = std::vector<const float*> {};

    for (auto& channel: audio)
        pointers.push_back(channel.data() + start);

    return pointers;
}

inline PlanarAudio
    readAudio(PerformanceReader& reader, std::int64_t frame, int numFrames)
{
    auto audio =
        PlanarAudio(static_cast<std::size_t>(reader.getInfo().format.numChannels),
                    std::vector<float>(static_cast<std::size_t>(numFrames), 1.f));
    auto pointers = std::vector<float*> {};

    for (auto& channel: audio)
        pointers.push_back(channel.data());

    reader.readAudio(frame, numFrames, pointers.data());
    return audio;
}

// Compares bits. The second may be longer, and is compared from the offset on.
inline bool isSameAudio(const PlanarAudio& expected,
                        const PlanarAudio& actual,
                        std::size_t offset = 0)
{
    if (expected.size() != actual.size())
        return false;

    for (auto channel = std::size_t {0}; channel < expected.size(); ++channel)
    {
        if (actual[channel].size() < offset + expected[channel].size())
            return false;

        for (auto n = std::size_t {0}; n < expected[channel].size(); ++n)
            if (std::bit_cast<std::uint32_t>(expected[channel][n])
                != std::bit_cast<std::uint32_t>(actual[channel][offset + n]))
                return false;
    }

    return true;
}

inline bool isSilent(const PlanarAudio& audio)
{
    for (auto& channel: audio)
        for (auto sample: channel)
            if (sample != 0.f)
                return false;

    return true;
}

template <typename Function>
bool throwsError(Function&& function)
{
    try
    {
        function();
    }
    catch (const std::runtime_error&)
    {
        return true;
    }

    return false;
}

} // namespace ShaderVST

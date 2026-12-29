#include "TestPerformance.h"

#include <Visualizer/PerformanceSound.h>

#include <NanoTest/NanoTest.h>

using namespace nano;
using namespace ShaderVST;

namespace
{
float playTone(double seconds)
{
    return 0.5f * static_cast<float>(std::sin(6.283185307179586 * 1000.0 * seconds));
}

// The largest difference from the tone itself, away from where it starts and ends.
float getError(double sampleRate)
{
    auto folder = TestFolder {};
    auto path = folder / "Take.shadervst";
    TestPerformance {.format = {sampleRate, 2},
                     .numFrames = static_cast<int>(sampleRate),
                     .sound = playTone}
        .write(path);

    auto reader = PerformanceReader {path};
    auto sound = PerformanceSound {reader};
    auto movieRate = sound.getFormat().sampleRate;
    auto error = 0.f;
    auto position = 0;

    for (auto size: {1, 700, 3000, 12345, 20000})
    {
        auto& channels = sound.read(size);
        check(channels.size() == 2);

        for (auto n = 0; n < size; ++n, ++position)
            if (position > 200)
                error = std::max(error,
                                 std::abs(channels[1][static_cast<std::size_t>(n)]
                                          - playTone(position / movieRate)));
    }

    return error;
}
} // namespace

auto tInTime = test("PerformanceSound/staysInTime") = []
{
    check(getError(48000.0) == 0.f);
    check(getError(44100.0) == 0.f);

    // Half a frame of the original's.
    check(getError(96000.0) < 0.02f);
    check(getError(88200.0) < 0.02f);
    check(getError(192000.0) < 0.01f);
};

auto tOddRate = test("PerformanceSound/refusesOtherSampleRates") = []
{
    auto folder = TestFolder {};
    auto path = folder / "Take.shadervst";
    TestPerformance {.format = {32000.0, 2}}.write(path);
    auto reader = PerformanceReader {path};
    auto problem = std::string {};

    try
    {
        auto sound = PerformanceSound {reader};
    }
    catch (const std::runtime_error& error)
    {
        problem = error.what();
    }

    check(!problem.empty());
};

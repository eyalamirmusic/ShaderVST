#include <ShaderVST/Performance/SoundTimeline.h>

#include <NanoTest/NanoTest.h>

#include <cmath>
#include <cstdint>
#include <random>

using namespace nano;
using namespace ShaderVST;

namespace
{
constexpr auto pauseBetweenChecks = 0.005;

// A recording without its audio and its threads, whose time only passes when told.
struct Recording
{
    explicit Recording(double rateToUse)
        : sampleRate(rateToUse)
        , timeline(rateToUse)
    {
    }

    void addSilence(std::int64_t numFrames)
    {
        if (numFrames == 0)
            return;

        if (!isSilent)
            ++numGaps;

        isSilent = true;
        timeline.addSilence(numFrames);
        position += numFrames;
    }

    // Checks at every pause up to then, as the recorder does.
    void waitUntil(double seconds)
    {
        for (; now < seconds; now += pauseBetweenChecks)
            addSilence(timeline.getMissingFrames(now));
    }

    // Returns where in the recording the block starts.
    double push(double seconds, int numFrames)
    {
        waitUntil(seconds);
        addSilence(timeline.getMissingFrames(seconds));

        auto start = static_cast<double>(position) / sampleRate;
        timeline.addSound(numFrames);
        position += numFrames;
        isSilent = false;
        return start;
    }

    double sampleRate;
    SoundTimeline timeline;
    double now = 0.0;
    std::int64_t position = 0;
    int numGaps = 0;
    bool isSilent = true;
};

bool isNear(double a, double b)
{
    return std::abs(a - b) < 0.001;
}
} // namespace

auto tSteady = test("SoundTimeline/addsNothingToUnevenBlocks") = []
{
    for (auto blockSize: {32, 512, 4096})
    {
        auto recording = Recording {44100.0};
        auto random = std::mt19937 {1};
        auto delay = std::uniform_real_distribution {0.0, 0.08};
        auto last = 0.0;

        for (auto n = std::int64_t {0}; n * blockSize < 60 * 44100; ++n)
        {
            auto due = 1.0 + static_cast<double>(n * blockSize) / 44100.0;
            last = std::max(last, due + delay(random));
            recording.push(last, blockSize);
        }

        check(recording.numGaps == 0);
    }
};

// A device's buffer of 4096 frames as many small blocks at once, from the middle of one.
auto tBursts = test("SoundTimeline/addsNothingToBlocksInBursts") = []
{
    auto recording = Recording {44100.0};

    for (auto n = 7; n < 5000; ++n)
        recording.push(1.0 + (n / 8) * 4096 / 44100.0, 512);

    check(recording.numGaps == 0);
};

auto tHugeBursts = test("SoundTimeline/settlesWithBurstsBeyondTheTolerance") = []
{
    auto recording = Recording {44100.0};

    for (auto n = 31; n < 20000; ++n)
        recording.push(1.0 + (n / 32) * 16384 / 44100.0, 512);

    check(recording.numGaps <= 1);
};

auto tBegin = test("SoundTimeline/beginsWithTheFirstBlockUnlessItIsLate") = []
{
    for (auto seconds: {0.0, 0.05, 0.15})
        check(Recording {48000.0}.push(seconds, 480) == 0.0);

    check(isNear(Recording {48000.0}.push(3.0, 480), 3.0));
};

auto tGap = test("SoundTimeline/putsABlockAfterAGapWhereItArrives") = []
{
    for (auto gap: {0.25, 1.0, 600.0})
    {
        auto recording = Recording {96000.0};
        recording.push(0.5, 960);
        check(isNear(recording.push(0.51 + gap, 960), 0.51 + gap));
        check(isNear(recording.push(0.52 + gap, 960), 0.52 + gap));
        check(recording.numGaps == 1);
    }
};

// Each is too short to be told from jitter.
auto tShortGaps = test("SoundTimeline/makesUpForShortGapsThatAddUp") = []
{
    auto recording = Recording {48000.0};
    auto time = 0.0;

    for (auto n = 0; n < 1000; ++n)
    {
        time += n % 10 == 0 ? 0.06 : 0.01;
        auto start = recording.push(time, 480);
        check(std::abs(start - time) <= SoundTimeline::toleranceSeconds + 0.001);
    }

    // 99 times 0.05 s, made up for once more than 0.2 s are missing.
    check(recording.numGaps >= 19 && recording.numGaps <= 24);
};

auto tDrift = test("SoundTimeline/correctsASlowClockRarely") = []
{
    auto recording = Recording {48000.0};
    constexpr auto slowness = 1.0001;
    auto time = 0.0;
    auto start = 0.0;

    while (time < 3.0 * 3600.0)
    {
        start = recording.push(time, 512);
        time += slowness * 512.0 / 48000.0;
    }

    // 1.08 s in all.
    check(recording.numGaps == 5);
    check(std::abs(start - time) < SoundTimeline::toleranceSeconds + 0.02);
};

auto tEnd = test("SoundTimeline/fillsUpToTheEnd") = []
{
    auto timeline = SoundTimeline {48000.0};
    timeline.addSound(48000);
    check(timeline.getMissingFrames(1.1) == 0);
    check(timeline.getMissingFramesAtEnd(1.1) == 4800);
    check(timeline.getMissingFramesAtEnd(0.9) == 0);
};

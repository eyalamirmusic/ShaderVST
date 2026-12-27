#include <ShaderVST/Render/BandFollower.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <vector>

using namespace nano;
using namespace ShaderVST;

namespace
{
constexpr auto sampleRate = 48000.0;
constexpr auto blockSize = 512;

constexpr auto options = AnalyzerOptions {.minFrequency = 30.0,
                                          .maxFrequency = 16000.0,
                                          .minDecibels = -60.0,
                                          .maxDecibels = 0.0,
                                          .tiltDecibelsPerOctave = 0.0};

using Samples = std::vector<float>;

double getBandFrequency(int band, int numBands)
{
    auto octaves = std::log2(options.maxFrequency / options.minFrequency);
    return options.minFrequency * std::exp2(octaves * (band + 0.5) / numBands);
}

Samples makeSine(double frequency, float gain, double seconds)
{
    auto samples = Samples(static_cast<std::size_t>(seconds * sampleRate));

    auto step = 2.0 * std::numbers::pi * frequency / sampleRate;

    for (auto i = std::size_t {0}; i < samples.size(); ++i)
        samples[i] = gain * static_cast<float>(std::sin(step * i));

    return samples;
}

void play(BandFollower& follower,
          const Samples& left,
          const Samples& right,
          const AnalyzerOptions& used = options)
{
    auto numSamples = static_cast<int>(left.size());

    for (auto start = 0; start < numSamples; start += blockSize)
    {
        auto count = std::min(blockSize, numSamples - start);
        follower.addSamples({left.data() + start, count},
                            {right.data() + start, count},
                            sampleRate,
                            used);
    }
}

int getLoudestBand(std::span<const float> levels)
{
    return static_cast<int>(std::max_element(levels.begin(), levels.end())
                            - levels.begin());
}
} // namespace

auto tEveryBand = test("BandFollower/hearsEachBandWhereTheAnalyzerPutsIt") = []
{
    for (auto numBands: {16, 24, BandFollower::defaultNumBands})
        for (auto band = 0; band < numBands; ++band)
        {
            auto follower = BandFollower {numBands};
            auto sine = makeSine(getBandFrequency(band, numBands), 1.f, 0.5);
            play(follower, sine, sine);

            auto levels = follower.getLevels();
            check(static_cast<int>(levels.size()) == numBands);
            check(getLoudestBand(levels) == band);
            check(levels[static_cast<std::size_t>(band)] > 0.96f);
        }
};

auto tDecibels = test("BandFollower/usesTheDecibelRangeAndTilt") = []
{
    constexpr auto middle = 16;
    auto frequency = getBandFrequency(middle, BandFollower::defaultNumBands);
    auto sine = makeSine(frequency, 0.0316f, 1.0);

    auto flat = BandFollower {};
    play(flat, sine, sine);
    check(std::abs(flat.getLevels()[middle] - 0.5f) < 0.03f);

    auto tilted = options;
    tilted.tiltDecibelsPerOctave = 6.0;
    auto follower = BandFollower {};
    play(follower, sine, sine, tilted);
    auto expected =
        0.5 + 6.0 * std::log2(frequency / Analyzer::tiltPivotFrequency) / 60.0;
    check(std::abs(follower.getLevels()[middle] - expected) < 0.03);
};

auto tSeparation = test("BandFollower/keepsBassOutOfTheTreble") = []
{
    auto follower = BandFollower {};
    auto sine = makeSine(60.0, 0.5f, 0.5);
    play(follower, sine, sine);
    check(getBandLevel(follower.getLevels(), 0.1f) > 0.7f);
    check(getBandLevel(follower.getLevels(), 0.6f) < 0.05f);
    check(getBandLevel(follower.getLevels(), 1.f) == 0.f);
};

auto tOpposite = test("BandFollower/hearsBothChannelsInOppositePhase") = []
{
    auto left = makeSine(440.0, 0.5f, 0.3);
    auto right = left;

    for (auto& sample: right)
        sample = -sample;

    auto same = BandFollower {};
    auto opposite = BandFollower {};
    play(same, left, left);
    play(opposite, left, right);
    check(std::ranges::equal(same.getLevels(), opposite.getLevels()));
};

auto tTiming = test("BandFollower/hitsAtOnceAndFallsToSilence") = []
{
    auto follower = BandFollower {};
    auto kick = makeSine(55.0, 1.f, 0.05);
    play(follower, kick, kick);
    check(getBandLevel(follower.getLevels(), 0.1f) > 0.6f);

    auto silence = Samples(static_cast<std::size_t>(sampleRate * 4.0));
    play(follower, silence, silence);
    check(*std::ranges::max_element(follower.getLevels()) < 0.001f);
};

auto tBadInput = test("BandFollower/staysFiniteWithBadInput") = []
{
    auto follower = BandFollower {};
    auto bad = makeSine(1000.0, 1.f, 0.1);
    bad[5] = std::numeric_limits<float>::quiet_NaN();
    bad[6] = std::numeric_limits<float>::infinity();
    play(follower, bad, bad);
    follower.addSamples({bad.data(), 64}, {bad.data(), 64}, 0.0, options);
    follower.addSamples({bad.data(), 64}, {bad.data(), 64}, 8000.0, options);

    for (auto level: follower.getLevels())
        check(level >= 0.f && level <= 1.f);
};

auto tLookup = test("BandFollower/looksUpBetweenBands") = []
{
    constexpr float levels[] = {0.f, 1.f, 0.5f};
    check(getBandLevel(levels, -1.f) == 0.f);
    check(getBandLevel(levels, 0.25f) == 0.5f);
    check(getBandLevel(levels, 0.75f) == 0.75f);
    check(getBandLevel(levels, 2.f) == 0.5f);
    check(getBandLevel({}, 0.5f) == 0.f);
};

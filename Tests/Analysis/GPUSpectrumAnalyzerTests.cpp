#include <ShaderVST/Analysis/Analysis.h>

#include <eacp/TestSupport/GPUBuffers.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <limits>
#include <numbers>
#include <vector>

namespace GPUSpectrumAnalyzerTests
{
using namespace nano;
using namespace eacp::GPU;

using ShaderVST::GPUSpectrumAnalyzer;
using ShaderVST::GPUSpectrumOptions;

namespace
{
using Values = std::vector<float>;

constexpr auto sampleRate = 48000.0;
constexpr auto frameSamples = 800;
constexpr auto frameSeconds = frameSamples / sampleRate;
constexpr auto windowSamples = 16384;

// What a Hann window loses halfway between two bins, and a little rounding.
constexpr auto sineTolerance = 1.6;

bool canRunOnGPU()
{
    auto& device = Device::shared();
    auto canRun = device.isValid() && device.supportsReadback();
    std::puts(canRun ? "Ran on the GPU" : "Skipped: no GPU to read back from");
    return canRun;
}

Values makeSine(double frequency, int size, double gain = 1.0)
{
    auto signal = Values(static_cast<std::size_t>(size));

    for (auto i = 0; i < size; ++i)
        signal[static_cast<std::size_t>(i)] = static_cast<float>(
            gain * std::sin(2.0 * std::numbers::pi * frequency * i / sampleRate));

    return signal;
}

Values makeSilence(int size)
{
    return Values(static_cast<std::size_t>(size));
}

Values mixOf(const Values& a, const Values& b)
{
    auto sum = a;

    for (auto i = std::size_t {0}; i < sum.size(); ++i)
        sum[i] += b[i];

    return sum;
}

MakeASound::ConstChannel getChannel(const Values& signal)
{
    return {signal.data(), static_cast<int>(signal.size())};
}

void run(GPUSpectrumAnalyzer& analyzer, double deltaSeconds)
{
    auto commands = Device::shared().makeCommandBuffer();

    {
        auto pass = commands.beginCompute();
        analyzer.encode(pass, deltaSeconds);
    }

    commands.commit();
}

void run(GPUSpectrumAnalyzer& analyzer, const Values& signal, double deltaSeconds)
{
    analyzer.addSamples(getChannel(signal), sampleRate);
    run(analyzer, deltaSeconds);
}

void run(GPUSpectrumAnalyzer& analyzer,
         const Values& left,
         const Values& right,
         double deltaSeconds)
{
    analyzer.addSamples(getChannel(left), getChannel(right), sampleRate);
    run(analyzer, deltaSeconds);
}

Values readBack(const Buffer& buffer, int size)
{
    auto values = eacp::Testing::readBack<float>(buffer, size);
    return {values.begin(), values.end()};
}

Values readLevels(const GPUSpectrumAnalyzer& analyzer)
{
    return readBack(analyzer.getLevels(), analyzer.getOptions().numBands);
}

Values readPeaks(const GPUSpectrumAnalyzer& analyzer)
{
    return readBack(analyzer.getPeaks(), analyzer.getOptions().numBands);
}

Values readStereoLevels(const GPUSpectrumAnalyzer& analyzer)
{
    return readBack(analyzer.getStereoLevels(), analyzer.getOptions().numBands * 2);
}

Values readOnsets(const GPUSpectrumAnalyzer& analyzer)
{
    return readBack(analyzer.getOnsets(), GPUSpectrumAnalyzer::numOnsetValues);
}

float at(const Values& values, int index)
{
    return values[static_cast<std::size_t>(index)];
}

int getBandOf(double frequency, const GPUSpectrumOptions& options)
{
    auto range = std::log(options.maxFrequency / options.minFrequency);
    return static_cast<int>(std::log(frequency / options.minFrequency) / range
                            * options.numBands);
}

int getLoudestBand(const Values& levels)
{
    return static_cast<int>(std::ranges::max_element(levels) - levels.begin());
}

double getDecibels(float level, const GPUSpectrumOptions& options)
{
    return options.minDecibels + level * (options.maxDecibels - options.minDecibels);
}

bool isNear(double value, double expected, double tolerance)
{
    return std::abs(value - expected) <= tolerance;
}

bool isSilent(const Values& values)
{
    return std::ranges::all_of(values, [](float value) { return value == 0.f; });
}

bool areLevels(const Values& values)
{
    return std::ranges::all_of(
        values, [](float value) { return value >= 0.f && value <= 1.f; });
}

GPUSpectrumOptions makeInstantOptions()
{
    auto options = GPUSpectrumOptions {};
    options.attackSeconds = 0.0;
    options.releaseSeconds = 0.0;
    options.historyRowSeconds = 0.0;
    options.tiltDecibelsPerOctave = 0.0;
    return options;
}

double getValleyBetween(const Values& levels,
                        double lowFrequency,
                        double highFrequency,
                        const GPUSpectrumOptions& options)
{
    auto low = getBandOf(lowFrequency, options);
    auto high = getBandOf(highFrequency, options);
    auto lowest = *std::min_element(levels.begin() + low, levels.begin() + high + 1);
    auto quieterTone = std::min(at(levels, low), at(levels, high));
    return getDecibels(quieterTone, options) - getDecibels(lowest, options);
}

double readValleyOfTwoTones(int bassFftSize)
{
    auto options = makeInstantOptions();
    options.bassFftSize = bassFftSize;
    auto analyzer = GPUSpectrumAnalyzer {options};
    auto tones = mixOf(makeSine(60.0, windowSamples, 0.4),
                       makeSine(74.0, windowSamples, 0.4));

    run(analyzer, tones, frameSeconds);
    return getValleyBetween(readLevels(analyzer), 60.0, 74.0, options);
}

struct OnsetRun
{
    int numOnsets = 0;
    float largestPhase = 0.f;
    Values last;
};

// Feeds the signal a frame at a time, counting the onsets from firstCounted on.
OnsetRun runOnsets(GPUSpectrumAnalyzer& analyzer,
                   const Values& signal,
                   double firstCounted)
{
    auto result = OnsetRun {};
    auto numFrames = static_cast<int>(signal.size()) / frameSamples;

    for (auto frame = 0; frame < numFrames; ++frame)
    {
        auto samples = signal.data() + frame * frameSamples;
        analyzer.addSamples({samples, frameSamples}, sampleRate);
        run(analyzer, frameSeconds);
        result.last = readOnsets(analyzer);

        if (frame * frameSeconds < firstCounted)
            continue;

        auto age = at(result.last, GPUSpectrumAnalyzer::onsetAgeSeconds);
        auto phase = at(result.last, GPUSpectrumAnalyzer::onsetBeatPhase);
        result.numOnsets += age == 0.f ? 1 : 0;
        result.largestPhase = std::max(result.largestPhase, phase);
    }

    return result;
}

Values makeImpulseTrain(double seconds, double interval, int impulseSamples)
{
    auto signal = makeSilence(static_cast<int>(seconds * sampleRate));
    auto spacing = static_cast<std::size_t>(interval * sampleRate);
    auto length = static_cast<std::size_t>(impulseSamples);

    for (auto start = spacing; start + length < signal.size(); start += spacing)
        std::fill_n(
            signal.begin() + static_cast<std::ptrdiff_t>(start), length, 1.f);

    return signal;
}
} // namespace

auto tOptions = test("GPUSpectrumAnalyzer/refusesInvalidOptions") = []
{
    auto isValidWith = [](auto change)
    {
        auto options = GPUSpectrumOptions {};
        change(options);
        return options.isValid();
    };

    check(GPUSpectrumOptions {}.isValid());
    check(isValidWith([](auto& options) { options.bassFftSize = 0; }));
    check(!isValidWith([](auto& options) { options.fftSize = 1000; }));
    check(!isValidWith([](auto& options) { options.bassFftSize = 10000; }));
    check(!isValidWith([](auto& options) { options.bassCrossoverFrequency = 0.0; }));
    check(!isValidWith([](auto& options) { options.peakHoldSeconds = -1.0; }));
    check(!isValidWith([](auto& options) { options.minDecibels = -201.0; }));
};

auto tSines = test("GPUSpectrumAnalyzer/sineReadsItsBandAndLevel") = []
{
    if (!canRunOnGPU())
        return;

    constexpr auto gain = 0.25;
    auto expected = 20.0 * std::log10(gain);

    for (auto frequency: {40.0, 63.0, 150.0, 200.0, 280.0, 1000.0, 5000.0, 15000.0})
    {
        auto analyzer = GPUSpectrumAnalyzer {makeInstantOptions()};
        auto& options = analyzer.getOptions();
        check(analyzer.isValid());

        run(analyzer, makeSine(frequency, windowSamples, gain), frameSeconds);

        auto levels = readLevels(analyzer);
        auto loudest = getLoudestBand(levels);

        check(std::abs(loudest - getBandOf(frequency, options)) <= 1);
        check(isNear(
            getDecibels(at(levels, loudest), options), expected, sineTolerance));
    }
};

auto tBassTones = test("GPUSpectrumAnalyzer/longFFTSeparatesBassTones") = []
{
    if (!canRunOnGPU())
        return;

    check(readValleyOfTwoTones(16384) > 6.0);
    check(readValleyOfTwoTones(0) < 1.0);
};

auto tTransients = test("GPUSpectrumAnalyzer/trebleFollowsTheShortFFT") = []
{
    if (!canRunOnGPU())
        return;

    auto analyzer = GPUSpectrumAnalyzer {makeInstantOptions()};
    run(analyzer, makeSine(3000.0, windowSamples), frameSeconds);
    run(analyzer, makeSilence(analyzer.getOptions().fftSize), frameSeconds);

    auto levels = readLevels(analyzer);
    check(at(levels, getBandOf(3000.0, analyzer.getOptions())) == 0.f);
};

auto tTilt = test("GPUSpectrumAnalyzer/tiltAddsDecibelsPerOctave") = []
{
    if (!canRunOnGPU())
        return;

    auto analyzer = GPUSpectrumAnalyzer {makeInstantOptions()};
    auto& options = analyzer.getOptions();
    auto tones = Values(static_cast<std::size_t>(windowSamples));

    for (auto frequency: {125.0, 1000.0, 8000.0})
        tones = mixOf(tones, makeSine(frequency, windowSamples, 0.01));

    run(analyzer, tones, frameSeconds);
    auto flat = readLevels(analyzer);

    analyzer.setTiltDecibelsPerOctave(3.0);
    check(options.tiltDecibelsPerOctave == 3.0);
    run(analyzer, frameSeconds);
    auto tilted = readLevels(analyzer);

    for (auto frequency: {125.0, 1000.0, 8000.0})
    {
        auto band = getBandOf(frequency, options);
        auto added = getDecibels(at(tilted, band), options)
                     - getDecibels(at(flat, band), options);
        auto octaves = std::log2(analyzer.getBandFrequency(band)
                                 / GPUSpectrumAnalyzer::tiltPivotFrequency);
        check(isNear(added, 3.0 * octaves, 0.05));
    }
};

auto tPeaks = test("GPUSpectrumAnalyzer/peaksHoldThenFall") = []
{
    if (!canRunOnGPU())
        return;

    auto analyzer = GPUSpectrumAnalyzer {makeInstantOptions()};
    auto& options = analyzer.getOptions();
    auto band = getBandOf(1000.0, options);
    analyzer.setPeakHoldSeconds(0.45);
    analyzer.setPeakFallDecibelsPerSecond(20.0);

    run(analyzer, makeSine(1000.0, windowSamples, 0.5), 0.1);
    auto held = at(readPeaks(analyzer), band);
    check(held > 0.5f);

    run(analyzer, makeSilence(windowSamples), 0.1);

    for (auto i = 0; i < 3; ++i)
        run(analyzer, 0.1);

    check(at(readLevels(analyzer), band) == 0.f);
    check(at(readPeaks(analyzer), band) == held);

    for (auto i = 0; i < 5; ++i)
        run(analyzer, 0.1);

    auto fallen = getDecibels(held, options)
                  - getDecibels(at(readPeaks(analyzer), band), options);
    check(isNear(fallen, 0.45 * 20.0, 0.05));

    run(analyzer, 10.0);
    check(isSilent(readPeaks(analyzer)));
};

auto tSmoothing = test("GPUSpectrumAnalyzer/settersChangeAttackAndRelease") = []
{
    if (!canRunOnGPU())
        return;

    auto analyzer = GPUSpectrumAnalyzer {makeInstantOptions()};
    auto band = getBandOf(1000.0, analyzer.getOptions());
    auto tone = makeSine(1000.0, windowSamples, 0.5);
    run(analyzer, tone, frameSeconds);
    auto full = at(readLevels(analyzer), band);

    analyzer.setReleaseSeconds(0.1);
    run(analyzer, makeSilence(windowSamples), 0.1);
    check(isNear(at(readLevels(analyzer), band), full * std::exp(-1.0), 0.001));

    analyzer.setReleaseSeconds(0.0);
    run(analyzer, frameSeconds);
    analyzer.setAttackSeconds(0.1);
    run(analyzer, tone, 0.1);
    check(isNear(
        at(readLevels(analyzer), band), full * (1.0 - std::exp(-1.0)), 0.001));

    analyzer.setAttackSeconds(-1.0);
    check(analyzer.getOptions().attackSeconds == 0.1);
};

auto tRange = test("GPUSpectrumAnalyzer/setDecibelRangeRescalesLevels") = []
{
    if (!canRunOnGPU())
        return;

    auto analyzer = GPUSpectrumAnalyzer {makeInstantOptions()};
    auto& options = analyzer.getOptions();
    auto band = getBandOf(1000.0, options);
    run(analyzer, makeSine(1000.0, windowSamples, 0.1), frameSeconds);
    auto decibels = getDecibels(at(readLevels(analyzer), band), options);

    analyzer.setDecibelRange(-60.0, -10.0);
    run(analyzer, frameSeconds);
    check(isNear(
        getDecibels(at(readLevels(analyzer), band), options), decibels, 0.01));

    analyzer.setDecibelRange(0.0, -10.0);
    check(options.minDecibels == -60.0);
    check(options.maxDecibels == -10.0);
};

auto tSilence = test("GPUSpectrumAnalyzer/silenceDecaysToNothing") = []
{
    if (!canRunOnGPU())
        return;

    auto options = GPUSpectrumOptions {};
    options.minDecibels = -200.0;
    auto analyzer = GPUSpectrumAnalyzer {options};
    run(analyzer, makeSine(100.0, windowSamples), frameSeconds);
    check(!isSilent(readLevels(analyzer)));

    run(analyzer, makeSilence(windowSamples), frameSeconds);

    for (auto i = 0; i < 300; ++i)
        run(analyzer, 0.1);

    check(isSilent(readLevels(analyzer)));
    check(isSilent(readPeaks(analyzer)));
    check(isSilent(readStereoLevels(analyzer)));
    check(isSilent(
        readBack(analyzer.getHistory(), options.numBands * options.numHistoryRows)));
    check(isSilent(
        readBack(analyzer.getEnergies(), GPUSpectrumAnalyzer::numEnergies)));
    check(at(readOnsets(analyzer), GPUSpectrumAnalyzer::onsetPulse) == 0.f);
};

auto tNonFinite = test("GPUSpectrumAnalyzer/nonFiniteSamplesBecomeZero") = []
{
    if (!canRunOnGPU())
        return;

    using Limits = std::numeric_limits<float>;
    auto analyzer = GPUSpectrumAnalyzer {makeInstantOptions()};
    auto broken = makeSilence(windowSamples);

    for (auto i = std::size_t {0}; i + 3 < broken.size(); i += 4)
    {
        broken[i] = Limits::quiet_NaN();
        broken[i + 1] = Limits::infinity();
        broken[i + 2] = -Limits::infinity();
        broken[i + 3] = Limits::denorm_min();
    }

    run(analyzer, broken, broken, frameSeconds);
    check(isSilent(readLevels(analyzer)));
    check(isSilent(readBack(analyzer.getWaveform(), 4096)));
    check(isSilent(readBack(analyzer.getStereoWaveform(), 8192)));

    auto loud = Values(static_cast<std::size_t>(windowSamples), Limits::max());
    run(analyzer, loud, frameSeconds);
    check(areLevels(readLevels(analyzer)));
    check(std::ranges::all_of(readOnsets(analyzer),
                              [](float value) { return std::isfinite(value); }));
};

auto tPanning = test("GPUSpectrumAnalyzer/stereoLevelsFollowPanning") = []
{
    if (!canRunOnGPU())
        return;

    auto analyzer = GPUSpectrumAnalyzer {makeInstantOptions()};
    auto& options = analyzer.getOptions();
    auto low = getBandOf(80.0, options);
    auto high = getBandOf(2000.0, options);
    auto left = makeSine(80.0, windowSamples, 0.5);
    auto right = makeSine(2000.0, windowSamples, 0.5);
    run(analyzer, left, right, frameSeconds);

    auto stereo = readStereoLevels(analyzer);
    auto levels = readLevels(analyzer);
    auto numBands = options.numBands;

    check(isNear(getDecibels(at(stereo, low), options), -6.0, sineTolerance));
    check(at(stereo, numBands + low) < 0.4f);
    check(at(stereo, high) < 0.4f);
    check(isNear(
        getDecibels(at(stereo, numBands + high), options), -6.0, sineTolerance));
    check(isNear(getDecibels(at(stereo, low), options)
                     - getDecibels(at(levels, low), options),
                 3.0,
                 0.05));

    auto waveform = readBack(analyzer.getWaveform(), options.fftSize);
    auto pairs = readBack(analyzer.getStereoWaveform(), options.fftSize * 2);
    auto firstSample = left.size() - waveform.size();
    auto areInterleaved = true;

    for (auto i = std::size_t {0}; i < waveform.size(); ++i)
    {
        auto expectedLeft = left[firstSample + i];
        auto expectedRight = right[firstSample + i];
        areInterleaved &= std::abs(pairs[i * 2] - expectedLeft) < 1.0e-6f;
        areInterleaved &= std::abs(pairs[i * 2 + 1] - expectedRight) < 1.0e-6f;
        areInterleaved &=
            std::abs(waveform[i] - (expectedLeft + expectedRight) * 0.5f) < 1.0e-6f;
    }

    check(areInterleaved);
};

auto tOppositePhase = test("GPUSpectrumAnalyzer/oppositePhaseIsNotLost") = []
{
    if (!canRunOnGPU())
        return;

    auto analyzer = GPUSpectrumAnalyzer {makeInstantOptions()};
    auto& options = analyzer.getOptions();
    run(analyzer,
        makeSine(1000.0, windowSamples, 0.5),
        makeSine(1000.0, windowSamples, -0.5),
        frameSeconds);

    auto level = at(readLevels(analyzer), getBandOf(1000.0, options));
    check(isNear(getDecibels(level, options), -6.0, sineTolerance));
};

auto tMonoAfterStereo = test("GPUSpectrumAnalyzer/monoReplacesStereo") = []
{
    if (!canRunOnGPU())
        return;

    auto analyzer = GPUSpectrumAnalyzer {makeInstantOptions()};
    auto numBands = analyzer.getOptions().numBands;
    run(analyzer,
        makeSine(80.0, windowSamples),
        makeSilence(windowSamples),
        frameSeconds);

    auto half = makeSine(500.0, windowSamples / 2);
    run(analyzer, half, frameSeconds);
    auto mixed = readStereoLevels(analyzer);
    check(!std::equal(
        mixed.begin(), mixed.begin() + numBands, mixed.begin() + numBands));

    run(analyzer, half, frameSeconds);
    auto stereo = readStereoLevels(analyzer);
    check(!isSilent(stereo));
    check(std::equal(
        stereo.begin(), stereo.begin() + numBands, stereo.begin() + numBands));
};

auto tHistory = test("GPUSpectrumAnalyzer/historyKeepsTheNewestLevels") = []
{
    if (!canRunOnGPU())
        return;

    auto analyzer = GPUSpectrumAnalyzer {makeInstantOptions()};
    auto& options = analyzer.getOptions();
    run(analyzer, makeSine(1000.0, windowSamples), frameSeconds);
    auto older = readLevels(analyzer);
    auto olderRow = analyzer.getNewestHistoryRow();
    run(analyzer, makeSine(100.0, windowSamples), frameSeconds);
    auto newer = readLevels(analyzer);

    auto history =
        readBack(analyzer.getHistory(), options.numBands * options.numHistoryRows);
    auto isRow = [&](int row, const Values& levels)
    {
        return std::equal(
            levels.begin(), levels.end(), history.begin() + row * options.numBands);
    };

    check(analyzer.getNewestHistoryRow() == olderRow + 1);
    check(isRow(olderRow, older));
    check(isRow(olderRow + 1, newer));
};

auto tImpulses = test("GPUSpectrumAnalyzer/impulseTrainTriggersOnsets") = []
{
    if (!canRunOnGPU())
        return;

    for (auto impulseSamples: {1, 200})
    {
        auto analyzer = GPUSpectrumAnalyzer {};
        auto train = makeImpulseTrain(6.0, 0.5, impulseSamples);
        auto result = runOnsets(analyzer, train, 0.0);

        check(result.numOnsets == 11);
        check(result.largestPhase > 0.85f);
        check(isNear(
            at(result.last, GPUSpectrumAnalyzer::onsetBeatSeconds), 0.5, 0.02));
    }
};

auto tSteadyTone = test("GPUSpectrumAnalyzer/steadyToneTriggersNoOnsets") = []
{
    if (!canRunOnGPU())
        return;

    for (auto frequency: {40.0, 55.0, 100.0, 1000.0})
    {
        auto analyzer = GPUSpectrumAnalyzer {};
        auto tone = makeSine(frequency, static_cast<int>(4.0 * sampleRate), 0.5);
        auto result = runOnsets(analyzer, tone, 0.5);

        check(result.numOnsets == 0);
        check(at(result.last, GPUSpectrumAnalyzer::onsetPulse) == 0.f);
        check(at(result.last, GPUSpectrumAnalyzer::onsetBeatSeconds) == 0.f);
    }
};
} // namespace GPUSpectrumAnalyzerTests

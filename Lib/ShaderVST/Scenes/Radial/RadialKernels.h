#pragma once

#include <ShaderVST/Render/Analyzer.h>

#include <eacp/GPU/GPU.h>

#include <algorithm>

namespace ShaderVST::Radial
{
using namespace eacp::GPU;

inline constexpr auto numKnots = 32;

inline constexpr auto numContourPoints = 96;
inline constexpr auto samplesPerContourPoint = 14;
inline constexpr auto triggerSearch = 1536;

inline constexpr auto numWaves = 6;
inline constexpr auto longestWaveSeconds = 60.f;

// Smooths rows of the history, from firstRow on, into numKnots each.
struct KnotsKernel final : ComputeProgram
{
    KnotsKernel(int numBandsToUse, int numRowsToUse)
        : numBands(numBandsToUse)
        , numRows(numRowsToUse)
    {
        compile();
    }

    void define() override
    {
        constexpr auto knotsPerRow = static_cast<unsigned>(numKnots);

        auto bandsPerKnot = std::max(numBands / numKnots, 1);
        auto thread = threadId();
        auto knot = thread % knotsPerRow;
        auto row =
            (firstRow + thread / knotsPerRow) % static_cast<unsigned>(numRows);
        auto firstBand = toFloat(knot) * static_cast<float>(bandsPerKnot);
        auto rowStart = row * static_cast<unsigned>(numBands);

        auto firstOffset = -(bandsPerKnot / 2);
        auto numOffsets = bandsPerKnot * 2;
        auto middle = static_cast<float>(firstOffset)
                      + static_cast<float>(numOffsets - 1) * 0.5f;

        auto levelAt = [&](int offset)
        {
            auto fromMiddle = (static_cast<float>(offset) - middle) * smoothing;
            auto band = clamp(firstBand + middle + fromMiddle,
                              0.f,
                              static_cast<float>(numBands - 1));
            return history[rowStart + toUInt(band + 0.25f)];
        };

        auto sum = levelAt(firstOffset);
        auto highest = sum;

        for (auto index = 1; index < numOffsets; ++index)
        {
            auto level = levelAt(firstOffset + index);
            sum = sum + level;
            highest = max(highest, level);
        }

        auto mean = sum * (1.f / static_cast<float>(numOffsets));
        write(
            knots, row * knotsPerRow + knot, mix(mean, highest, 0.45f / smoothing));
    }

    int numBands;
    int numRows;

    Uniform<InputBuffer> history;
    Uniform<OutputBuffer> knots;
    Uniform<UInt> firstRow;
    Uniform<Float> smoothing; // 1 for the finest detail, more for a wider curve

    EACP_SHADER(history, knots, firstRow, smoothing)
};

// Finds the steepest rise through zero of the smoothed waveform.
struct TriggerKernel final : ComputeProgram
{
    TriggerKernel() { compile(); }

    void define() override
    {
        auto smoothed = var(0.f);
        auto slower = var(0.f);
        auto steepest = var(0.f);
        auto found = var(0u);
        auto index = var(0u);

        auto visitSample = [&]
        {
            auto before = var(slower.get());
            smoothed = mix(smoothed.get(), waveform[index.get()], 0.02f);
            slower = mix(slower.get(), smoothed.get(), 0.02f);
            auto rise = slower.get() - before.get();
            auto crosses = before.get() <= 0.f && slower.get() > 0.f;

            ifThen(crosses && rise > steepest.get(),
                   [&]
                   {
                       steepest = rise;
                       found = index.get();
                   });

            index += 1u;
        };

        loop(index.get() < static_cast<unsigned>(triggerSearch), visitSample);
        write(trigger, threadId(), toFloat(found.get()));
    }

    Uniform<InputBuffer> waveform;
    Uniform<OutputBuffer> trigger;

    EACP_SHADER(waveform, trigger)
};

struct ContourKernel final : ComputeProgram
{
    explicit ContourKernel(int numSamplesToUse)
        : numSamples(numSamplesToUse)
    {
        compile();
    }

    void define() override
    {
        constexpr auto numTaps = 12;
        constexpr auto tapSpacing = samplesPerContourPoint * 3 / numTaps;

        auto point = threadId();
        auto first = toUInt(trigger[point * 0u] + 0.5f)
                     + point * static_cast<unsigned>(samplesPerContourPoint);

        auto sampleAt = [&](int offset)
        {
            return waveform[min(first + static_cast<unsigned>(offset),
                                static_cast<unsigned>(numSamples - 1))];
        };

        auto sum = sampleAt(0);

        for (auto tap = 1; tap < numTaps; ++tap)
            sum = sum + sampleAt(tap * tapSpacing);

        auto driven = sum * (4.5f / static_cast<float>(numTaps));
        auto limited = driven / (1.f + abs(driven));
        write(contour, point, mix(limited, contour[point], kept));
    }

    int numSamples;

    Uniform<InputBuffer> waveform;
    Uniform<InputBuffer> trigger;
    Uniform<OutputBuffer> contour;
    Uniform<Float> kept;

    EACP_SHADER(waveform, trigger, contour, kept)
};

// Keeps the ages in seconds of the last numWaves onsets, newest first.
struct WavesKernel final : ComputeProgram
{
    WavesKernel() { compile(); }

    void define() override
    {
        auto first = threadId() * 0u;
        auto onsetAge =
            var(onsets[first + static_cast<unsigned>(Analyzer::onsetAgeSeconds)]);
        auto newest = var(ages[first]);
        auto isNew = onsetAge.get() < newest.get() - 0.001f;

        auto getOlder = [&](const Float& age)
        { return min(age + delta, longestWaveSeconds); };

        for (auto index = numWaves - 1; index > 0; --index)
        {
            auto slot = first + static_cast<unsigned>(index);
            auto kept = var(ages[slot]);
            auto newer = var(ages[slot - 1u]);
            write(ages, slot, getOlder(select(isNew, newer.get(), kept.get())));
        }

        write(ages, first, select(isNew, onsetAge.get(), getOlder(newest.get())));
    }

    Uniform<InputBuffer> onsets;
    Uniform<OutputBuffer> ages;
    Uniform<Float> delta;

    EACP_SHADER(onsets, ages, delta)
};

} // namespace ShaderVST::Radial

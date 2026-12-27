#pragma once

#include <ShaderVST/Render/Analyzer.h>
#include <ShaderVST/Render/ShaderHelpers.h>

namespace ShaderVST::TunnelDetail
{
using namespace eacp::GPU;

// In tunnel radii, except where a row or a panel is counted.
inline constexpr auto farthest = 44.f;
inline constexpr auto rowLength = 0.55f;
inline constexpr auto numRows = 84;
inline constexpr auto mostSegments = 96;
inline constexpr auto numRings = 4;

// From 0 at the floor's middle to 1 at the top, the same on both sides.
inline Float getFrequencyAround(const Float& around)
{
    return abs(around * 2.f - 1.f);
}

// The level of every panel in sight, from the history: a row for each step of depth
// and a value for each segment around. Averaged over the depth that a pixel covers,
// so that distant panels do not flicker. Dispatched over the panels.
struct PanelKernel final : BandShader<ComputeProgram>
{
    PanelKernel(int numBandsToUse, int numHistoryRowsToUse)
        : numBands(numBandsToUse)
        , numHistoryRows(numHistoryRowsToUse)
    {
        compile();
    }

    void define() override
    {
        auto thread = threadId();
        auto row = toFloat(thread / static_cast<unsigned>(mostSegments));
        auto segment = toFloat(thread % static_cast<unsigned>(mostSegments));

        auto depth = var((row + 0.5f - scroll) * rowLength);
        auto around = min((segment + 0.5f) / numSegments, 1.f);
        auto frequency = var(getFrequencyAround(around));
        auto reach = 0.9f / numSegments;
        auto band = var(
            floor(max(frequency.get() - reach, 0.f) * static_cast<float>(numBands)));
        auto lastBand = var(min(
            ceil(min(frequency.get() + reach, 1.f) * static_cast<float>(numBands)),
            static_cast<float>(numBands - 1)));

        auto covered = max(depth.get() * depth.get() * 0.0024f, rowLength * 0.8f);
        auto youngest = var(getAge(depth.get() - covered * 0.5f));
        auto oldest = var(getAge(depth.get() + covered * 0.5f));
        auto loudest = var(0.f);

        auto includeBand = [&]
        {
            auto position = (band.get() + 0.5f) / static_cast<float>(numBands);
            auto total = var(0.f);

            for (auto i = 0; i < numAges; ++i)
            {
                auto place =
                    (static_cast<float>(i) + 0.5f) / static_cast<float>(numAges);
                total += sampleHistory(history,
                                       position,
                                       mix(youngest.get(), oldest.get(), place),
                                       newestRow,
                                       numBands,
                                       numHistoryRows);
            }

            loudest = max(loudest.get(), total.get() / static_cast<float>(numAges));
            band += 1.f;
        };

        loop(band.get() <= lastBand.get(), includeBand);

        auto swell = sin(depth.get() * 0.42f - time * 1.1f + frequency.get() * 4.f);
        auto drift = sin(depth.get() * 0.17f + time * 0.6f - frequency.get() * 7.f);
        auto resting = 0.25f + swell * 0.10f + drift * 0.07f;

        write(panels, thread, max(loudest.get(), resting));
    }

    Float getAge(const Float& depth)
    {
        auto along = clamp((depth - 0.6f) / (farthest - 0.6f), 0.f, 1.f);
        return pow(along, 0.7f) * static_cast<float>(numHistoryRows - 1)
               - rowProgress;
    }

    static constexpr auto numAges = 4;

    int numBands;
    int numHistoryRows;

    Uniform<InputBuffer> history;
    Uniform<OutputBuffer> panels;
    Uniform<Float> newestRow;
    Uniform<Float> rowProgress;
    Uniform<Float> numSegments;
    Uniform<Float> scroll;
    Uniform<Float> time;

    EACP_SHADER(history, panels, newestRow, rowProgress, numSegments, scroll, time)
};

// The seconds since each of the last beats, newest first, then the analyzer's own age
// of the newest, which drops when there is another. Dispatched once.
struct RingKernel final : ComputeProgram
{
    static constexpr auto numValues = numRings + 1;
    static constexpr auto longGone = 60.f;

    RingKernel() { compile(); }

    void define() override
    {
        auto latest = var(onsets[static_cast<unsigned>(Analyzer::onsetAgeSeconds)]);
        auto previous = var(rings[static_cast<unsigned>(numRings)]);
        auto isNew = var(latest.get() < previous.get());

        for (auto i = numRings - 1; i > 0; --i)
        {
            auto slot = static_cast<unsigned>(i);
            auto older = var(rings[slot]);
            auto newer = var(rings[slot - 1u]);
            auto age = select(isNew.get(), newer.get(), older.get()) + delta;
            write(rings, threadId() + slot, min(age, longGone));
        }

        auto first = var(rings[0u]);
        write(rings,
              threadId(),
              select(isNew.get(), latest.get(), min(first.get() + delta, longGone)));
        write(rings, threadId() + static_cast<unsigned>(numRings), latest.get());
    }

    Uniform<InputBuffer> onsets;
    Uniform<OutputBuffer> rings;
    Uniform<Float> delta;

    EACP_SHADER(onsets, rings, delta)
};

} // namespace ShaderVST::TunnelDetail

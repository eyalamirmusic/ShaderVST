#pragma once

#include <eacp/GPU/GPU.h>

// Reading the analyzer's buffers. A position is from 0 to 1 over the frequency range,
// spaced logarithmically; numBands is Analyzer::getOptions().numBands.
namespace ShaderVST
{

// The slots of Analyzer::getEnergies().
namespace Energy
{
inline constexpr auto low = 0u;
inline constexpr auto mid = 1u;
inline constexpr auto high = 2u;
inline constexpr auto all = 3u;
} // namespace Energy

// Levels, peaks, or a row of the history starting at firstBand, interpolated between
// bands.
inline eacp::GPU::Float sampleBands(const eacp::GPU::InputBuffer& bands,
                                    const eacp::GPU::Float& position,
                                    int numBands,
                                    const eacp::GPU::UInt& firstBand)
{
    auto lastBand = static_cast<float>(numBands - 1);
    auto centred = eacp::GPU::clamp(
        position * static_cast<float>(numBands) - 0.5f, 0.f, lastBand);
    auto below = eacp::GPU::floor(centred);
    auto above = eacp::GPU::min(below + 1.f, lastBand);

    return eacp::GPU::mix(bands[firstBand + eacp::GPU::toUInt(below)],
                          bands[firstBand + eacp::GPU::toUInt(above)],
                          centred - below);
}

inline eacp::GPU::Float sampleBands(const eacp::GPU::InputBuffer& bands,
                                    const eacp::GPU::Float& position,
                                    int numBands)
{
    return sampleBands(bands, position, numBands, eacp::GPU::toUInt(position * 0.f));
}

// sampleBands through a cubic B-spline: no corners, for curves and surfaces. It
// lowers narrow peaks a little.
inline eacp::GPU::Float sampleBandsSmoothly(const eacp::GPU::InputBuffer& bands,
                                            const eacp::GPU::Float& position,
                                            int numBands)
{
    auto lastBand = static_cast<float>(numBands - 1);
    auto centred = eacp::GPU::clamp(
        position * static_cast<float>(numBands) - 0.5f, 0.f, lastBand);
    auto below = eacp::GPU::floor(centred);
    auto t = centred - below;
    auto rest = 1.f - t;

    auto bandAt = [&](float offset)
    {
        return bands[eacp::GPU::toUInt(
            eacp::GPU::clamp(below + offset, 0.f, lastBand))];
    };

    auto first = rest * rest * rest;
    auto second = t * t * (t * 3.f - 6.f) + 4.f;
    auto third = rest * rest * (rest * 3.f - 6.f) + 4.f;
    auto fourth = t * t * t;

    return (bandAt(-1.f) * first + bandAt(0.f) * second + bandAt(1.f) * third
            + bandAt(2.f) * fourth)
           * (1.f / 6.f);
}

// Derive a shader from BandShader<ShaderProgram> or BandShader<ComputeProgram> for the
// samplers that loop, which only a shader's own members can do.
template <typename Program>
struct BandShader : Program
{
    // The highest level between two positions, over every band in between: for a bar
    // or a ring that stands for a range.
    eacp::GPU::Float sampleLoudestBand(const eacp::GPU::InputBuffer& bands,
                                       const eacp::GPU::Float& from,
                                       const eacp::GPU::Float& to,
                                       int numBands)
    {
        auto count = static_cast<float>(numBands);
        auto loudest = this->var(eacp::GPU::max(sampleBands(bands, from, numBands),
                                                sampleBands(bands, to, numBands)));
        auto band =
            this->var(eacp::GPU::max(eacp::GPU::ceil(from * count - 0.5f), 0.f));
        auto end = this->var(eacp::GPU::min(to * count - 0.5f, count - 1.f));

        this->loop(band.get() <= end.get(),
                   [&]
                   {
                       loudest = eacp::GPU::max(
                           loudest.get(), bands[eacp::GPU::toUInt(band.get())]);
                       band = band.get() + 1.f;
                   });

        return loudest.get();
    }
};

// Analyzer::getHistory(), interpolated between bands and rows. The age is in rows, 0
// being the newest; newestRow is getNewestHistoryRow() as a Float uniform. A picture
// scrolls smoothly at an age of distance - getHistoryRowProgress().
inline eacp::GPU::Float sampleHistory(const eacp::GPU::InputBuffer& history,
                                      const eacp::GPU::Float& position,
                                      const eacp::GPU::Float& age,
                                      const eacp::GPU::Float& newestRow,
                                      int numBands,
                                      int numRows)
{
    auto oldest = static_cast<float>(numRows - 1);
    auto limited = eacp::GPU::clamp(age, 0.f, oldest);
    auto newer = eacp::GPU::floor(limited);

    auto rowAt = [&](const eacp::GPU::Float& wholeAge)
    {
        auto row = eacp::GPU::toUInt(newestRow + static_cast<float>(numRows)
                                     - wholeAge + 0.5f)
                   % static_cast<unsigned>(numRows);
        return sampleBands(
            history, position, numBands, row * static_cast<unsigned>(numBands));
    };

    return eacp::GPU::mix(
        rowAt(newer), rowAt(eacp::GPU::min(newer + 1.f, oldest)), limited - newer);
}

// Analyzer::getWaveform() at a position from 0, the oldest sample, to 1.
inline eacp::GPU::Float sampleWaveform(const eacp::GPU::InputBuffer& waveform,
                                       const eacp::GPU::Float& position,
                                       int numSamples)
{
    return sampleBands(waveform, position, numSamples);
}

} // namespace ShaderVST

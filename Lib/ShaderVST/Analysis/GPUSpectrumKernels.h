#pragma once

#include <eacp/GPU/GPU.h>

namespace ShaderVST::Detail
{
using namespace eacp::GPU;

class GPUSpectrumKernel : public ComputeProgram
{
protected:
    using Input = Uniform<InputBuffer>;
    using Output = Uniform<OutputBuffer>;
};

// A Hann window scaled so that a sine's magnitude is its amplitude. Dispatched over
// the FFT's samples.
struct GPUSpectrumWindowKernel final : GPUSpectrumKernel
{
    GPUSpectrumWindowKernel() { compile(); }

    void define() override
    {
        auto thread = threadId();
        auto raisedCosine = 1.f - cos(toFloat(thread) * radiansPerSample);
        auto gain = raisedCosine * scale;

        write(windowedLeft, thread, samples[firstLeft + thread] * gain);
        write(windowedRight, thread, samples[firstRight + thread] * gain);
    }

    Input samples;
    Output windowedLeft;
    Output windowedRight;
    Uniform<UInt> firstLeft;
    Uniform<UInt> firstRight;
    Uniform<Float> radiansPerSample;
    Uniform<Float> scale;

    EACP_SHADER(samples,
                windowedLeft,
                windowedRight,
                firstLeft,
                firstRight,
                radiansPerSample,
                scale)
};

// Dispatched over the waveform's samples.
struct GPUSpectrumWaveformKernel final : GPUSpectrumKernel
{
    GPUSpectrumWaveformKernel() { compile(); }

    void define() override
    {
        auto thread = threadId();
        auto left = samples[firstLeft + thread];
        auto right = samples[firstRight + thread];

        write(waveform, thread, (left + right) * 0.5f);
        write(stereoWaveform, thread * 2u, left);
        write(stereoWaveform, thread * 2u + 1u, right);
    }

    Input samples;
    Output waveform;
    Output stereoWaveform;
    Uniform<UInt> firstLeft;
    Uniform<UInt> firstRight;

    EACP_SHADER(samples, waveform, stereoWaveform, firstLeft, firstRight)
};

class GPUSpectrumPeakKernel : public GPUSpectrumKernel
{
protected:
    static Float getMagnitudeAt(const Input& magnitudes,
                                const Float& position,
                                const Float& lastBin)
    {
        auto below = toUInt(position);
        auto above = toUInt(min(floor(position) + 1.f, lastBin));
        return mix(magnitudes[below], magnitudes[above], fract(position));
    }

    // The highest point, between two positions in bins, of straight lines through the
    // bins. 0 from the last bin on.
    Float getPeakBetween(const Input& magnitudes,
                         const Float& lowerPosition,
                         const Float& upperPosition,
                         const Float& lastBin)
    {
        auto lower = var(min(lowerPosition, lastBin));
        auto upper = var(min(upperPosition, lastBin));
        auto peak = var(max(getMagnitudeAt(magnitudes, lower.get(), lastBin),
                            getMagnitudeAt(magnitudes, upper.get(), lastBin)));
        auto bin = var(toUInt(ceil(lower.get())));
        auto lastBinInside = var(toUInt(upper.get()));

        auto includeBin = [&]
        {
            peak = max(peak.get(), magnitudes[bin.get()]);
            bin += 1u;
        };

        loop(bin.get() <= lastBinInside.get(), includeBin);
        return select(lower.get() < lastBin, peak.get(), 0.f);
    }

    static Float getMeanPower(const Float& left, const Float& right)
    {
        return sqrt((left * left + right * right) * 0.5f);
    }
};

// Where each band's level is heading, from 0 to 1: numBands of both channels, of the
// left and of the right. Dispatched over the bands.
struct GPUSpectrumTargetsKernel final : GPUSpectrumPeakKernel
{
    static constexpr auto smallestMagnitude = 1.0e-10f;

    GPUSpectrumTargetsKernel() { compile(); }

    void define() override
    {
        auto band = threadId();
        auto index = toFloat(band);
        auto octave = firstOctave + (index + 0.5f) * octavesPerBand;
        auto shortWeight = var(
            clamp((octave - crossoverOctave) / crossfadeOctaves + 0.5f, 0.f, 1.f));
        auto lowerEdge = var(firstEdge * exp2(index * octavesPerBand));
        auto upperEdge = var(firstEdge * exp2((index + 1.f) * octavesPerBand));

        auto left = var(0.f);
        auto right = var(0.f);

        auto addTransform = [&](const Input& leftMagnitudes,
                                const Input& rightMagnitudes,
                                const Float& lower,
                                const Float& upper,
                                const Float& lastBin,
                                const Float& weight)
        {
            left += weight * getPeakBetween(leftMagnitudes, lower, upper, lastBin);
            right += weight * getPeakBetween(rightMagnitudes, lower, upper, lastBin);
        };

        auto addShort = [&]
        {
            addTransform(shortLeft,
                         shortRight,
                         lowerEdge.get(),
                         upperEdge.get(),
                         shortLastBin,
                         shortWeight.get());
        };

        auto addLong = [&]
        {
            addTransform(longLeft,
                         longRight,
                         lowerEdge.get() * longBinsPerShortBin,
                         upperEdge.get() * longBinsPerShortBin,
                         longLastBin,
                         1.f - shortWeight.get());
        };

        ifThen(shortWeight.get() > 0.f, addShort);
        ifThen(shortWeight.get() < 1.f, addLong);

        auto tilt = octave * tiltPerOctave;
        auto both = getMeanPower(left.get(), right.get());

        write(targets, band, getTarget(both, tilt));
        write(targets, numBands + band, getTarget(left.get(), tilt));
        write(targets, numBands * 2u + band, getTarget(right.get(), tilt));
    }

    Float getTarget(const Float& magnitude, const Float& tilt) const
    {
        auto decibels = 20.f * log10(max(magnitude, smallestMagnitude)) + tilt;
        auto level = clamp((decibels - minDecibels) * levelsPerDecibel, 0.f, 1.f);
        return select(magnitude > smallestMagnitude, level, 0.f);
    }

    Input shortLeft;
    Input shortRight;
    Input longLeft;
    Input longRight;
    Output targets;
    Uniform<UInt> numBands;
    Uniform<Float> firstEdge;
    Uniform<Float> longBinsPerShortBin;
    Uniform<Float> shortLastBin;
    Uniform<Float> longLastBin;
    Uniform<Float> firstOctave;
    Uniform<Float> octavesPerBand;
    Uniform<Float> crossoverOctave;
    Uniform<Float> crossfadeOctaves;
    Uniform<Float> tiltPerOctave;
    Uniform<Float> minDecibels;
    Uniform<Float> levelsPerDecibel;

    EACP_SHADER(shortLeft,
                shortRight,
                longLeft,
                longRight,
                targets,
                numBands,
                firstEdge,
                longBinsPerShortBin,
                shortLastBin,
                longLastBin,
                firstOctave,
                octavesPerBand,
                crossoverOctave,
                crossfadeOctaves,
                tiltPerOctave,
                minDecibels,
                levelsPerDecibel)
};

// Dispatched over the bands.
struct GPUSpectrumLevelsKernel final : GPUSpectrumKernel
{
    static constexpr auto smallestLevel = 1.0e-5f;

    GPUSpectrumLevelsKernel() { compile(); }

    void define() override
    {
        auto band = threadId();
        auto rightBand = numBands + band;

        auto level = var(getSmoothed(targets[band], levels[band]));
        auto left = var(getSmoothed(targets[numBands + band], stereoLevels[band]));
        auto right =
            var(getSmoothed(targets[numBands * 2u + band], stereoLevels[rightBand]));

        auto age = var(min(peakAges[band], holdSeconds) + deltaSeconds);
        auto fallSeconds = clamp(age.get() - holdSeconds, 0.f, deltaSeconds);
        auto previousPeak = var(peaks[band]);
        auto fallenPeak = previousPeak.get() - fallSeconds * peakFallPerSecond;
        auto isNewPeak = level.get() >= previousPeak.get();

        write(peakAges, band, select(isNewPeak, 0.f, age.get()));
        write(peaks, band, max(level.get(), fallenPeak));
        write(levels, band, level.get());
        write(stereoLevels, band, left.get());
        write(stereoLevels, rightBand, right.get());
    }

    Float getSmoothed(const Float& target, const Float& previous) const
    {
        auto kept = select(target > previous, attackKept, releaseKept);
        auto level = mix(target, previous, kept);
        return select(max(target, level) < smallestLevel, 0.f, level);
    }

    Input targets;
    Output levels;
    Output stereoLevels;
    Output peaks;
    Output peakAges;
    Uniform<UInt> numBands;
    Uniform<Float> attackKept;
    Uniform<Float> releaseKept;
    Uniform<Float> deltaSeconds;
    Uniform<Float> holdSeconds;
    Uniform<Float> peakFallPerSecond;

    EACP_SHADER(targets,
                levels,
                stereoLevels,
                peaks,
                peakAges,
                numBands,
                attackKept,
                releaseKept,
                deltaSeconds,
                holdSeconds,
                peakFallPerSecond)
};

// Dispatched over the bands times the rows to fill, from firstRow on.
struct GPUSpectrumHistoryKernel final : GPUSpectrumKernel
{
    GPUSpectrumHistoryKernel() { compile(); }

    void define() override
    {
        auto thread = threadId();
        auto band = thread % numBands;
        auto row = (firstRow + thread / numBands) % numRows;

        write(history, row * numBands + band, levels[band]);
    }

    Input levels;
    Output history;
    Uniform<UInt> numBands;
    Uniform<UInt> numRows;
    Uniform<UInt> firstRow;

    EACP_SHADER(levels, history, numBands, numRows, firstRow)
};

// The mean level of the bass, mid and treble bands and of all bands. Dispatched over
// those four.
struct GPUSpectrumEnergiesKernel final : GPUSpectrumKernel
{
    static constexpr auto numEnergies = 4;

    GPUSpectrumEnergiesKernel() { compile(); }

    void define() override
    {
        auto energy = threadId();
        auto first = var(0u);
        auto end = var(numBands + 0u);

        ifThen(energy == 0u, [&] { end = midStart + 0u; });
        ifThen(energy == 1u,
               [&]
               {
                   first = midStart + 0u;
                   end = trebleStart + 0u;
               });
        ifThen(energy == 2u, [&] { first = trebleStart + 0u; });

        auto sum = var(0.f);
        auto band = var(first.get());

        auto addBand = [&]
        {
            sum += levels[band.get()];
            band += 1u;
        };

        loop(band.get() < end.get(), addBand);

        auto count = max(toFloat(end.get() - first.get()), 1.f);
        write(energies, energy, sum.get() / count);
    }

    Input levels;
    Output energies;
    Uniform<UInt> numBands;
    Uniform<UInt> midStart;
    Uniform<UInt> trebleStart;

    EACP_SHADER(levels, energies, numBands, midStart, trebleStart)
};

// Each low band's magnitude, and how far it has risen above its recent past.
// Dispatched over numFluxBands.
struct GPUSpectrumFluxKernel final : GPUSpectrumPeakKernel
{
    static constexpr auto numFluxBands = 16;
    static constexpr auto smallestPast = 1.0e-9f;

    GPUSpectrumFluxKernel() { compile(); }

    void define() override
    {
        auto band = threadId();
        auto index = toFloat(band);
        auto lower = var(firstEdge * exp(index * logEdgeRatio));
        auto upper = var(firstEdge * exp((index + 1.f) * logEdgeRatio));

        auto left =
            getPeakBetween(leftMagnitudes, lower.get(), upper.get(), lastBin);
        auto right =
            getPeakBetween(rightMagnitudes, lower.get(), upper.get(), lastBin);
        auto magnitude = var(getMeanPower(left, right));
        auto previous = var(past[band]);
        auto next = mix(magnitude.get(), previous.get(), pastKept);

        write(fluxes, band * 2u, magnitude.get());
        write(fluxes, band * 2u + 1u, max(magnitude.get() - previous.get(), 0.f));
        write(past, band, select(next < smallestPast, 0.f, next));
    }

    Input leftMagnitudes;
    Input rightMagnitudes;
    Output past;
    Output fluxes;
    Uniform<Float> firstEdge;
    Uniform<Float> logEdgeRatio;
    Uniform<Float> lastBin;
    Uniform<Float> pastKept;

    EACP_SHADER(leftMagnitudes,
                rightMagnitudes,
                past,
                fluxes,
                firstEdge,
                logEdgeRatio,
                lastBin,
                pastKept)
};

// Dispatched over a single thread. onsets holds GPUSpectrumAnalyzer::OnsetValue, and
// after those the typical rise that an onset has to stand out from.
struct GPUSpectrumOnsetKernel final : GPUSpectrumKernel
{
    static constexpr auto numValues = 5;
    static constexpr auto quietestMagnitude = 2.0e-4f;
    static constexpr auto smallestRise = 0.25f;
    static constexpr auto risesAboveTypical = 1.5f;
    static constexpr auto shortestOnsetGap = 0.2f;
    static constexpr auto shortestBeat = 0.25f;
    static constexpr auto longestBeat = 1.5f;
    static constexpr auto beatTolerance = 0.2f;
    static constexpr auto beatCorrection = 0.25f;
    static constexpr auto missedBeatsSeconds = 4.f;
    static constexpr auto smallestPulse = 1.0e-4f;

    GPUSpectrumOnsetKernel() { compile(); }

    void define() override
    {
        auto total = var(0.f);
        auto totalFlux = var(0.f);
        auto band = var(0u);

        auto addBand = [&]
        {
            total += fluxes[band.get() * 2u];
            totalFlux += fluxes[band.get() * 2u + 1u];
            band += 1u;
        };

        loop(band.get() < static_cast<unsigned>(GPUSpectrumFluxKernel::numFluxBands),
             addBand);

        auto quietest = quietestMagnitude * GPUSpectrumFluxKernel::numFluxBands;
        auto rise = var(select(total.get() > quietest,
                               totalFlux.get() / max(total.get(), quietest),
                               0.f));

        auto pulse = var(onsets[0u] * pulseKept);
        auto phase = var(onsets[1u]);
        auto age = var(min(onsets[2u] + deltaSeconds, maxAge));
        auto beat = var(onsets[3u]);
        auto typicalRise = var(onsets[4u]);

        auto advanceBeat = [&]
        { phase = fract(phase.get() + deltaSeconds / beat.get()); };

        auto forgetBeat = [&]
        {
            beat = 0.f;
            phase = 0.f;
        };

        auto measureBeat = [&]
        {
            auto isSteady = abs(age.get() - beat.get()) < beat.get() * beatTolerance;
            beat = select(
                isSteady, mix(beat.get(), age.get(), beatCorrection), age.get());
        };

        auto startOnset = [&]
        {
            ifThen(age.get() >= shortestBeat,
                   [&] { ifThen(age.get() <= longestBeat, measureBeat); });
            pulse = 1.f;
            phase = 0.f;
            age = 0.f;
        };

        ifThen(beat.get() > 0.f, advanceBeat);
        ifThen(age.get() > missedBeatsSeconds, forgetBeat);

        auto threshold =
            var(max(typicalRise.get() * risesAboveTypical, smallestRise));

        ifThen(age.get() >= shortestOnsetGap,
               [&] { ifThen(rise.get() > threshold.get(), startOnset); });

        auto first = threadId();
        auto audiblePulse = select(pulse.get() < smallestPulse, 0.f, pulse.get());

        write(onsets, first, audiblePulse);
        write(onsets, first + 1u, phase.get());
        write(onsets, first + 2u, age.get());
        write(onsets, first + 3u, beat.get());
        write(onsets, first + 4u, mix(rise.get(), typicalRise.get(), typicalKept));
    }

    Input fluxes;
    Output onsets;
    Uniform<Float> deltaSeconds;
    Uniform<Float> pulseKept;
    Uniform<Float> typicalKept;
    Uniform<Float> maxAge;

    EACP_SHADER(fluxes, onsets, deltaSeconds, pulseKept, typicalKept, maxAge)
};

} // namespace ShaderVST::Detail

#pragma once

#include "Analyzer.h"

#include <span>

namespace ShaderVST
{

// From 0 to 1. The position runs over the levels' whole range, from 0 (lowest) to 1
// (highest), and is interpolated between two bands. 0 without any levels.
float getBandLevel(std::span<const float> levels, float position) noexcept;

// The analyzer's levels on the CPU, from filters instead of an FFT: fewer bands that
// overlap a little, and bass that hits without the FFT's lag. One thread at a time.
class BandFollower
{
public:
    static constexpr int defaultNumBands = 32;

    explicit BandFollower(int numBandsToUse = defaultNumBands);

    // Follows both channels' mean power, over the options' frequency range, decibels,
    // tilt, attack and release. Of channels that differ in length, the longer one's
    // end is dropped. Allocates nothing.
    void addSamples(MakeASound::ConstChannel left,
                    MakeASound::ConstChannel right,
                    double sampleRate,
                    const AnalyzerOptions& options) noexcept;

    // Spaced evenly in log frequency, each from 0 to 1. Valid as long as this is.
    std::span<const float> getLevels() const noexcept;

private:
    static constexpr int numStages = 2;
    static constexpr int numChannels = 2;

    struct Memory
    {
        float first = 0.f;
        float second = 0.f;
    };

    struct Band
    {
        float process(Memory& memory, float input) const noexcept;
        void follow(float left, float right) noexcept;

        float damping = 1.f;
        float a1 = 0.f;
        float a2 = 0.f;
        float a3 = 0.f;
        float powerSmoothing = 0.f;
        float tiltDecibels = 0.f;

        Memory memories[numChannels][numStages];
        float power = 0.f;
    };

    void tune(double sampleRate, const AnalyzerOptions& options) noexcept;
    void updateLevels(double seconds, const AnalyzerOptions& options) noexcept;

    MakeASound::Vector<Band> bands;
    MakeASound::Vector<float> levels;

    double tunedSampleRate = 0.0;
    double tunedMinFrequency = 0.0;
    double tunedMaxFrequency = 0.0;
};

} // namespace ShaderVST

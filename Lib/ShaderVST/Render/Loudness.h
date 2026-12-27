#pragma once

#include <MakeASound/MakeASoundCore.h>

namespace ShaderVST
{

// From 0 to 1, on the CPU: for what a shader cannot do, such as moving a model or
// setting a light. Below 250 Hz, up to 4 kHz, above it, and everything. Left and
// right are each channel's everything, on the same scale, and equal for mono.
struct Loudness
{
    float low = 0.f;
    float mid = 0.f;
    float high = 0.f;
    float all = 0.f;
    float left = 0.f;
    float right = 0.f;
};

// Follows the loudness of a live signal with a fast attack and a slower release.
// One thread at a time.
class LoudnessFollower
{
public:
    void addSamples(MakeASound::ConstChannel monoSamples,
                    double sampleRate) noexcept;

    // Follows both channels' mean power, so sounds in opposite phase still count. Of
    // channels that differ in length, the longer one's end is dropped.
    void addSamples(MakeASound::ConstChannel leftSamples,
                    MakeASound::ConstChannel rightSamples,
                    double sampleRate) noexcept;

    Loudness getLoudness() const noexcept;

private:
    struct Bands
    {
        float low = 0.f;
        float mid = 0.f;
        float high = 0.f;
        float all = 0.f;
    };

    struct Crossover
    {
        Bands split(float sample, float lowPass, float highPass) noexcept;

        float belowLow = 0.f;
        float belowHigh = 0.f;
    };

    struct Envelope
    {
        void follow(float left, float right, float attack, float release) noexcept;

        float value = 0.f;
    };

    Crossover left;
    Crossover right;
    Envelope low;
    Envelope mid;
    Envelope high;
    Envelope all;
    Envelope leftAll;
    Envelope rightAll;
};

} // namespace ShaderVST

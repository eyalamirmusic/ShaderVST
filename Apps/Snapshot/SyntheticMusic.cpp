#include "SyntheticMusic.h"

#include <array>
#include <cmath>
#include <numbers>
#include <utility>

namespace ShaderVST
{
namespace
{
constexpr auto beatSeconds = 0.5;
constexpr auto fullTurn = 2.0 * std::numbers::pi;

double getNoteFrequency(int note)
{
    return 440.0 * std::exp2((note - 69) / 12.0);
}

double getHarmonicTone(double phase, int numHarmonics, double brightness)
{
    auto sum = 0.0;
    auto amplitude = 1.0;

    for (auto harmonic = 1; harmonic <= numHarmonics; ++harmonic)
    {
        sum += amplitude * std::sin(fullTurn * phase * harmonic) / harmonic;
        amplitude *= brightness;
    }

    return sum;
}

using ChordNotes = std::array<int, 4>;

const ChordNotes& getChordAt(double time)
{
    static constexpr auto chords = std::array {ChordNotes {57, 60, 64, 71},
                                               ChordNotes {53, 57, 60, 67},
                                               ChordNotes {60, 64, 67, 74},
                                               ChordNotes {55, 59, 62, 69}};
    auto index = static_cast<std::size_t>(time / (2.0 * beatSeconds));
    return chords[index % chords.size()];
}
} // namespace

SyntheticMusic::SyntheticMusic(double sampleRateToUse)
    : sampleRate(sampleRateToUse)
{
}

double SyntheticMusic::getSampleRate() const noexcept
{
    return sampleRate;
}

void SyntheticMusic::render(MakeASound::Channel left, MakeASound::Channel right)
{
    for (auto i = 0; i < left.size(); ++i)
    {
        auto sample = getNextSample();
        left[i] = static_cast<float>(sample.left);
        right[i] = static_cast<float>(sample.right);
    }
}

// Low notes to the left and high ones to the right, each a pair that leans apart.
SyntheticMusic::StereoSample SyntheticMusic::getChord() const
{
    constexpr auto positions = std::array {-0.75, -0.3, 0.3, 0.75};
    constexpr auto detune = 0.004;
    constexpr auto spread = 0.2;

    auto& notes = getChordAt(time);
    auto sum = StereoSample {};

    for (auto index = std::size_t {0}; index < notes.size(); ++index)
    {
        for (auto side: {-1.0, 1.0})
        {
            auto frequency =
                getNoteFrequency(notes[index] + 12) * (1.0 + side * detune);
            auto tone = getHarmonicTone(frequency * time, 10, 0.92);
            auto angle =
                (positions[index] + side * spread + 1.0) * std::numbers::pi / 4.0;

            sum.left += tone * std::cos(angle);
            sum.right += tone * std::sin(angle);
        }
    }

    return sum;
}

double SyntheticMusic::getHiss(double& previousNoise)
{
    auto white = noise() / 1073741824.0 - 1.0;
    return white - std::exchange(previousNoise, white);
}

SyntheticMusic::StereoSample SyntheticMusic::getNextSample()
{
    constexpr auto bassSteps = std::array {0, 0, 12, 7, 0, 10, 12, 3};

    auto sinceBeat = std::fmod(time, beatSeconds);
    auto eighth = static_cast<std::size_t>(time / (beatSeconds * 0.5));
    auto sinceEighth = std::fmod(time, beatSeconds * 0.5);
    auto& chord = getChordAt(time);

    kickPhase =
        sinceBeat < 1.0 / sampleRate
            ? 0.0
            : kickPhase + (48.0 + 130.0 * std::exp(sinceBeat * -38.0)) / sampleRate;
    auto kick = std::sin(fullTurn * kickPhase) * std::exp(sinceBeat * -9.0);

    auto bassNote = chord[0] - 24 + bassSteps[eighth % bassSteps.size()];
    bassPhase += getNoteFrequency(bassNote) / sampleRate;
    auto bass = getHarmonicTone(bassPhase, 12, 0.86) * std::exp(sinceEighth * -5.0);

    auto pad = getChord();

    auto isOpenHat = eighth % 2 == 1;
    auto hat = std::exp(sinceEighth * (isOpenHat ? -16.0 : -55.0));
    auto leftHat = getHiss(previousLeftNoise) * hat * (isOpenHat ? 0.6 : 1.0);
    auto rightHat = getHiss(previousRightNoise) * hat * (isOpenHat ? 1.0 : 0.6);

    time += 1.0 / sampleRate;

    auto centre = 0.42 * kick + 0.17 * bass;
    auto padGain = 0.04 * (1.0 - 0.6 * std::exp(sinceBeat * -7.0));
    constexpr auto hatGain = 0.09;

    return {.left = centre + padGain * pad.left + hatGain * leftHat,
            .right = centre + padGain * pad.right + hatGain * rightHat};
}

} // namespace ShaderVST

#pragma once

#include "MusicSource.h"

#include <random>

namespace ShaderVST
{

// At 120 BPM, the same every time: a kick and a moving bass line in the centre, chords
// spread across, and wide noise hats that swap sides.
class SyntheticMusic final : public MusicSource
{
public:
    explicit SyntheticMusic(double sampleRateToUse);

    double getSampleRate() const noexcept override;
    void render(MakeASound::Channel left, MakeASound::Channel right) override;

private:
    struct StereoSample
    {
        double left = 0.0;
        double right = 0.0;
    };

    StereoSample getNextSample();
    StereoSample getChord() const;
    double getHiss(double& previousNoise);

    double sampleRate;
    double time = 0.0;
    double bassPhase = 0.0;
    double kickPhase = 0.0;
    std::minstd_rand noise {1234u};
    double previousLeftNoise = 0.0;
    double previousRightNoise = 0.0;
};

} // namespace ShaderVST

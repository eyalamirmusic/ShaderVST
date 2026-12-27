#pragma once

#include "AudioTap.h"

namespace ShaderVST
{

class Renderer;

// One editor's reading of an AudioTap into its renderer. Message thread.
class AnalysisFeed
{
public:
    explicit AnalysisFeed(AudioTap& tapToUse);

    // Skips the audio that came while nothing was drawn.
    void restart() noexcept;

    // Adds the audio that came since the last call, or silence once the host has
    // stopped processing.
    void feed(Renderer& renderer, double elapsedSeconds) noexcept;

private:
    int addNewAudio(Renderer& renderer) noexcept;
    void addSilence(Renderer& renderer, double seconds) noexcept;

    AudioTap& tap;
    std::int64_t position = 0;
    double secondsWithoutAudio = 0.0;
    MakeASound::Buffer scratch;
};

} // namespace ShaderVST

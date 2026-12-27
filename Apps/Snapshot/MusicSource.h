#pragma once

#include <MakeASound/MakeASoundCore.h>

namespace ShaderVST
{

// Stereo music that never ends.
class MusicSource
{
public:
    virtual ~MusicSource() = default;

    virtual double getSampleRate() const noexcept = 0;

    // Fills both channels, of the same length, with what comes next.
    virtual void render(MakeASound::Channel left, MakeASound::Channel right) = 0;
};

} // namespace ShaderVST

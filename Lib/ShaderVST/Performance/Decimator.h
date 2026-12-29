#pragma once

#include <eacp/Core/Utils/Common.h>

namespace ShaderVST
{

// Divides the sample rate of a stream by a whole number. Keeps what is below 0.45 of the
// new rate, and removes what its half and more would fold back. The result is some 64 of
// its own frames late.
class Decimator
{
public:
    Decimator(int factorToUse, int numChannels);

    // Takes blocks of any size and carries on where the last one ended. Writes at most
    // numFrames / factor frames, rounded up, and returns how many. Neither allocates nor
    // locks.
    int process(const float* const* input,
                int numFrames,
                float* const* output) noexcept;

private:
    int factor;
    eacp::Vector<float> taps;

    // Per channel, the last taps.size() samples as a ring that is written twice, so that
    // they always lie in one piece somewhere.
    eacp::Vector<eacp::Vector<float>> histories;

    int writePosition = 0;
    int numUntilOutput;
};

} // namespace ShaderVST

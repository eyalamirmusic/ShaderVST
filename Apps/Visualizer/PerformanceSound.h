#pragma once

#include <ShaderVST/Performance/Decimator.h>
#include <ShaderVST/Performance/PerformanceReader.h>

#include <vector>

namespace ShaderVST
{

// A performance's audio at 44.1 or 48 kHz, in time with the original. One thread at a
// time.
class PerformanceSound
{
public:
    // The reader must outlive this. Throws std::runtime_error, with a message for the
    // user, for a sample rate that is not 1, 2 or 4 times one of these.
    explicit PerformanceSound(PerformanceReader& readerToUse);

    const RecordedAudioFormat& getFormat() const noexcept { return format; }

    // One buffer per channel, valid until the next call. Carries on where the last call
    // ended, and is silent after the end. Throws std::runtime_error if the audio is
    // damaged.
    const std::vector<std::vector<float>>& read(int numFrames);

private:
    void readSource(int numFrames);

    PerformanceReader& reader;
    int decimation;
    RecordedAudioFormat format;
    Decimator decimator;
    std::int64_t position = 0;
    std::vector<std::vector<float>> source;
    std::vector<std::vector<float>> decimated;
};

} // namespace ShaderVST

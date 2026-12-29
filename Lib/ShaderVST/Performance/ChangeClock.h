#pragma once

#include <cstdint>

namespace ShaderVST
{

// Turns the time at which a control changed into its place in the recorded sound, which
// runs behind the clock by however late its blocks arrive.
class ChangeClock
{
public:
    explicit ChangeClock(double sampleRateToUse);

    // The sound has this many frames, and the next one belongs to this time.
    void setPoint(double seconds, std::int64_t frame) noexcept;

    // By the last point: never past the end of the sound, nor before an earlier change.
    std::int64_t getFrame(double seconds, std::int64_t numFrames) noexcept;

private:
    double sampleRate;
    double pointSeconds = 0.0;
    std::int64_t pointFrame = 0;
    std::int64_t lastFrame = 0;
};

} // namespace ShaderVST

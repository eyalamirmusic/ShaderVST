#include "SoundTimeline.h"

#include <algorithm>
#include <cmath>

namespace ShaderVST
{

SoundTimeline::SoundTimeline(double sampleRateToUse)
    : sampleRate(sampleRateToUse)
{
}

std::int64_t SoundTimeline::getMissingFrames(double seconds) const noexcept
{
    auto missing = getMissingFramesAtEnd(seconds);
    auto isLate = static_cast<double>(missing) > toleranceSeconds * sampleRate;
    return isInGap || isLate ? missing : 0;
}

std::int64_t SoundTimeline::getMissingFramesAtEnd(double seconds) const noexcept
{
    auto due = static_cast<std::int64_t>(std::llround(seconds * sampleRate));
    return std::max<std::int64_t>(due - position, 0);
}

void SoundTimeline::addSilence(std::int64_t numFrames) noexcept
{
    position += numFrames;
    isInGap = true;
}

void SoundTimeline::addSound(std::int64_t numFrames) noexcept
{
    position += numFrames;
    isInGap = false;
}

} // namespace ShaderVST

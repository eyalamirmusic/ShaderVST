#include "ChangeClock.h"

#include <algorithm>
#include <cmath>

namespace ShaderVST
{

ChangeClock::ChangeClock(double sampleRateToUse)
    : sampleRate(sampleRateToUse)
{
}

void ChangeClock::setPoint(double seconds, std::int64_t frame) noexcept
{
    pointSeconds = seconds;
    pointFrame = frame;
}

std::int64_t ChangeClock::getFrame(double seconds, std::int64_t numFrames) noexcept
{
    auto sincePoint = std::llround((seconds - pointSeconds) * sampleRate);
    auto frame = std::min<std::int64_t>(pointFrame + sincePoint, numFrames);
    lastFrame = std::max(frame, lastFrame);
    return lastFrame;
}

} // namespace ShaderVST

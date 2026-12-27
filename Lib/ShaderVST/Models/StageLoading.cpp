#include "StageLoading.h"

#include <utility>

namespace ShaderVST
{
namespace
{
// Leaves the frames of a 60 Hz view most of their time.
constexpr auto betweenSteps = eacp::Time::MS {10};
} // namespace

void StageLoading::start(std::function<bool()> stepToUse)
{
    step = std::move(stepToUse);
    running = true;

    if (!timer)
        timer.emplace([this] { tick(); }, betweenSteps);
}

bool StageLoading::isRunning() const
{
    return running;
}

void StageLoading::releaseTimer()
{
    if (!running)
        timer.reset();
}

void StageLoading::tick()
{
    if (running)
        running = step();
}

} // namespace ShaderVST

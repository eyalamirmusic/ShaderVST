#pragma once

#include <eacp/Core/Threads/Timer.h>

#include <functional>
#include <optional>

namespace ShaderVST
{

// Loads something on the message thread a step at a time, between frames, so none
// waits for all of it. Ticks need a running event loop. Message thread only.
class StageLoading
{
public:
    // Calls step until it returns false. Whatever it uses must outlive this.
    void start(std::function<bool()> stepToUse);

    bool isRunning() const;

    // Call now and then, not from the step: a timer may not end itself.
    void releaseTimer();

private:
    void tick();

    std::function<bool()> step;
    std::optional<eacp::Threads::Timer> timer;
    bool running = false;
};

} // namespace ShaderVST

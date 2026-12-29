#pragma once

#include <atomic>
#include <thread>

namespace ShaderVST
{

// Lends an object to the audio thread, and takes it back before it is destroyed.
template <typename Target>
class AudioThreadLink
{
public:
    // The target must be complete, its buffers included. None may be used twice.
    void attach(Target& newTarget) noexcept { target = &newTarget; }

    // Returns once every other thread has left the target, which they enter only for
    // one block.
    void detach() noexcept
    {
        target = nullptr;

        while (numInside > 0)
            std::this_thread::yield();
    }

    // Any thread. Neither allocates nor locks. Does nothing while nothing is attached.
    template <typename Function>
    void enter(Function&& function) noexcept
    {
        ++numInside;

        if (auto* entered = target.load())
            function(*entered);

        --numInside;
    }

private:
    // Sequentially consistent, or each side could miss what the other has just written.
    std::atomic<Target*> target {nullptr};
    std::atomic<int> numInside {0};
};

} // namespace ShaderVST

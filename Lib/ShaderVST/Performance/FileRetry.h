#pragma once

#include <chrono>
#include <thread>

namespace ShaderVST
{

// Tries to rename or delete a file until the action returns true, for up to 0.2 seconds.
// On Windows either fails while anybody has the file open, as another instance's list or
// a virus scanner does for a moment.
bool retryWhileInUse(const auto& action)
{
    constexpr auto numTries = 10;
    constexpr auto pause = std::chrono::milliseconds {20};

    for (auto attempt = 1; !action(); ++attempt)
    {
        if (attempt == numTries)
            return false;

        std::this_thread::sleep_for(pause);
    }

    return true;
}

} // namespace ShaderVST

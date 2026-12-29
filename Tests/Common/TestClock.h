#pragma once

#include <eacp/Core/Utils/Instant.h>

#include <atomic>
#include <cmath>
#include <cstdint>

namespace ShaderVST
{

// Goes on only when it is told to, so that no busy machine changes what is recorded.
struct TestClock
{
    static eacp::Time::Instant now() { return {time}; }

    static void advance(double seconds) { time += std::llround(seconds * 1e9); }

private:
    static inline std::atomic<std::int64_t> time {1'000'000'000'000};
};

} // namespace ShaderVST

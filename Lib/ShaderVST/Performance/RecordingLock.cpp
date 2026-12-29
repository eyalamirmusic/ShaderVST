#include "RecordingLock.h"

#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Utils/Hash.h>

#include <exception>
#include <string>

namespace ShaderVST
{
namespace
{
// Every lock leaves an empty file behind, so there is a fixed number of them.
constexpr auto numLocks = 1024;

// Others hold one for a moment, to see whether it is free.
constexpr auto longestWait = eacp::Time::MS {60};

std::string getLockName(const eacp::FilePath& performance)
{
    auto folder = eacp::Files::canonical(performance.parentDirectory());
    auto hash = eacp::Hashing::fnv1a64((folder / performance.fileName()).str());
    return "ShaderVST recording " + std::to_string(hash % numLocks);
}
} // namespace

RecordingLock::RecordingLock(const eacp::FilePath& performance)
    : lock(getLockName(performance))
    , held(lock, longestWait)
{
}

bool isBeingRecorded(const eacp::FilePath& performance)
{
    try
    {
        return !RecordingLock {performance}.isHeld();
    }
    catch (const std::exception&)
    {
        return true;
    }
}

} // namespace ShaderVST

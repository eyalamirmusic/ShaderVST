#pragma once

#include <eacp/Core/Utils/FilePath.h>
#include <eacp/Network/IPC/Lock.h>

namespace ShaderVST
{

// Held for as long as a performance is being recorded, which tells every process of this
// user that its file is no remains of a crash: the system releases it with the process.
class RecordingLock
{
public:
    // The folder must exist. Throws std::runtime_error.
    explicit RecordingLock(const eacp::FilePath& performance);

    // False if another has it. Two files may, rarely, have to share one lock.
    bool isHeld() const { return held.isLocked(); }

private:
    eacp::IPC::Lock lock;
    eacp::IPC::ScopedLock held;
};

// By any process. Also true when that cannot be found out.
bool isBeingRecorded(const eacp::FilePath& performance);

} // namespace ShaderVST

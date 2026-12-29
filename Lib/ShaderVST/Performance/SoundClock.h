#pragma once

#include <eacp/Core/Utils/Instant.h>

namespace ShaderVST
{

// Tells when sound arrives, on any thread, so it may neither allocate nor lock. Tests
// have one that they set.
using SoundClock = eacp::Time::Instant (*)();

} // namespace ShaderVST

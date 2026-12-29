#pragma once

#include <eacp/Core/Utils/FilePath.h>

#include <cstdint>

namespace ShaderVST
{

// In each packet of AAC.
inline constexpr auto soundPacketSize = 1024;

// How many packets an MP4 file's first sound track holds, or 0 if it has none. Unlike the
// track's length, this shows a gap: an encoder may make the packet before it longer.
std::int64_t countSoundPackets(const eacp::FilePath& movie);

} // namespace ShaderVST

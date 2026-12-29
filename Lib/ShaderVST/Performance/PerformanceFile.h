#pragma once

#include "AudioFormat.h"
#include "ControlSource.h"

#include <array>
#include <bit>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// The layout of a performance's file, shared by its writer and its reader:
//
//   "SVSTPERF", then the version as a uint32
//   pieces, each a PieceHeader of 32 bytes and its payload:
//     Start    first, once: the format, when it was made, and every control
//     Audio    `count` frames from `frame` on, which follow the piece before. The first
//              frame is negative by the length of the pre-roll. Interleaved floats, or
//              nothing where all are zero.
//     Changes  `count` changes of controls, in the order of their frames
//     End      last, once the recording was finished: its length as `frame`
//
// Everything is little-endian. Both headers and payloads have a CRC-32. A reader skips
// pieces of a type it does not know, so only what older readers would get wrong needs a
// new version.
namespace ShaderVST::PerformanceFile
{

static_assert(std::endian::native == std::endian::little);

using Bytes = std::vector<std::uint8_t>;

inline constexpr auto signature = std::string_view {"SVSTPERF"};
inline constexpr auto version = std::uint32_t {1};
inline constexpr auto prologueSize = 12;

inline constexpr auto headerSize = 32;
inline constexpr auto framesPerPiece = 16384;
inline constexpr auto mostFramesPerPiece = 65536;
inline constexpr auto largestPayload = 1 << 20;

enum class PieceType : std::uint32_t
{
    Start = 0x54525453, // "STRT"
    Audio = 0x49445541, // "AUDI"
    Changes = 0x474e4843, // "CHNG"
    End = 0x444e4544 // "DEND"
};

struct PieceHeader
{
    PieceType type = PieceType::End;
    std::uint32_t payloadSize = 0;
    std::int64_t frame = 0;
    std::uint32_t count = 0;
    std::uint32_t payloadCrc = 0;
};

struct Start
{
    RecordedAudioFormat format {};

    // Seconds since 1970.
    std::int64_t creationTime = 0;
    std::vector<RecordedControl> controls {};
};

struct Change
{
    std::int64_t frame = 0;
    std::uint32_t control = 0;
    float value = 0.f;
    std::string text {};
};

std::uint32_t getCrc(std::span<const std::uint8_t> bytes) noexcept;

Bytes makePrologue();

// Sets the payload's size and CRC in the header.
Bytes makePiece(PieceHeader header, std::span<const std::uint8_t> payload);

// Empty if damaged.
std::optional<PieceHeader> parseHeader(std::span<const std::uint8_t> bytes) noexcept;

Bytes makeStart(const Start& start);
std::optional<Start> parseStart(std::span<const std::uint8_t> payload);

void appendChange(Bytes& payload, const Change& change);

// Takes the first change off the payload. Empty if damaged.
std::optional<Change> takeChange(std::span<const std::uint8_t>& payload);

} // namespace ShaderVST::PerformanceFile

#include "PerformanceFile.h"

#include <algorithm>
#include <cmath>

namespace ShaderVST::PerformanceFile
{
namespace
{
constexpr auto longestText = std::size_t {0xffff};

constexpr std::array<std::uint32_t, 256> makeCrcTable()
{
    auto table = std::array<std::uint32_t, 256> {};

    for (auto n = std::uint32_t {0}; n < 256; ++n)
    {
        auto value = n;

        for (auto bit = 0; bit < 8; ++bit)
            value = (value >> 1) ^ ((value & 1) != 0 ? 0xedb88320u : 0u);

        table[n] = value;
    }

    return table;
}

template <typename Value>
void append(Bytes& bytes, Value value)
{
    auto raw = std::bit_cast<std::array<std::uint8_t, sizeof(Value)>>(value);
    bytes.insert(bytes.end(), raw.begin(), raw.end());
}

void appendText(Bytes& bytes, std::string_view text)
{
    text = text.substr(0, longestText);
    append(bytes, static_cast<std::uint16_t>(text.size()));
    bytes.insert(bytes.end(), text.begin(), text.end());
}

// False once there are not enough bytes left.
template <typename Value>
bool take(std::span<const std::uint8_t>& bytes, Value& value) noexcept
{
    if (bytes.size() < sizeof(Value))
        return false;

    std::memcpy(&value, bytes.data(), sizeof(Value));
    bytes = bytes.subspan(sizeof(Value));
    return true;
}

bool takeText(std::span<const std::uint8_t>& bytes, std::string& text)
{
    auto size = std::uint16_t {};

    if (!take(bytes, size) || bytes.size() < size)
        return false;

    text.assign(bytes.begin(), bytes.begin() + size);
    bytes = bytes.subspan(size);
    return true;
}

bool isUsable(const RecordedAudioFormat& format)
{
    return std::isfinite(format.sampleRate) && format.sampleRate >= 1000.0
           && format.sampleRate <= 1000000.0 && format.numChannels >= 1
           && format.numChannels <= 2;
}
} // namespace

std::uint32_t getCrc(std::span<const std::uint8_t> bytes) noexcept
{
    static constexpr auto table = makeCrcTable();
    auto crc = 0xffffffffu;

    for (auto byte: bytes)
        crc = (crc >> 8) ^ table[(crc ^ byte) & 0xff];

    return ~crc;
}

Bytes makePrologue()
{
    auto bytes = Bytes {signature.begin(), signature.end()};
    append(bytes, version);
    return bytes;
}

Bytes makePiece(PieceHeader header, std::span<const std::uint8_t> payload)
{
    auto bytes = Bytes {};
    bytes.reserve(headerSize + payload.size());
    append(bytes, static_cast<std::uint32_t>(header.type));
    append(bytes, static_cast<std::uint32_t>(payload.size()));
    append(bytes, header.frame);
    append(bytes, header.count);
    append(bytes, std::uint32_t {0});
    append(bytes, getCrc(payload));
    append(bytes, getCrc(bytes));
    bytes.insert(bytes.end(), payload.begin(), payload.end());
    return bytes;
}

std::optional<PieceHeader> parseHeader(std::span<const std::uint8_t> bytes) noexcept
{
    if (bytes.size() < headerSize)
        return {};

    auto rest = bytes.first(headerSize);
    auto header = PieceHeader {};
    auto reserved = std::uint32_t {};
    auto headerCrc = std::uint32_t {};

    take(rest, header.type);
    take(rest, header.payloadSize);
    take(rest, header.frame);
    take(rest, header.count);
    take(rest, reserved);
    take(rest, header.payloadCrc);
    take(rest, headerCrc);

    if (headerCrc != getCrc(bytes.first(headerSize - sizeof(headerCrc))))
        return {};

    return header;
}

Bytes makeStart(const Start& start)
{
    auto bytes = Bytes {};
    append(bytes, start.format.sampleRate);
    append(bytes, static_cast<std::uint32_t>(start.format.numChannels));
    append(bytes, start.creationTime);
    append(bytes, static_cast<std::uint32_t>(start.controls.size()));

    for (auto& control: start.controls)
    {
        appendText(bytes, control.id);
        append(bytes, control.value);
        appendText(bytes, control.text);
    }

    return bytes;
}

std::optional<Start> parseStart(std::span<const std::uint8_t> payload)
{
    auto start = Start {};
    auto numChannels = std::uint32_t {};
    auto numControls = std::uint32_t {};

    if (!take(payload, start.format.sampleRate) || !take(payload, numChannels)
        || !take(payload, start.creationTime) || !take(payload, numControls))
        return {};

    start.format.numChannels = static_cast<int>(std::min(numChannels, 100u));

    if (!isUsable(start.format))
        return {};

    // Every control takes some of the payload, which limits a number that is wrong.
    for (auto n = std::uint32_t {0}; n < numControls; ++n)
    {
        auto control = RecordedControl {};

        if (!takeText(payload, control.id) || !take(payload, control.value)
            || !takeText(payload, control.text))
            return {};

        start.controls.push_back(std::move(control));
    }

    return start;
}

void appendChange(Bytes& payload, const Change& change)
{
    append(payload, change.frame);
    append(payload, change.control);
    append(payload, change.value);
    appendText(payload, change.text);
}

std::optional<Change> takeChange(std::span<const std::uint8_t>& payload)
{
    auto change = Change {};

    if (!take(payload, change.frame) || !take(payload, change.control)
        || !take(payload, change.value) || !takeText(payload, change.text))
        return {};

    return change;
}

} // namespace ShaderVST::PerformanceFile

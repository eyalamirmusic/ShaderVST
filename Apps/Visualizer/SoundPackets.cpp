#include "SoundPackets.h"

#include <eacp/Core/Utils/MemoryMappedFile.h>

#include <optional>
#include <string_view>

namespace ShaderVST
{
namespace
{
std::uint64_t readNumber(std::string_view bytes)
{
    auto number = std::uint64_t {0};

    for (auto byte: bytes)
        number = number << 8 | static_cast<unsigned char>(byte);

    return number;
}

struct Box
{
    std::string_view type;
    std::string_view content;
};

// Takes the first box off the bytes. None at their end, or if they are damaged.
std::optional<Box> takeBox(std::string_view& bytes)
{
    if (bytes.size() < 8)
        return {};

    auto headerSize = std::size_t {8};
    auto size = readNumber(bytes.substr(0, 4));

    if (size == 0)
        size = bytes.size();

    if (size == 1 && bytes.size() >= 16)
    {
        headerSize = 16;
        size = readNumber(bytes.substr(8, 8));
    }

    if (size < headerSize || size > bytes.size())
        return {};

    auto boxSize = static_cast<std::size_t>(size);
    auto content = bytes.substr(headerSize, boxSize - headerSize);
    auto box = Box {bytes.substr(4, 4), content};
    bytes.remove_prefix(boxSize);
    return box;
}

// Empty if there is none.
std::string_view findBox(std::string_view bytes, std::string_view type)
{
    while (auto box = takeBox(bytes))
        if (box->type == type)
            return box->content;

    return {};
}
} // namespace

std::int64_t countSoundPackets(const eacp::FilePath& movie)
{
    auto file = eacp::MemoryMappedFile {movie};

    if (!file.isValid())
        return 0;

    auto tracks = findBox(file.text(), "moov");

    while (auto track = takeBox(tracks))
    {
        if (track->type != "trak")
            continue;

        auto media = findBox(track->content, "mdia");
        auto handler = findBox(media, "hdlr");

        if (handler.size() < 12 || handler.substr(8, 4) != "soun")
            continue;

        auto table = findBox(findBox(media, "minf"), "stbl");
        auto sizes = findBox(table, "stsz");
        return sizes.size() < 12
                   ? 0
                   : static_cast<std::int64_t>(readNumber(sizes.substr(8, 4)));
    }

    return 0;
}

} // namespace ShaderVST

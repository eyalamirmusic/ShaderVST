#include "SoundEdit.h"

#include <eacp/Core/Utils/Files.h>

#include <string_view>
#include <vector>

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

std::vector<Box> readBoxes(std::string_view bytes)
{
    auto boxes = std::vector<Box> {};

    while (bytes.size() >= 16)
    {
        auto size = readNumber(bytes.substr(0, 4));
        auto headerSize = std::size_t {size == 1 ? 16u : 8u};

        if (size == 1)
            size = readNumber(bytes.substr(8, 8));

        if (size < headerSize || size > bytes.size())
            break;

        boxes.push_back(
            {bytes.substr(4, 4), bytes.substr(headerSize, size - headerSize)});
        bytes.remove_prefix(size);
    }

    return boxes;
}

std::string_view findBox(std::string_view bytes, std::string_view type)
{
    for (auto& box: readBoxes(bytes))
        if (box.type == type)
            return box.content;

    return {};
}

// The first edit that plays something: an empty one before it has no media time.
std::optional<SoundEdit> readEditList(std::string_view editList)
{
    if (editList.size() < 8)
        return {};

    auto isLong = editList[0] == 1;
    auto timeSize = std::size_t {isLong ? 8u : 4u};
    auto editSize = 2 * timeSize + 4;

    for (auto position = std::size_t {8}; position + editSize <= editList.size();
         position += editSize)
    {
        auto number = readNumber(editList.substr(position + timeSize, timeSize));
        auto time = isLong ? static_cast<std::int64_t>(number)
                           : static_cast<std::int32_t>(number);

        if (time >= 0)
            return SoundEdit {.firstSample = time,
                              .samplePosition = position + 2 * timeSize - 4};
    }

    return {};
}

std::optional<SoundEdit> findSoundEdit(std::string_view file)
{
    for (auto& track: readBoxes(findBox(file, "moov")))
    {
        auto handler = findBox(findBox(track.content, "mdia"), "hdlr");

        if (handler.size() < 12 || handler.substr(8, 4) != "soun")
            continue;

        auto editList = findBox(findBox(track.content, "edts"), "elst");

        if (auto edit = readEditList(editList))
        {
            auto position = static_cast<std::size_t>(editList.data() - file.data());
            edit->typePosition = position - 4;
            edit->samplePosition += position;
            return edit;
        }
    }

    return {};
}

void replace(const eacp::FilePath& movie,
             std::size_t SoundEdit::* position,
             std::string_view bytes)
{
    auto file = eacp::Files::readFile(movie);

    if (auto edit = findSoundEdit(file))
        eacp::Files::writeFile(movie,
                               file.replace((*edit).*position, bytes.size(), bytes));
}
} // namespace

std::optional<SoundEdit> readSoundEdit(const eacp::FilePath& movie)
{
    return findSoundEdit(eacp::Files::readFile(movie));
}

void removeSoundEdit(const eacp::FilePath& movie)
{
    replace(movie, &SoundEdit::typePosition, "free");
}

void playFromFirstSample(const eacp::FilePath& movie)
{
    replace(movie, &SoundEdit::samplePosition, std::string(4, '\0'));
}

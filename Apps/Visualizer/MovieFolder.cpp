#include "MovieFolder.h"

#include <ShaderVST/Performance/FileRetry.h>
#include <ShaderVST/Performance/PerformanceFolder.h>

#include <eacp/Core/Utils/File.h>
#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Utils/Hash.h>
#include <eacp/Core/Utils/StdPath.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <functional>
#include <span>
#include <stdexcept>
#include <system_error>
#include <vector>

namespace ShaderVST
{
namespace Files = eacp::Files;

namespace
{
struct Mark
{
    RecordingId recording = 0;
    MovieFormat format;
};

// An MP4 box of a kind that players skip, with an id of our own: its size, "uuid", the
// id's 16 bytes, the recording's 8, and then the format in four numbers of 4 bytes: the
// width, the height, the frames per second, and 1 for a transparent background or else
// 0. A movie with another number there was made with settings that this version does not
// know.
using MarkStart = std::array<std::uint8_t, 24>;
constexpr auto markStart =
    MarkStart {0,   0,   0,   48,  'u', 'u', 'i', 'd', 'S', 'h', 'a', 'd',
               'e', 'r', 'V', 'S', 'T', ' ', 'm', 'o', 'v', 'i', 'e', '2'};

// Ends with the recording. All of these movies had one format.
constexpr auto firstMarkStart =
    MarkStart {0,   0,   0,   32,  'u', 'u', 'i', 'd', 'S', 'h', 'a', 'd',
               'e', 'r', 'V', 'S', 'T', ' ', 'm', 'o', 'v', 'i', 'e', '1'};
constexpr auto firstFormat =
    MovieFormat {.width = 1920, .height = 1080, .framesPerSecond = 60};

using MarkBytes = std::vector<std::uint8_t>;

// Of every MovieFormat.
constexpr auto movieExtensions = std::string_view {".mp4;.mov"};

// As eacp::TemporaryFile calls them.
constexpr auto workingPrefix = std::string_view {"eacp-temp-"};

// One that is being made was written to a moment ago.
constexpr auto abandonedAfter = std::chrono::hours {24};

template <typename Number>
void addNumber(MarkBytes& bytes, Number number)
{
    for (auto n = std::size_t {0}; n < sizeof(number); ++n)
        bytes.push_back(static_cast<std::uint8_t>(number >> (8 * n) & 0xff));
}

template <typename Number>
Number takeNumber(std::span<const std::uint8_t>& bytes)
{
    auto number = Number {0};

    for (auto n = std::size_t {0}; n < sizeof(number); ++n)
        number |= Number {bytes[n]} << (8 * n);

    bytes = bytes.subspan(sizeof(number));
    return number;
}

MarkBytes makeMark(const Mark& mark)
{
    auto bytes = MarkBytes {markStart.begin(), markStart.end()};
    addNumber(bytes, mark.recording);

    for (auto setting: {mark.format.width,
                        mark.format.height,
                        mark.format.framesPerSecond,
                        mark.format.transparentBackground ? 1 : 0})
        addNumber(bytes, static_cast<std::uint32_t>(setting));

    return bytes;
}

// What follows the start of a box at the end of the file. Empty if there is another end.
MarkBytes readMarkContent(eacp::File& file, const MarkStart& start)
{
    auto size = file.size();
    auto bytes = MarkBytes(start[3]);
    auto numBytes = static_cast<int>(bytes.size());

    if (size < bytes.size()
        || file.read(size - bytes.size(), {bytes.data(), numBytes}) != numBytes
        || !std::equal(start.begin(), start.end(), bytes.begin()))
        return {};

    return {bytes.begin() + start.size(), bytes.end()};
}

std::optional<Mark> readMark(const eacp::FilePath& movie)
{
    auto file = eacp::File {movie};

    if (auto content = readMarkContent(file, firstMarkStart); !content.empty())
    {
        auto bytes = std::span<const std::uint8_t> {content};
        return Mark {takeNumber<RecordingId>(bytes), firstFormat};
    }

    auto content = readMarkContent(file, markStart);

    if (content.empty())
        return {};

    auto bytes = std::span<const std::uint8_t> {content};
    auto takeSetting = [&]
    { return static_cast<int>(takeNumber<std::uint32_t>(bytes)); };

    auto mark = Mark {};
    mark.recording = takeNumber<RecordingId>(bytes);
    mark.format.width = takeSetting();
    mark.format.height = takeSetting();
    mark.format.framesPerSecond = takeSetting();

    auto transparency = takeSetting();
    mark.format.transparentBackground = transparency == 1;
    auto isKnown = transparency == 0 || transparency == 1;
    return isKnown ? std::optional {mark} : std::nullopt;
}

struct MarkedMovie
{
    RecordingId recording = 0;
    FinishedMovie movie;
    std::filesystem::file_time_type written;
};

std::vector<MarkedMovie> readMovies(const eacp::FilePath& folder)
{
    auto movies = std::vector<MarkedMovie> {};

    for (auto& path: Files::listFiles(folder))
    {
        if (!path.hasExtension(movieExtensions)
            || path.fileName().starts_with(workingPrefix))
            continue;

        if (auto mark = readMark(path))
        {
            auto error = std::error_code {};
            auto written =
                std::filesystem::last_write_time(eacp::toStdPath(path), error);
            movies.push_back({mark->recording, {path, mark->format}, written});
        }
    }

    std::ranges::stable_sort(movies, std::ranges::greater {}, &MarkedMovie::written);
    return movies;
}

bool renameFile(const eacp::FilePath& from, const eacp::FilePath& to)
{
    auto error = std::error_code {};
    std::filesystem::rename(eacp::toStdPath(from), eacp::toStdPath(to), error);
    return !error;
}
} // namespace

eacp::FilePath getMovieFolder()
{
    return getPerformanceFolder().sibling("Movies");
}

std::optional<RecordingId> getRecordingId(const eacp::FilePath& performance)
{
    constexpr auto endSize = 4096;

    auto file = eacp::File {performance};
    auto size = file.size();
    auto text = std::to_string(size) + " ";

    if (size == 0)
        return {};

    for (auto offset:
         {std::uint64_t {0}, size - std::min<std::uint64_t>(size, endSize)})
    {
        auto bytes = std::array<std::uint8_t, endSize> {};
        auto numRead = file.read(offset, {bytes.data(), endSize});

        if (numRead <= 0)
            return {};

        text.append(bytes.begin(), bytes.begin() + numRead);
    }

    return eacp::Hashing::fnv1a64(text);
}

MoviesByRecording findMovies(const eacp::FilePath& folder)
{
    auto latest = MoviesByRecording {};

    for (auto& [recording, movie, written]: readMovies(folder))
        latest.emplace(recording, movie);

    return latest;
}

eacp::FilePath findRecording(const eacp::FilePath& lastPath, RecordingId recording)
{
    if (getRecordingId(lastPath) == recording)
        return lastPath;

    for (auto& path: Files::listFiles(lastPath.parentDirectory()))
        if (path.hasExtension(performanceExtension)
            && getRecordingId(path) == recording)
            return path;

    return {};
}

eacp::FilePath keepMovie(const FinishedMovie& made,
                         const eacp::FilePath& folder,
                         RecordingId recording,
                         const std::string& name)
{
    auto older = readMovies(folder);
    std::erase_if(older,
                  [&](const MarkedMovie& movie)
                  { return movie.recording != recording; });

    if (!older.empty() && older.front().movie.format == made.format)
        return older.front().movie.path;

    auto mark = makeMark({recording, made.format});
    auto moveTo = [&](const eacp::FilePath& path)
    { return retryWhileInUse([&] { return renameFile(made.path, path); }); };

    auto keepAs = [&](const eacp::FilePath& path)
    {
        for (auto& [id, movie, written]: older)
            if (movie.path != path)
                Files::removeFile(movie.path);

        return path;
    };

    if (Files::appendFile(made.path, {mark.data(), static_cast<int>(mark.size())}))
    {
        auto extension = made.format.getExtension();
        auto sameType = std::ranges::find_if(
            older,
            [&](const MarkedMovie& movie)
            { return movie.movie.path.hasExtension(extension); });

        if (sameType != older.end() && moveTo(sameType->movie.path))
            return keepAs(sameType->movie.path);

        auto fileName = Files::legalFileName(name + std::string {extension});
        auto path = Files::nonexistentSibling(folder / fileName);

        if (moveTo(path))
            return keepAs(path);
    }

    throw std::runtime_error(
        "The movie could not be written. The disk may be full.");
}

bool deleteMovies(const eacp::FilePath& folder, RecordingId recording)
{
    auto areGone = true;

    for (auto& path: Files::listFiles(folder))
    {
        if (!path.hasExtension(movieExtensions))
            continue;

        if (auto mark = readMark(path); mark && mark->recording == recording)
            areGone =
                retryWhileInUse([&] { return Files::removeFile(path); }) && areGone;
    }

    return areGone;
}

void removeAbandonedMovies(const eacp::FilePath& folder)
{
    auto now = std::filesystem::file_time_type::clock::now();

    for (auto& path: Files::listFiles(folder))
    {
        if (!path.fileName().starts_with(workingPrefix))
            continue;

        auto error = std::error_code {};
        auto written =
            std::filesystem::last_write_time(eacp::toStdPath(path), error);

        if (!error && now - written > abandonedAfter)
            Files::removeFile(path);
    }
}

} // namespace ShaderVST

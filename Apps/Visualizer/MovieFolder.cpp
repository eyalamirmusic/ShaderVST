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
#include <stdexcept>
#include <system_error>

namespace ShaderVST
{
namespace Files = eacp::Files;

namespace
{
// An MP4 box of a kind that players skip, with an id of our own: its size, "uuid", the
// id's 16 bytes and the recording's 8.
constexpr auto markStart = std::array<std::uint8_t, 24> {
    0,   0,   0,   32,  'u', 'u', 'i', 'd', 'S', 'h', 'a', 'd',
    'e', 'r', 'V', 'S', 'T', ' ', 'm', 'o', 'v', 'i', 'e', '1'};
constexpr auto markSize = markStart.size() + sizeof(RecordingId);

using Mark = std::array<std::uint8_t, markSize>;

constexpr auto movieExtension = std::string_view {".mp4"};

// As eacp::TemporaryFile calls them.
constexpr auto workingPrefix = std::string_view {"eacp-temp-"};

// One that is being made was written to a moment ago.
constexpr auto abandonedAfter = std::chrono::hours {24};

Mark makeMark(RecordingId recording)
{
    auto mark = Mark {};
    std::ranges::copy(markStart, mark.begin());

    for (auto n = std::size_t {0}; n < sizeof(recording); ++n)
        mark[markStart.size() + n] =
            static_cast<std::uint8_t>(recording >> (8 * n) & 0xff);

    return mark;
}

std::optional<RecordingId> readMark(const eacp::FilePath& movie)
{
    auto file = eacp::File {movie};
    auto size = file.size();
    auto mark = Mark {};

    if (size < markSize
        || file.read(size - markSize, {mark.data(), static_cast<int>(markSize)})
               != static_cast<int>(markSize)
        || !std::equal(markStart.begin(), markStart.end(), mark.begin()))
        return {};

    auto recording = RecordingId {0};

    for (auto n = std::size_t {0}; n < sizeof(recording); ++n)
        recording |= RecordingId {mark[markStart.size() + n]} << (8 * n);

    return recording;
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
    auto movies = MoviesByRecording {};

    for (auto& path: Files::listFiles(folder))
        if (path.hasExtension(movieExtension)
            && !path.fileName().starts_with(workingPrefix))
            if (auto recording = readMark(path))
                movies.emplace(*recording, path);

    return movies;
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

eacp::FilePath keepMovie(const eacp::FilePath& made,
                         const eacp::FilePath& folder,
                         RecordingId recording,
                         const std::string& name)
{
    auto movies = findMovies(folder);

    if (auto older = movies.find(recording); older != movies.end())
        return older->second;

    auto fileName = Files::legalFileName(name + std::string {movieExtension});
    auto path = Files::nonexistentSibling(folder / fileName);
    auto mark = makeMark(recording);

    auto addMark = [&]
    {
        return Files::appendFile(made, {mark.data(), static_cast<int>(mark.size())});
    };

    auto rename = [&]
    {
        auto error = std::error_code {};
        std::filesystem::rename(eacp::toStdPath(made), eacp::toStdPath(path), error);
        return !error;
    };

    if (!addMark() || !retryWhileInUse(rename))
        throw std::runtime_error(
            "The movie could not be written. The disk may be full.");

    return path;
}

bool deleteMovies(const eacp::FilePath& folder, RecordingId recording)
{
    auto areGone = true;

    for (auto& path: Files::listFiles(folder))
        if (path.hasExtension(movieExtension) && readMark(path) == recording)
            areGone =
                retryWhileInUse([&] { return Files::removeFile(path); }) && areGone;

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

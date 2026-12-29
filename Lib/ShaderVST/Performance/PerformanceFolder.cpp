#include "PerformanceFolder.h"

#include "FileRetry.h"
#include "RecordingLock.h"

#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Utils/LoggingPlatform.h>
#include <eacp/Core/Utils/StdPath.h>

#include <algorithm>
#include <stdexcept>
#include <system_error>

namespace ShaderVST
{
namespace
{
ListedPerformance readEntry(const eacp::FilePath& path)
{
    auto entry = ListedPerformance {};
    entry.info.path = path;

    try
    {
        entry.info = readPerformanceInfo(path);
    }
    catch (const std::exception& error)
    {
        entry.problem = error.what();
    }

    return entry;
}
} // namespace

eacp::FilePath getPerformanceFolder()
{
    return eacp::FilePath::appSupportDirectory("Eyal Amir", "ShaderVST")
           / "Performances";
}

std::string makeRecordingName(std::string_view sceneName, std::time_t time)
{
    char buffer[32] = {};
    auto local = eacp::Detail::localTime(time);
    std::strftime(buffer, sizeof(buffer), " %Y-%m-%d %H.%M", &local);

    return std::string {sceneName} + buffer;
}

std::vector<ListedPerformance> listPerformances(const eacp::FilePath& folder)
{
    auto listed = std::vector<ListedPerformance> {};

    for (auto& path: eacp::Files::listFiles(folder))
    {
        if (!path.hasExtension(performanceExtension))
            continue;

        auto performance = readEntry(path);

        // Only then, as every lock that is looked at leaves a file.
        if (!performance.info.isComplete)
        {
            if (isBeingRecorded(path))
                performance.isBeingRecorded = true;
            else
                // It may have ended since it was read.
                performance = readEntry(path);
        }

        listed.push_back(std::move(performance));
    }

    std::ranges::stable_sort(listed,
                             std::ranges::greater {},
                             [](const ListedPerformance& entry)
                             { return entry.info.creationTime; });
    return listed;
}

bool deletePerformance(const eacp::FilePath& path)
{
    return path.hasExtension(performanceExtension) && eacp::Files::exists(path)
           && !isBeingRecorded(path)
           && retryWhileInUse([&] { return eacp::Files::removeFile(path); });
}

eacp::FilePath renamePerformance(const eacp::FilePath& path,
                                 const std::string& newName)
{
    // A name that starts with a dot would hide the file.
    auto first = newName.find_first_not_of(" .\t");
    auto last = newName.find_last_not_of(" .\t");
    auto name = first == std::string::npos ? std::string {}
                                           : newName.substr(first, last - first + 1);
    auto extension = std::string {performanceExtension};
    auto fileName = eacp::Files::legalFileName(name + extension);

    if (fileName.size() <= extension.size())
        throw std::runtime_error("This name cannot be used.");

    auto newPath = path.parentDirectory() / fileName;

    if (newPath.fileName() == path.fileName())
        return path;

    // The same file where only the case of the letters differs, on some systems.
    if (eacp::Files::exists(newPath) && !eacp::Files::isSameFile(path, newPath))
        throw std::runtime_error("There already is a recording with this name.");

    auto rename = [&]
    {
        auto error = std::error_code {};
        std::filesystem::rename(
            eacp::toStdPath(path), eacp::toStdPath(newPath), error);
        return !error;
    };

    if (isBeingRecorded(path) || !retryWhileInUse(rename))
        throw std::runtime_error(
            "The recording could not be renamed. It may be in use.");

    return newPath;
}

} // namespace ShaderVST

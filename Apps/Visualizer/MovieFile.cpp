#include "MovieFile.h"

#include <ShaderVST/Performance/FileRetry.h>

#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Utils/StdPath.h>
#include <eacp/Core/Utils/TemporaryFile.h>

#include <system_error>

namespace ShaderVST
{
namespace Files = eacp::Files;

namespace
{
bool replaceByCopy(const eacp::FilePath& from, const eacp::FilePath& to)
{
    auto copy = eacp::TemporaryFile {to.parentDirectory(), to.extension()};

    if (!Files::copyFile(from, copy.path()))
        return false;

    // Not Files::moveFile(), which may remove what is there before it fails.
    auto rename = [&]
    {
        auto error = std::error_code {};
        std::filesystem::rename(
            eacp::toStdPath(copy.path()), eacp::toStdPath(to), error);
        return !error;
    };

    return retryWhileInUse(rename);
}

bool copyToNewFile(const eacp::FilePath& from, const eacp::FilePath& to)
{
    auto error = std::error_code {};
    std::filesystem::copy_file(eacp::toStdPath(from),
                               eacp::toStdPath(to),
                               std::filesystem::copy_options::none,
                               error);

    if (error && error != std::errc::file_exists)
        Files::removeFile(to);

    return !error;
}
} // namespace

bool copyMovie(const eacp::FilePath& from, const eacp::FilePath& to)
{
    if (replaceByCopy(from, to))
        return true;

    // A sandboxed host may write only the file the user chose, and none beside it.
    return !Files::exists(to) && copyToNewFile(from, to);
}

} // namespace ShaderVST

#pragma once

#include <csignal>
#include <sys/resource.h>

namespace ShaderVST
{

// Stands in for a full disk: no file of this process may grow past this. Only where
// CMake finds RLIMIT_FSIZE.
struct FileSizeLimit
{
    explicit FileSizeLimit(rlim_t numBytes)
    {
        getrlimit(RLIMIT_FSIZE, &previous);
        auto limit = previous;
        limit.rlim_cur = numBytes;
        setrlimit(RLIMIT_FSIZE, &limit);
    }

    FileSizeLimit(const FileSizeLimit&) = delete;
    FileSizeLimit& operator=(const FileSizeLimit&) = delete;

    ~FileSizeLimit()
    {
        setrlimit(RLIMIT_FSIZE, &previous);
        std::signal(SIGXFSZ, previousHandler);
    }

    void (*previousHandler)(int) = std::signal(SIGXFSZ, SIG_IGN);
    rlimit previous {};
};

} // namespace ShaderVST

#include "TestPerformance.h"

#include <NanoTest/NanoTest.h>

#include <csignal>
#include <sys/resource.h>

using namespace nano;
using namespace ShaderVST;

auto tFullDisk = test("MovieRender/reportsAFullDisk") = []
{
    if (!MovieRender::isSupported())
        return;

    auto folder = TestFolder {};
    TestPerformance {}.write(folder / "Take.shadervst");

    auto previousHandler = std::signal(SIGXFSZ, SIG_IGN);
    auto previous = rlimit {};
    getrlimit(RLIMIT_FSIZE, &previous);
    auto limit = previous;
    limit.rlim_cur = 100000;
    setrlimit(RLIMIT_FSIZE, &limit);

    auto stopwatch = eacp::Time::Stopwatch {};
    auto error = renderMovie({.performance = folder / "Take.shadervst",
                              .movie = folder / "Movie.mp4",
                              .format = smallMovie});

    setrlimit(RLIMIT_FSIZE, &previous);
    std::signal(SIGXFSZ, previousHandler);

    std::cout << "  " << error << " after " << stopwatch.elapsedMilliseconds()
              << " ms" << std::endl;
    check(!error.empty() && error != "running");
    check(folder.count() == 1);
};

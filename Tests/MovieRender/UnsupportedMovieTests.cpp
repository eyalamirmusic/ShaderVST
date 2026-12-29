#include <Visualizer/MovieRender.h>

#include <eacp/Core/Threads/EventLoop.h>

#include <NanoTest/NanoTest.h>

using namespace nano;
using namespace ShaderVST;

auto tUnsupported = test("MovieRender/saysThatItIsNotSupported") = []
{
    auto problem = std::string {};
    auto render =
        MovieRender {{}, [&](const std::string& error) { problem = error; }};

    check(!MovieRender::isSupported());
    check(render.isRunning());
    check(eacp::Threads::runEventLoopUntil([&] { return !render.isRunning(); },
                                           eacp::Time::MS {5000}));
    check(!problem.empty());
};

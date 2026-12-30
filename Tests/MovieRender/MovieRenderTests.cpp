#include "../Common/MovieFrames.h"
#include "TestPerformance.h"

#include <eacp/Core/Threads/EventLoop.h>
#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Utils/Time.h>
#include <eacp/Video/Decode/Decoder.h>
#include <eacp/Video/Decode/FrameImage.h>
#include <eacp/Video/Demux/Mp4Demuxer.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <atomic>
#include <thread>

using namespace nano;
using namespace ShaderVST;
using eacp::Time::MS;

namespace
{
// A performance, and a file where its movie goes.
struct Studio
{
    explicit Studio(const TestPerformance& performance = {})
    {
        performance.write(options.performance);
        eacp::Files::writeFile(options.movie, std::string_view {"old"});
    }

    bool isUntouched() const
    {
        return folder.count() == 2 && eacp::Files::readFile(options.movie) == "old";
    }

    TestFolder folder;
    MovieOptions options {.performance = folder / "Take.shadervst",
                          .movie = folder / "Movie.mp4",
                          .format = smallMovie};
};

double getDistance(const eacp::Graphics::Image& a, const eacp::Graphics::Image& b)
{
    constexpr auto step = 6;
    auto sum = 0.0;

    for (auto y = 0; y < a.height(); y += step)
        for (auto x = 0; x < a.width(); x += step)
        {
            auto first = a.at(x, y);
            auto second = b.at(x, y);
            sum += std::abs(first.r - second.r) + std::abs(first.g - second.g)
                   + std::abs(first.b - second.b);
        }

    return sum;
}

void checkIsRegular(const eacp::FilePath& movie, int numFrames, int framesPerSecond)
{
    auto demuxer = eacp::Video::Mp4Demuxer {};
    check(demuxer.open(movie));
    check(demuxer.samples().size() == numFrames);

    auto times = std::vector<std::int64_t> {};

    for (auto& sample: demuxer.samples())
        times.push_back(sample.presentationTime);

    std::ranges::sort(times);
    auto step =
        static_cast<std::int64_t>(demuxer.track().timescale) / framesPerSecond;
    auto isRegular = !times.empty();

    for (auto n = std::size_t {1}; n < times.size(); ++n)
        isRegular = isRegular && times[n] - times[n - 1] == step;

    check(isRegular);
}

bool runUntil(const std::function<bool()>& condition)
{
    return eacp::Threads::runEventLoopUntil(condition, MS {60000}, MS {1});
}

// In milliseconds, without the encoder.
double measureFrameTime(const MovieOptions& options)
{
    auto times = eacp::Time::Samples {};
    auto clock = eacp::Time::Stopwatch {};
    auto addFrame = [&]
    {
        times.add(clock.elapsedMilliseconds());
        clock.restart();
    };

    drawPictures(options.performance, options.format, addFrame);
    return times.median();
}

// How long the event loop takes to get to a call that another thread makes, one call
// after the other. Not with a timer, which is no finer than 15.6 ms on Windows.
struct LoopWaits
{
    // The last call may come when this is gone.
    struct State
    {
        std::atomic<int> numCalls = 0;
        std::atomic<bool> isOver = false;
        eacp::Time::Samples held;
    };

    ~LoopWaits() { stop(); }

    // Again after stop(), too, which adds to what there is.
    void start()
    {
        auto fresh = std::make_shared<State>();
        fresh->held = state->held;
        state = fresh;
        caller = std::thread {callAgainAndAgain, state};
    }

    void stop()
    {
        state->isOver = true;
        ++state->numCalls;
        state->numCalls.notify_all();

        if (caller.joinable())
            caller.join();
    }

    static void callAgainAndAgain(const std::shared_ptr<State>& state)
    {
        while (true)
        {
            auto numBefore = state->numCalls.load();

            if (state->isOver)
                return;

            eacp::Threads::callAsync(
                [state, sent = eacp::Time::Stopwatch {}]
                { arrive(*state, sent.elapsedMilliseconds()); });
            state->numCalls.wait(numBefore);
        }
    }

    // Leaves out the many that nothing held up.
    static void arrive(State& state, double milliseconds)
    {
        if (!state.isOver && milliseconds > 1.0)
            state.held.add(milliseconds);

        ++state.numCalls;
        state.numCalls.notify_all();
    }

    std::shared_ptr<State> state = std::make_shared<State>();
    std::thread caller;
};
} // namespace

auto tFrames = test("MovieRender/hasEveryFrameInOrder") = []
{
    if (!canDraw() || !MovieRender::isSupported())
        return;

    auto studio = Studio {{.numFrames = 48001}};
    auto format = getMovieFormat();
    studio.options.format = format;
    check(renderMovie(studio.options) == "");
    check(studio.folder.count() == 2);
    checkIsRegular(studio.options.movie, 61, 60);

    auto expected = drawPictures(studio.options.performance, format);
    expected.erase(expected.begin(), expected.end() - 61);

    auto decoder = eacp::Video::makeDecoder();
    check(decoder->open(studio.options.movie));
    check(decoder->info().width == format.width
          && decoder->info().height == format.height);

    auto count = std::size_t {0};
    auto numMisplaced = 0;

    for (auto frame = eacp::Video::VideoFrame {}; decoder->nextFrame(frame); ++count)
    {
        if (count >= expected.size())
            continue;

        auto image = eacp::Video::toImage(frame);
        auto distance = getDistance(image, expected[count]);

        for (auto other = count - std::min(count, std::size_t {2});
             other < std::min(count + 3, expected.size());
             ++other)
            if (other != count && getDistance(image, expected[other]) <= distance)
                ++numMisplaced;
    }

    check(count == 61);
    check(numMisplaced == 0);
};

// Few frames of a quick scene, for a software renderer to draw them too.
auto tFullSize = test("MovieRender/isFullSizeUnlessAskedOtherwise") = []
{
    if (!canDraw() || !MovieRender::isSupported())
        return;

    auto studio =
        Studio {{.scene = "spectrum", .numFrames = 4800, .numPreRollFrames = 0}};
    studio.options.format = {};
    check(renderMovie(studio.options) == "");

    auto movie = decode(studio.options.movie);
    check(movie.count == 6);
    check(movie.width == 1920 && movie.height == 1080);
};

auto tRates = test("MovieRender/isRegularAtOtherRates") = []
{
    if (!canDraw() || !MovieRender::isSupported())
        return;

    for (auto framesPerSecond: {24, 25, 30, 50, 120})
    {
        auto studio = Studio {
            {.scene = "spectrum", .format = {44100.0, 2}, .numFrames = 44100}};
        studio.options.format.framesPerSecond = framesPerSecond;
        check(renderMovie(studio.options) == "");
        checkIsRegular(studio.options.movie, framesPerSecond, framesPerSecond);
    }
};

auto tCancel = test("MovieRender/leavesNothingWhenCancelled") = []
{
    if (!MovieRender::isSupported())
        return;

    auto studio = Studio {};
    auto numCalls = 0;
    auto count = [&](const std::string& error)
    {
        ++numCalls;
        std::cout << "  finished: " << error << std::endl;
    };

    {
        auto render = MovieRender {studio.options, count};
        check(render.getProgress() == 0.0);
        check(runUntil([&] { return render.getProgress() > 0.6; }));
        check(studio.folder.count() == 3);
        auto clock = eacp::Time::Stopwatch {};
        render.cancel();
        std::cout << "  cancelled in " << clock.elapsedMilliseconds() << " ms"
                  << std::endl;
        check(!render.isRunning());
        check(studio.isUntouched());
    }

    // Destroyed before it starts, in the middle, and while the encoder finishes.
    for (auto progress: {0.0, 0.6, 1.0})
    {
        auto render = std::make_unique<MovieRender>(studio.options, count);
        check(runUntil([&] { return render->getProgress() >= progress; }));
        check(render->isRunning());
        render.reset();
        check(studio.isUntouched());
    }

    eacp::Threads::runEventLoopFor(MS {500});
    check(studio.isUntouched());
    check(numCalls == 0);
};

auto tDeleteInCallback = test("MovieRender/canBeDeletedWhenFinished") = []
{
    if (!MovieRender::isSupported())
        return;

    auto studio = Studio {};
    auto render = std::unique_ptr<MovieRender> {};
    auto result = std::string {"running"};
    render = std::make_unique<MovieRender>(studio.options,
                                           [&](const std::string& error)
                                           {
                                               result = error;
                                               render.reset();
                                           });
    check(runUntil([&] { return render == nullptr; }));
    check(result == "");
    check(!studio.isUntouched() && studio.folder.count() == 2);
};

auto tFailure = test("MovieRender/reportsWhatFails") = []
{
    if (!MovieRender::isSupported())
        return;

    auto fails = [](const Studio& studio)
    {
        auto error = renderMovie(studio.options);
        std::cout << "  " << error << std::endl;
        return !error.empty() && error != "running" && studio.isUntouched();
    };

    {
        auto studio = Studio {};
        auto middle = std::uint64_t {48000 * 4};
        auto damage = std::array<std::uint8_t, 4> {1, 2, 3, 4};
        eacp::Files::writeFileAt(studio.options.performance, middle, damage);
        check(fails(studio));
    }

    check(fails(Studio {{.format = {32000.0, 2}}}));
    check(fails(Studio {{.numFrames = 0}}));

    auto studio = Studio {};
    studio.options.format.framesPerSecond = 59;
    check(fails(studio));

    studio.options.format = {.width = 481, .height = 270};
    check(fails(studio));

    studio.options.format = smallMovie;
    studio.options.movie = studio.folder / "None/Movie.mp4";
    auto error = renderMovie(studio.options);
    check(!error.empty() && error != "running");

    studio.options.movie = studio.folder / "Movie.mp4";
    studio.options.performance = studio.folder / "None.shadervst";
    check(fails(studio));
};

// The slices are seen from outside, by calls to the event loop that they hold up.
auto tSlice = test("MovieRender/leavesTheEventLoopItsTime") = []
{
    if (!canDraw() || !MovieRender::isSupported())
        return;

    auto studio = Studio {{.scene = "spectrum", .numFrames = 5 * 48000}};
    auto frameTime = measureFrameTime(studio.options);
    auto waits = LoopWaits {};

    // On a busy machine the thread that calls may miss most of a render, or all of it.
    constexpr auto enoughWaits = 20;
    constexpr auto mostRenders = 10;

    for (auto n = 0; n < mostRenders && waits.state->held.size() <= enoughWaits; ++n)
    {
        auto result = std::string {"running"};
        auto render = MovieRender {
            studio.options, [&](const std::string& error) { result = error; }};

        // The first frames compile shaders.
        check(runUntil([&] { return render.getProgress() > 0.2; }));
        waits.start();
        check(runUntil([&] { return render.getProgress() == 1.0; }));
        waits.stop();
        check(runUntil([&] { return !render.isRunning(); }));
        check(result == "");
    }

    auto& held = waits.state->held;
    std::cout << "  " << held.size() << " waits: median " << held.median()
              << " ms, 90% below " << held.percentile(0.9) << " ms, longest "
              << held.percentile(1.0) << " ms, a frame " << frameTime << " ms"
              << std::endl;
    check(held.size() > enoughWaits);

    // Not the longest ones: on a busy machine a frame may wait for the GPU's or the
    // encoder's threads. Slices that are too long are so every time. A software
    // renderer takes longer than a slice for one frame.
    auto slice = static_cast<double>(studio.options.slice.count);
    check(held.median() < 2.0 * std::max(slice, frameTime));
};

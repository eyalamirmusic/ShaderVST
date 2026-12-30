#include "MovieRender.h"

#include "MovieWriter.h"
#include "PerformanceSound.h"

#include <eacp/Core/Threads/Timer.h>

#include <stdexcept>
#include <utility>

namespace ShaderVST
{
namespace
{
using eacp::Time::MS;
using eacp::Time::Stopwatch;

// What the event loop gets between two slices, at least.
constexpr auto betweenSlices = MS {2};

constexpr auto longestLoad = static_cast<double>(longestSceneLoad.count);
constexpr auto longestEncoderPause = 20000.0;

constexpr auto cannotWrite = "The movie could not be written. The disk may be full.";

// A movie in the making. Every function throws std::runtime_error, with a message for
// the user.
struct Take
{
    explicit Take(const MovieOptions& options)
        : format(options.format)
        , reader(options.performance)
        , picture(reader, format)
        , sound(reader)
        , writer(options.movie, format, sound.getFormat())
    {
        if (picture.getNumFrames() == 0)
            throw std::runtime_error("The recording is empty.");
    }

    // False while the scene loads or the encoder is busy.
    bool drawNextFrame()
    {
        if (!picture.prepareNextFrame())
            return keepWaiting(longestLoad, "The scene did not load.");

        auto frame = picture.getNextFrame();

        if (frame < 0)
            picture.drawNextFrame();
        else if (!writer.isReady() || !addFrame(frame))
            return keepWaiting(longestEncoderPause, cannotWrite);

        if (picture.getNextFrame() != frame + 1)
            throw std::runtime_error("The picture could not be drawn.");

        sinceLastFrame.restart();
        return true;
    }

    // False if the encoder has to be given the same frame again.
    bool addFrame(std::int64_t frame)
    {
        if (!writer.addPicture(picture))
        {
            // The view goes on once it is drawn, so the movie would lack this frame.
            if (picture.getNextFrame() != frame)
                throw std::runtime_error(cannotWrite);

            return false;
        }

        auto getSoundFrame = [this](std::int64_t pictureFrame)
        {
            auto rate = static_cast<std::int64_t>(sound.getFormat().sampleRate);
            return pictureFrame * rate / format.framesPerSecond;
        };

        writer.addSound(sound.read(
            static_cast<int>(getSoundFrame(frame + 1) - getSoundFrame(frame))));
        return true;
    }

    bool keepWaiting(double longest, const char* problem) const
    {
        if (sinceLastFrame.elapsedMilliseconds() > longest)
            throw std::runtime_error(problem);

        return false;
    }

    bool isDrawn() const { return picture.getNextFrame() == picture.getNumFrames(); }

    double getProgress() const
    {
        auto before = picture.getNumPreRollFrames();
        return static_cast<double>(picture.getNextFrame() + before)
               / static_cast<double>(picture.getNumFrames() + before);
    }

    MovieFormat format;
    PerformanceReader reader;
    PerformancePicture picture;
    PerformanceSound sound;
    MovieWriter writer;
    Stopwatch sinceLastFrame;
};
} // namespace

struct MovieRender::Native : std::enable_shared_from_this<Native>
{
    enum class State
    {
        Drawing,
        Finishing,
        Delivering,
        Over
    };

    Native(const MovieOptions& optionsToUse, OnFinished onFinishedToUse)
        : options(optionsToUse)
        , onFinished(std::move(onFinishedToUse))
        , timer(std::in_place, [this] { tick(); }, betweenSlices)
    {
    }

    void tick()
    {
        if (state == State::Drawing)
            attempt([this] { drawSlice(); });
    }

    void drawSlice()
    {
        auto stopwatch = Stopwatch {};
        auto budget = static_cast<double>(options.slice.count);

        if (!take)
        {
            if (!isSupported())
                throw std::runtime_error("Movies cannot be made here.");

            take = std::make_shared<Take>(options);
        }

        for (auto lastFrame = 0.0;
             stopwatch.elapsedMilliseconds() + lastFrame <= budget;)
        {
            auto start = stopwatch.elapsedMilliseconds();

            if (!take->drawNextFrame())
                return;

            progress = take->getProgress();

            if (take->isDrawn())
                return finish();

            lastFrame = stopwatch.elapsedMilliseconds() - start;
        }
    }

    void finish()
    {
        state = State::Finishing;

        // Later, as the writer must not be deleted by its own callback. It has to stay
        // until it is done, also if nobody wants the movie any more.
        auto deliver = [finishing = take, weak = weak_from_this()]
        {
            if (auto self = weak.lock(); self && self->state == State::Finishing)
                self->attempt(
                    [&]
                    {
                        finishing->writer.moveIntoPlace();
                        self->deliver({});
                    });
        };

        take->writer.finish().then([deliver] { eacp::Threads::callAsync(deliver); });
    }

    template <typename Function>
    void attempt(Function&& function)
    {
        try
        {
            function();
        }
        catch (const std::exception& error)
        {
            deliver(error.what());
        }
    }

    // Not from here, as this may be the timer's callback, which cannot end it.
    void deliver(const std::string& error)
    {
        endTake();
        state = State::Delivering;

        eacp::Threads::callAsync(
            [weak = weak_from_this(), error]
            {
                auto self = weak.lock();

                if (!self || self->state != State::Delivering)
                    return;

                self->state = State::Over;
                self->timer.reset();
                self->onFinished(error);
            });
    }

    // Finishes a movie that nobody wants, too: a Windows encoder that is destroyed with
    // frames still in it crashes in one of its own threads.
    void endTake()
    {
        auto ending = std::exchange(take, nullptr);

        if (!ending)
            return;

        if (state == State::Drawing)
        {
            auto finished = ending->writer.finish();

            if (!finished.isReady())
                finished.then([ending] { eacp::Threads::callAsync([ending] {}); });
        }

        ending->writer.discard();
    }

    void cancel()
    {
        endTake();
        state = State::Over;
        timer.reset();
    }

    MovieOptions options;
    OnFinished onFinished;
    State state = State::Drawing;
    std::shared_ptr<Take> take;
    double progress = 0.0;
    std::optional<eacp::Threads::Timer> timer;
};

bool MovieRender::isSupported()
{
    return eacp::GPU::Device::shared().isValid();
}

bool MovieRender::canBeTransparent()
{
    return isSupported()
           && eacp::Video::canEncode(eacp::Video::VideoCodec::HevcWithAlpha);
}

MovieRender::MovieRender(const MovieOptions& options, OnFinished onFinished)
    : native(std::make_shared<Native>(options, std::move(onFinished)))
{
}

MovieRender::~MovieRender()
{
    cancel();
}

void MovieRender::cancel()
{
    native->cancel();
}

bool MovieRender::isRunning() const
{
    return native->state != Native::State::Over;
}

double MovieRender::getProgress() const
{
    return native->progress;
}

} // namespace ShaderVST

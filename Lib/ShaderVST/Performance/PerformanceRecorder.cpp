#include "PerformanceRecorder.h"

#include "AudioThreadLink.h"
#include "BlockFeed.h"
#include "ChangeClock.h"
#include "PerformanceWriter.h"
#include "RecordingLock.h"

#include <eacp/Core/Utils/Files.h>

#include <algorithm>
#include <deque>
#include <mutex>
#include <optional>
#include <stdexcept>

namespace ShaderVST
{
namespace
{
constexpr auto diskProblem =
    "The recording ended early: the disk is full or cannot be written to. Everything "
    "up to then was kept.";

std::vector<RecordedControl> getState(const ControlSource& source)
{
    auto state = std::vector<RecordedControl> {};

    for (auto index = 0; index < source.getNumControls(); ++index)
    {
        auto value = source.getValue(index);
        state.push_back({source.getId(index), value, source.getText(index, value)});
    }

    return state;
}

struct ClaimedPath
{
    eacp::FilePath path;
    std::unique_ptr<RecordingLock> lock;
};

// No file that is there, and none that another instance is about to write.
ClaimedPath claimPath(const PerformanceOptions& options)
{
    constexpr auto mostWithOneName = 10000;

    if (!eacp::Files::createDirectories(options.folder))
        throw std::runtime_error("The folder for recordings could not be created: "
                                 + options.folder.nativeString());

    auto name = options.name.empty() ? std::string {"Recording"} : options.name;
    auto extension = std::string {performanceExtension};
    auto stem =
        (options.folder / eacp::Files::legalFileName(name + extension)).stem();

    for (auto n = 1; n <= mostWithOneName; ++n)
    {
        auto number = n == 1 ? std::string {} : "(" + std::to_string(n) + ")";
        auto path = options.folder / (stem + number + extension);

        if (eacp::Files::exists(path))
            continue;

        auto lock = std::make_unique<RecordingLock>(path);

        if (lock->isHeld() && !eacp::Files::exists(path))
            return {path, std::move(lock)};
    }

    throw std::runtime_error("There are too many recordings with this name.");
}

void checkFormat(const RecordedAudioFormat& format)
{
    if (format.numChannels != 1 && format.numChannels != 2)
        throw std::runtime_error("Recording needs mono or stereo audio, not "
                                 + std::to_string(format.numChannels)
                                 + " channels.");

    if (!(format.sampleRate >= 1000.0 && format.sampleRate <= 1000000.0))
        throw std::runtime_error("Recording does not support this sample rate.");
}

// Everything but start() and finish() runs on the feed's thread, or is safe from any. The
// controls have a thread of their own, as the feed's may have to wait for the disk.
class Take final : BlockFeed::Output
{
public:
    Take(ClaimedPath claimed,
         const PerformanceOptions& options,
         const ControlSource& sourceToUse)
        : path(std::move(claimed.path))
        , lock(std::move(claimed.lock))
        , source(sourceToUse)
        , startState(getState(source))
        , writer(path,
                 {.format = options.format,
                  .creationTime = static_cast<std::int64_t>(std::time(nullptr)),
                  .controls = startState})
        , clock(options.format.sampleRate)
        , feed(*this, options.format, options.clock, "Performance Writer")
        , watcher({.name = "Performance Controls",
                   .priority = eacp::Threads::ThreadPriority::High})
    {
        for (auto& control: startState)
            values.push_back(control.value);
    }

    ~Take() { stopWatching(); }

    void start(PlanarAudio newPreRoll)
    {
        preRoll = std::move(newPreRoll);
        feed.start();
        watcher.start([this] { watchControls(); });
    }

    // True if everything was written.
    bool finish()
    {
        stopWatching();
        feed.finish();
        return writer.finish() && !hasFailed;
    }

    bool isFailed() const noexcept { return hasFailed; }
    BlockFeed& getFeed() noexcept { return feed; }

    const eacp::FilePath path;

private:
    struct Change
    {
        double seconds;
        std::uint32_t control;
        float value;
    };

    void willLookForBlocks() override { writePreRoll(); }

    void hasReached(double seconds, std::int64_t frame) override
    {
        while (auto change = takeChange(seconds))
        {
            auto text =
                source.getText(static_cast<int>(change->control), change->value);
            watch(writer.addChange({.frame = clock.getFrame(change->seconds, frame),
                                    .control = change->control,
                                    .value = change->value,
                                    .text = std::move(text)}));
        }

        clock.setPoint(seconds, frame);
    }

    // The first until then.
    std::optional<Change> takeChange(double seconds)
    {
        auto guard = std::scoped_lock {changesMutex};

        if (changes.empty() || changes.front().seconds > seconds)
            return {};

        auto change = changes.front();
        changes.pop_front();
        return change;
    }

    bool writeSound(const float* const* channels, int numFrames) override
    {
        return watch(writer.addAudio(channels, numFrames));
    }

    void writePreRoll()
    {
        if (preRoll.empty())
            return;

        auto channels = std::vector<const float*> {};

        for (auto& channel: preRoll)
            channels.push_back(channel.data());

        watch(writer.addPreRoll(channels.data(),
                                static_cast<int>(preRoll.front().size())));
        preRoll = {};
    }

    void watchControls()
    {
        while (isWatching)
        {
            findChanges();
            eacp::Time::sleep(pauseBetweenLooks);
        }

        findChanges();
    }

    void stopWatching()
    {
        isWatching = false;

        if (watcher.isJoinable())
            watcher.join();
    }

    void findChanges()
    {
        // Held while the time is read, too: the feed must not go past a change that is
        // about to be added.
        auto guard = std::scoped_lock {changesMutex};

        if (feed.isInterrupted())
            return;

        for (auto index = std::size_t {0}; index < values.size(); ++index)
        {
            auto value = source.getValue(static_cast<int>(index));

            // By their bits, as something that is not a number equals nothing.
            if (std::bit_cast<std::uint32_t>(value)
                == std::bit_cast<std::uint32_t>(values[index]))
                continue;

            values[index] = value;
            changes.push_back({feed.getElapsedSeconds(),
                               static_cast<std::uint32_t>(index),
                               value});
        }
    }

    bool watch(bool isWritten)
    {
        if (!isWritten)
        {
            hasFailed = true;
            feed.interrupt();
        }

        return isWritten;
    }

    // Until the file is closed.
    std::unique_ptr<RecordingLock> lock;

    const ControlSource& source;
    std::vector<RecordedControl> startState;
    PerformanceWriter writer;
    PlanarAudio preRoll;

    static constexpr auto pauseBetweenLooks = eacp::Time::MS {5};

    // As the watcher last saw them.
    std::vector<float> values;

    // Not in the file yet, as the sound around them has not arrived.
    std::deque<Change> changes;
    std::mutex changesMutex;
    ChangeClock clock;

    std::atomic<bool> hasFailed {false};
    std::atomic<bool> isWatching {true};

    // Last, so that their threads end before what they use goes.
    BlockFeed feed;
    eacp::Threads::Thread watcher;
};

bool isUsable(const PlanarAudio& preRoll, const RecordedAudioFormat& format)
{
    return static_cast<int>(preRoll.size()) == format.numChannels
           && !preRoll.front().empty()
           && preRoll.front().size() == preRoll.back().size();
}

std::unique_ptr<Take> startTake(ClaimedPath claimed,
                                const PerformanceOptions& options,
                                const ControlSource& controls)
{
    auto take = std::make_unique<Take>(std::move(claimed), options, controls);
    auto preRoll = options.readPreRoll ? options.readPreRoll() : PlanarAudio {};
    take->start(isUsable(preRoll, options.format) ? std::move(preRoll)
                                                  : PlanarAudio {});
    return take;
}
} // namespace

struct PerformanceRecorder::Native
{
    std::unique_ptr<Take> take;

    // What pushAudio() and interrupt() may use.
    AudioThreadLink<BlockFeed> audioLink;

    // Of the last take.
    bool hasFailed = false;
};

PerformanceRecorder::PerformanceRecorder()
    : native(std::make_unique<Native>())
{
}

PerformanceRecorder::~PerformanceRecorder()
{
    native->audioLink.detach();

    if (native->take)
        native->take->finish();
}

void PerformanceRecorder::start(const PerformanceOptions& options,
                                const ControlSource& controls)
{
    if (native->take)
        throw std::runtime_error("A recording is already running.");

    checkFormat(options.format);
    native->hasFailed = false;
    auto claimed = claimPath(options);
    auto path = claimed.path;

    try
    {
        native->take = startTake(std::move(claimed), options, controls);
    }
    catch (...)
    {
        deletePerformance(path);
        throw;
    }

    native->audioLink.attach(native->take->getFeed());
}

void PerformanceRecorder::pushAudio(const float* const* channels,
                                    const RecordedAudioFormat& format,
                                    int numFrames) noexcept
{
    native->audioLink.enter([&](BlockFeed& feed)
                            { feed.push(channels, format, numFrames); });
}

void PerformanceRecorder::interrupt() noexcept
{
    native->audioLink.enter([](BlockFeed& feed) { feed.interrupt(); });
}

bool PerformanceRecorder::isInterrupted() const
{
    return native->take && native->take->getFeed().isInterrupted();
}

std::string PerformanceRecorder::getProblem() const
{
    auto hasFailed = native->take ? native->take->isFailed() : native->hasFailed;
    return hasFailed ? diskProblem : "";
}

std::optional<PerformanceInfo> PerformanceRecorder::stop()
{
    if (!native->take)
        return {};

    native->audioLink.detach();
    native->hasFailed = !native->take->finish();

    // Closes the file.
    auto path = native->take->path;
    native->take.reset();
    return readPerformanceInfo(path);
}

void PerformanceRecorder::discard()
{
    if (!native->take)
        return;

    native->audioLink.detach();
    auto path = native->take->path;
    native->take.reset();
    deletePerformance(path);
}

bool PerformanceRecorder::isRecording() const
{
    return native->take != nullptr;
}

double PerformanceRecorder::getElapsedSeconds() const
{
    return native->take ? native->take->getFeed().getElapsedSeconds() : 0.0;
}

std::int64_t PerformanceRecorder::getDroppedFrames() const
{
    return native->take ? native->take->getFeed().getDroppedFrames() : 0;
}

} // namespace ShaderVST

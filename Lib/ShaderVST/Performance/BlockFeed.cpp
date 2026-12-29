#include "BlockFeed.h"

#include <algorithm>
#include <type_traits>

namespace ShaderVST
{

BlockFeed::BlockFeed(Output& outputToUse,
                     const RecordedAudioFormat& formatToUse,
                     SoundClock clockToUse,
                     const std::string& threadName)
    : output(outputToUse)
    , format(formatToUse)
    , clock(clockToUse)
    , timeline(format.sampleRate)
    , thread({.name = threadName})
{
    static_assert(std::is_trivially_copyable_v<Chunk>);
}

BlockFeed::~BlockFeed()
{
    stopThread(State::Discarded);
}

void BlockFeed::start()
{
    startTime = clock();
    thread.start([this] { run(); });
}

void BlockFeed::push(const float* const* channels,
                     const RecordedAudioFormat& blockFormat,
                     int numFrames) noexcept
{
    if (numFrames <= 0)
        return;

    if (blockFormat != format)
        interrupt();

    if (hasEnded)
        return;

    auto seconds = getElapsedSeconds();

    for (auto start = 0; start < numFrames; start += chunkSize)
    {
        auto record = queue.nextWritable();

        if (record.empty())
        {
            numDropped += numFrames - start;
            return;
        }

        auto& chunk = *reinterpret_cast<Chunk*>(record.data());
        chunk.seconds = seconds + start / format.sampleRate;
        chunk.numFrames = std::min(numFrames - start, chunkSize);

        for (auto n = std::size_t {0};
             n < static_cast<std::size_t>(format.numChannels);
             ++n)
            std::copy_n(
                channels[n] + start, chunk.numFrames, chunk.samples[n].data());

        queue.commitWrite();
    }
}

void BlockFeed::interrupt() noexcept
{
    hasEnded = true;
}

bool BlockFeed::isInterrupted() const noexcept
{
    return hasEnded;
}

void BlockFeed::finish()
{
    endSeconds = getElapsedSeconds();
    stopThread(State::Finishing);
}

std::int64_t BlockFeed::getDroppedFrames() const noexcept
{
    return numDropped;
}

double BlockFeed::getElapsedSeconds() const noexcept
{
    return (clock() - startTime).seconds();
}

void BlockFeed::stopThread(State newState)
{
    if (!thread.isJoinable())
        return;

    state = newState;
    thread.join();
}

void BlockFeed::run()
{
    while (state == State::Running)
    {
        feed(getElapsedSeconds());
        eacp::Time::sleep(pauseBetweenFeeds);
    }

    if (state != State::Finishing)
        return;

    if (feed(endSeconds) && !hasEnded)
        writeSilence(timeline.getMissingFramesAtEnd(endSeconds));

    output.hasReached(endSeconds, timeline.getPosition());
}

// The time must be read before this looks for blocks: one that arrives meanwhile is then
// later than any silence written here. Returns false when the output takes no more.
bool BlockFeed::feed(double seconds)
{
    output.willLookForBlocks();

    for (;;)
    {
        auto record = queue.nextReadable();

        if (record.empty())
            break;

        auto& chunk = *reinterpret_cast<const Chunk*>(record.data());
        auto isWritten = writeChunk(chunk);

        if (!isWritten)
            numDropped += chunk.numFrames;

        queue.commitRead();

        if (!isWritten)
            return false;
    }

    auto numMissing = hasEnded ? 0 : timeline.getMissingFrames(seconds);

    if (numMissing == 0)
        return true;

    auto isWritten = writeSilence(numMissing);
    output.hasReached(seconds, timeline.getPosition());
    return isWritten;
}

bool BlockFeed::writeChunk(const Chunk& chunk)
{
    auto channels = std::array {chunk.samples[0].data(), chunk.samples[1].data()};

    if (!writeSilence(timeline.getMissingFrames(chunk.seconds)))
        return false;

    output.hasReached(chunk.seconds, timeline.getPosition());

    if (!output.writeSound(channels.data(), chunk.numFrames))
        return false;

    timeline.addSound(chunk.numFrames);
    return true;
}

bool BlockFeed::writeSilence(std::int64_t numFrames)
{
    static constexpr auto silence = std::array<float, chunkSize> {};
    static constexpr auto channels = std::array {silence.data(), silence.data()};

    while (numFrames > 0)
    {
        auto size = static_cast<int>(std::min<std::int64_t>(numFrames, chunkSize));

        if (!output.writeSound(channels.data(), size))
            return false;

        timeline.addSilence(size);
        numFrames -= size;
    }

    return true;
}

} // namespace ShaderVST

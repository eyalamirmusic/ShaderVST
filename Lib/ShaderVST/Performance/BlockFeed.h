#pragma once

#include "AudioFormat.h"
#include "SoundClock.h"
#include "SoundTimeline.h"

#include <eacp/Core/Threads/BlockRing.h>
#include <eacp/Core/Threads/Thread.h>
#include <eacp/Core/Utils/Time.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <string>

namespace ShaderVST
{

// Takes the host's blocks to an output through a thread of its own. It puts each block
// where it arrived in time and fills the gaps with silence while they last, so the audio
// thread only ever copies its own block.
class BlockFeed
{
public:
    static constexpr auto pauseBetweenFeeds = eacp::Time::MS {5};

    // All on the feed's thread. Times are in seconds since start().
    struct Output
    {
        virtual ~Output() = default;

        // Sound or silence, planar. False when it takes no more now.
        virtual bool writeSound(const float* const* channels, int numFrames) = 0;

        // Before each look for new blocks, about every 5 ms.
        virtual void willLookForBlocks() {}

        // The recording has this many frames, and what comes next belongs to this time:
        // before each piece of a block, after silence, and at the end.
        virtual void hasReached(double /*seconds*/, std::int64_t /*frame*/) {}
    };

    // The output must outlive this. Between one and two channels.
    BlockFeed(Output& outputToUse,
              const RecordedAudioFormat& formatToUse,
              SoundClock clockToUse,
              const std::string& threadName);

    // Leaves out what still waits.
    ~BlockFeed();

    // The recording begins now. Before any other thread uses this.
    void start();

    // Any thread, after start().
    double getElapsedSeconds() const noexcept;

    // Audio thread. Neither allocates nor locks. A block of another format interrupts.
    void push(const float* const* channels,
              const RecordedAudioFormat& blockFormat,
              int numFrames) noexcept;

    // Any thread. No more sound is taken, and no more silence is added.
    void interrupt() noexcept;
    bool isInterrupted() const noexcept;

    // Once nothing is pushed any more. Returns when the output has all sound up to now.
    void finish();

    // In the host's sample rate.
    std::int64_t getDroppedFrames() const noexcept;

private:
    static constexpr auto chunkSize = 256;

    // Blocks shorter than a chunk take a whole one.
    static constexpr auto queueSize = 1024;

    struct Chunk
    {
        double seconds;
        int numFrames;
        std::array<std::array<float, chunkSize>, 2> samples;
    };

    enum class State
    {
        Running,
        Finishing,
        Discarded
    };

    void stopThread(State newState);

    void run();
    bool feed(double seconds);
    bool writeChunk(const Chunk& chunk);
    bool writeSilence(std::int64_t numFrames);

    Output& output;
    RecordedAudioFormat format;

    SoundClock clock;
    eacp::Time::Instant startTime;
    double endSeconds = 0.0;
    std::atomic<State> state {State::Running};
    std::atomic<bool> hasEnded {false};
    std::atomic<std::int64_t> numDropped {0};
    eacp::Threads::BlockRing queue {static_cast<int>(sizeof(Chunk)), queueSize};

    SoundTimeline timeline;
    eacp::Threads::Thread thread;
};

} // namespace ShaderVST

#pragma once

#include <ShaderVST/Performance/SoundClock.h>

#include <MakeASound/MakeASoundCore.h>

#include <atomic>
#include <cstdint>

namespace ShaderVST
{

// The plugin's stereo signal, from the audio thread to any number of editors.
class AudioTap
{
public:
    AudioTap();

    // Any thread.
    void setSampleRate(double newRate) noexcept;
    double getSampleRate() const noexcept;

    // Audio thread. A mono signal goes to both sides.
    void push(const MakeASound::Buffer& audio) noexcept;

    // Message thread. Counts every sample per channel received so far.
    std::int64_t getPosition() noexcept;

    // Message thread. From where on the audio leads up to now without a gap, as far as
    // it is held: the same as getPosition() once the host has stopped.
    std::int64_t getStartOfRecent() noexcept;

    // Message thread. Fills both channels, of one size, with the oldest samples after
    // the position that are still held, and moves the position past them. Returns how
    // many there were.
    int read(std::int64_t& position,
             MakeASound::Channel left,
             MakeASound::Channel right) noexcept;

    // Of the recordings, too. Set before any audio comes.
    SoundClock clock = eacp::Time::Instant::now;

private:
    void keep(MakeASound::ConstChannel interleaved) noexcept;

    // Left and right in turn, always pushed in pairs, so a full one drops whole pairs.
    MakeASound::SampleFifo fifo;
    std::atomic<double> sampleRate;

    // Audio thread. What the fifo has taken, per channel.
    std::int64_t numPushed = 0;

    // Where the audio after the last gap starts, and when the last came, in nanoseconds.
    // 0 when what came before does not go on.
    std::atomic<std::int64_t> gapEnd {0};
    std::atomic<std::int64_t> lastPush {0};

    MakeASound::Vector<float> recent;
    std::int64_t numKept = 0;
};

} // namespace ShaderVST

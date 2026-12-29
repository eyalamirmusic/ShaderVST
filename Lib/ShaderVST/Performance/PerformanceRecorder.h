#pragma once

#include "PerformanceFolder.h"
#include "SoundClock.h"

#include <functional>
#include <memory>

namespace ShaderVST
{

// One buffer per channel, all of one length.
using PlanarAudio = std::vector<std::vector<float>>;

struct PerformanceOptions
{
    // Created if missing.
    eacp::FilePath folder = getPerformanceFolder();

    // Of the file, without its extension. Gets a number if it is taken.
    std::string name {};
    RecordedAudioFormat format {};

    // Gives the audio just before the recording, with the channels of the format. Called
    // by start() at the last moment, so that the recording goes on where this ends.
    std::function<PlanarAudio()> readPreRoll = {};

    SoundClock clock = eacp::Time::Instant::now;
};

// Records audio and every control as they change, to be drawn later. A thread of its own
// writes to the disk as it goes. Everything but pushAudio() and interrupt() is for the
// message thread.
class PerformanceRecorder
{
public:
    PerformanceRecorder();

    // Keeps a recording that runs. No audio may be pushed any more.
    ~PerformanceRecorder();

    PerformanceRecorder(const PerformanceRecorder&) = delete;
    PerformanceRecorder& operator=(const PerformanceRecorder&) = delete;

    // Throws std::runtime_error, with a message for the user. The controls must outlive
    // the recording. A thread of the recorder's reads them about every 5 ms, so a change
    // needs neither an editor nor audio to be recorded, nor does it wait for the disk.
    void start(const PerformanceOptions& options, const ControlSource& controls);

    // From one audio thread at a time, also while nothing is recorded. Planar, with the
    // format of this block: one that start() was not given interrupts the recording.
    // Neither allocates nor locks.
    //
    // The first block is frame 0. Whenever no audio comes, the recording is silent for as
    // long; less than 0.2 s counts as jitter.
    void pushAudio(const float* const* channels,
                   const RecordedAudioFormat& format,
                   int numFrames) noexcept;

    // Any thread, for audio that will not go on; a pause needs nothing.
    void interrupt() noexcept;

    // Whether the current recording takes nothing more, because the audio's format
    // changed, of interrupt(), or of a problem. Ask regularly, and call stop() then.
    bool isInterrupted() const;

    // Why the current or the last recording could not be written to its end, for the
    // user, or empty. What was written until then is kept.
    std::string getProblem() const;

    // Waits for the last blocks to be written, which takes a few milliseconds. Empty if
    // nothing was being recorded. Throws std::runtime_error, with a message for the user,
    // if the file is gone or can no longer be read.
    std::optional<PerformanceInfo> stop();

    // Deletes the recording.
    void discard();

    // From start() to stop() or discard(), also while interrupted.
    bool isRecording() const;

    // Since start(), or 0.
    double getElapsedSeconds() const;

    // Audio that came faster than it could be written. Of the current recording, or 0.
    std::int64_t getDroppedFrames() const;

private:
    struct Native;
    std::unique_ptr<Native> native;
};

} // namespace ShaderVST

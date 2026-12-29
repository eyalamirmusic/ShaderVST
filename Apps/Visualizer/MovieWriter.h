#pragma once

#include "PerformancePicture.h"

#include <eacp/Core/Utils/TemporaryFile.h>
#include <eacp/Video/Encoder.h>

namespace ShaderVST
{

// Writes a movie beside its destination, and moves it there once it is complete. Until
// then nothing changes at the destination, and nothing stays behind if this goes. Message
// thread only. Throws std::runtime_error, with a message for the user.
class MovieWriter
{
public:
    MovieWriter(const eacp::FilePath& destinationToUse,
                const MovieFormat& formatToUse,
                const RecordedAudioFormat& audioToUse);

    // Waits a moment for the encoder. While this is false it would drop a frame.
    bool isReady();

    // Draws the view for the next frame, at its time. False if the encoder did not take
    // it, which may pass: try again, unless the view was drawn.
    bool addPicture(eacp::GPU::GPUView& picture);

    // Follows what was added before. One buffer per channel.
    void addSound(const std::vector<std::vector<float>>& channels);

    // Keep this until it has resolved.
    eacp::Threads::Async<void> finish();

    // Once finish() has resolved. Checks that every frame is there.
    void moveIntoPlace();

    // Deletes what was written so far, for a writer that has to wait for finish().
    void discard();

    // The encoder gets sound in blocks of at least this many frames, unless there are
    // fewer in all. It drops whole blocks and does not tell. AAC adds up to 2112 frames
    // before the sound and 1023 after it, which would hide the loss of a shorter one.
    static constexpr auto soundBlockSize = 4096;

    // Whether a finished file has all its pictures, and every block of its sound.
    static bool isComplete(const eacp::FilePath& movie,
                           std::int64_t numPictures,
                           std::int64_t numSoundFrames);

private:
    bool begin();
    void writeSound(int numFrames);

    eacp::FilePath destination;
    MovieFormat format;
    RecordedAudioFormat audio;
    eacp::TemporaryFile file;
    eacp::OwningPointer<eacp::Video::Encoder> encoder;
    bool drawsIntoEncoder = false;
    std::int64_t numPictures = 0;
    std::int64_t numSoundFrames = 0;
    std::vector<std::vector<float>> waitingSound;
};

} // namespace ShaderVST

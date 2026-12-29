#pragma once

#include "PerformanceFile.h"

#include <eacp/Core/Utils/FileWriter.h>

namespace ShaderVST
{

// Writes a performance as it goes, a third of a second of audio at a time, so that a
// file whose writing stops anywhere can be read up to there. One thread at a time.
class PerformanceWriter
{
public:
    // Throws std::runtime_error, with a message for the user, if the file cannot be
    // written.
    PerformanceWriter(const eacp::FilePath& path,
                      const PerformanceFile::Start& start);

    // All false once a write has failed, which ends the file at its last whole piece.

    // Before any other audio, and at most once: not part of the performance itself.
    bool addPreRoll(const float* const* channels, int numFrames);

    // Planar.
    bool addAudio(const float* const* channels, int numFrames);

    // In the order of their frames. On disk with the next audio.
    bool addChange(const PerformanceFile::Change& change);

    // Writes what still waits, and marks the file as complete.
    bool finish();

    // Without the pre-roll.
    std::int64_t getNumFrames() const noexcept { return position; }

private:
    bool writeAudio();
    bool writeChanges();
    bool write(const PerformanceFile::Bytes& bytes);

    eacp::FileWriter file;
    std::uint64_t numBytes = 0;
    bool hasFailed = false;

    int numChannels;
    std::int64_t position = 0;

    // Interleaved, up to the position.
    std::vector<float> audio;

    PerformanceFile::Bytes changes;
    std::uint32_t numChanges = 0;
};

} // namespace ShaderVST

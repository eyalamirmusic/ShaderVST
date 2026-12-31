#pragma once

#include <eacp/Core/Utils/FilePath.h>

#include <cstdint>
#include <optional>

// What a movie file itself says about where its sound starts. Without it a player
// has to guess how much AAC added before the sound, and may play it late.
struct SoundEdit
{
    // The first sample to play.
    std::int64_t firstSample = 0;

    // In the file, of the box's type and of the last four bytes of firstSample.
    std::size_t typePosition = 0;
    std::size_t samplePosition = 0;
};

// None if the file has no edit list for its sound.
std::optional<SoundEdit> readSoundEdit(const eacp::FilePath& movie);

// Makes a movie that says nothing about where its sound starts.
void removeSoundEdit(const eacp::FilePath& movie);

// Makes a movie that also plays what AAC added before the sound.
void playFromFirstSample(const eacp::FilePath& movie);

#pragma once

#include <eacp/Core/Utils/FilePath.h>

#include <vector>

// The sound of a movie as a player presents it, from its first channel: without what
// the file says to leave out.
struct MovieSound
{
    // Of the first sample, after the first picture.
    double startSeconds = 0.0;

    double sampleRate = 0.0;
    int numChannels = 0;
    std::vector<float> samples;
};

// Empty when the file cannot be decoded.
MovieSound readMovieSound(const eacp::FilePath& path);

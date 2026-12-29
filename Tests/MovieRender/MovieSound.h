#pragma once

#include <eacp/Core/Utils/FilePath.h>

#include <vector>

// The decoded sound of a movie, from its first channel.
struct MovieSound
{
    double sampleRate = 0.0;
    int numChannels = 0;
    std::vector<float> samples;
};

// Empty when the file cannot be decoded.
MovieSound readMovieSound(const eacp::FilePath& path);

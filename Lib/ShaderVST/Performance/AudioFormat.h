#pragma once

namespace ShaderVST
{

struct RecordedAudioFormat
{
    bool operator==(const RecordedAudioFormat&) const = default;

    // The host's.
    double sampleRate = 48000.0;

    // One or two.
    int numChannels = 2;
};

} // namespace ShaderVST

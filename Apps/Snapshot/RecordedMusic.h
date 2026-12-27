#pragma once

#include "MusicSource.h"

#include <MakeASound/Files/AudioFileLoading.h>

namespace ShaderVST
{

// An audio file over and over. Throws std::runtime_error if it cannot be read.
class RecordedMusic final : public MusicSource
{
public:
    explicit RecordedMusic(const MakeASound::FilePath& path);

    double getSampleRate() const noexcept override;
    void render(MakeASound::Channel left, MakeASound::Channel right) override;

private:
    MakeASound::Files::LoadedAudio file;
    int nextSample = 0;
};

} // namespace ShaderVST

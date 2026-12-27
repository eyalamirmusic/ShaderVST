#include "RecordedMusic.h"

#include <stdexcept>
#include <utility>

namespace ShaderVST
{
namespace
{
MakeASound::Files::LoadedAudio load(const MakeASound::FilePath& path)
{
    auto file = MakeASound::Files::loadAudioFile(path);

    if (!file || file->audio.getNumSamples() == 0
        || file->audio.getNumChannels() == 0)
        throw std::runtime_error("Cannot read the audio file " + path.str());

    return std::move(*file);
}
} // namespace

RecordedMusic::RecordedMusic(const MakeASound::FilePath& path)
    : file(load(path))
{
}

double RecordedMusic::getSampleRate() const noexcept
{
    return file.sampleRate;
}

void RecordedMusic::render(MakeASound::Channel left, MakeASound::Channel right)
{
    auto& audio = file.audio;
    auto rightChannel = audio.getNumChannels() > 1 ? 1 : 0;

    for (auto i = 0; i < left.size(); ++i)
    {
        left[i] = audio[0][nextSample];
        right[i] = audio[rightChannel][nextSample];
        nextSample = (nextSample + 1) % audio.getNumSamples();
    }
}

} // namespace ShaderVST

#include "PerformanceSound.h"

#include <cmath>
#include <stdexcept>
#include <string>

namespace ShaderVST
{
namespace
{
// How many frames late the Decimator is, but for half a frame of the original.
constexpr auto decimatorDelay = 63;

int getDecimation(double sampleRate)
{
    for (auto factor: {1, 2, 4})
        if (sampleRate == factor * 44100.0 || sampleRate == factor * 48000.0)
            return factor;

    throw std::runtime_error("A movie can be made of audio at 44.1, 48, 88.2, 96, "
                             "176.4 or 192 kHz, not at "
                             + std::to_string(std::lround(sampleRate)) + " Hz.");
}

std::vector<float*> getPointers(std::vector<std::vector<float>>& channels)
{
    auto pointers = std::vector<float*> {};

    for (auto& channel: channels)
        pointers.push_back(channel.data());

    return pointers;
}
} // namespace

PerformanceSound::PerformanceSound(PerformanceReader& readerToUse)
    : reader(readerToUse)
    , decimation(getDecimation(reader.getInfo().format.sampleRate))
    , format(reader.getInfo().format)
    , decimator(decimation, format.numChannels)
    , source(static_cast<std::size_t>(format.numChannels))
    , decimated(static_cast<std::size_t>(format.numChannels))
{
    format.sampleRate /= decimation;

    if (decimation > 1)
        read(decimatorDelay);
}

const std::vector<std::vector<float>>& PerformanceSound::read(int numFrames)
{
    readSource(numFrames * decimation);

    if (decimation == 1)
        return source;

    for (auto& channel: decimated)
        channel.resize(static_cast<std::size_t>(numFrames));

    decimator.process(getPointers(source).data(),
                      numFrames * decimation,
                      getPointers(decimated).data());
    return decimated;
}

void PerformanceSound::readSource(int numFrames)
{
    for (auto& channel: source)
        channel.resize(static_cast<std::size_t>(numFrames));

    reader.readAudio(position, numFrames, getPointers(source).data());
    position += numFrames;

    // An encoder may give up on what is not a number.
    for (auto& channel: source)
        for (auto& sample: channel)
            if (!std::isfinite(sample))
                sample = 0.f;
}

} // namespace ShaderVST

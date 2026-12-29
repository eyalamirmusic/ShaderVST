#include "VisualizerPlugin.h"

#include "VisualizerEditor.h"

#include <algorithm>
#include <array>

namespace ShaderVST
{
using namespace MakeASound;

BusLayout VisualizerPlugin::getBusLayout() const
{
    return BusLayout::stereoInOut();
}

bool VisualizerPlugin::acceptsLayout(const BusLayout& proposed) const
{
    auto width = proposed.getMainInputChannels();

    return proposed.inputs.size() == 1 && proposed.outputs.size() == 1
           && proposed.getMainOutputChannels() == width && width >= 1 && width <= 2
           && proposed.midiInputs.empty() && proposed.midiOutputs.empty();
}

void VisualizerPlugin::prepare(const ProcessSpec& spec)
{
    audioTap.setSampleRate(spec.sampleRate);
    numChannels = spec.layout.getMainOutputChannels();
}

// The main output arrives holding the input.
void VisualizerPlugin::process(ProcessContext& context) noexcept
{
    const auto& output = context.mainOutput();
    audioTap.push(output);

    auto channels = std::array<const float*, 2> {};
    auto numUsed = std::min(output.getNumChannels(), 2);

    for (auto channel = 0; channel < numUsed; ++channel)
        channels[static_cast<std::size_t>(channel)] =
            output.getChannelPointer(channel);

    auto format = RecordedAudioFormat {audioTap.getSampleRate(), numUsed};
    performance.pushAudio(channels.data(), format, output.getNumSamples());
}

void VisualizerPlugin::startPerformance(const eacp::FilePath& folder)
{
    auto format = RecordedAudioFormat {audioTap.getSampleRate(), numChannels};
    auto options = PerformanceOptions {
        .folder = folder,
        .name = makeRecordingName(params.getScene().name, std::time(nullptr)),
        .format = format,
        .readPreRoll = [this, format]
        { return readRecentAudio(format.numChannels); },
        .clock = audioTap.clock};

    performance.start(options, recordedParams);
}

// The tap holds a mono signal on both sides.
PlanarAudio VisualizerPlugin::readRecentAudio(int numChannelsToRead)
{
    constexpr auto readSize = 4096;

    auto recent = PlanarAudio(static_cast<std::size_t>(numChannelsToRead));
    auto sides = MakeASound::Buffer {2, readSize};
    auto position = audioTap.getStartOfRecent();

    while (auto numRead = audioTap.read(position, sides[0], sides[1]))
        for (auto side = 0; side < numChannelsToRead; ++side)
        {
            auto* samples = sides.getChannelPointer(side);
            auto& channel = recent[static_cast<std::size_t>(side)];
            channel.insert(channel.end(), samples, samples + numRead);
        }

    return recent;
}

OwningPointer<Editor> VisualizerPlugin::createEditor()
{
    return EA::makeOwned<VisualizerEditor>(*this);
}

} // namespace ShaderVST

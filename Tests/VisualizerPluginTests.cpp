#include <Visualizer/VisualizerPlugin.h>

#include <NanoTest/NanoTest.h>

using namespace nano;

namespace
{
constexpr auto numChannels = 2;
constexpr auto numSamples = 700;

float getSample(int channel, int n)
{
    return channel == 0 ? static_cast<float>(n + 1) : static_cast<float>(-n - 1);
}

// One block in place, as a host gives an effect.
struct Block
{
    explicit Block(ShaderVST::VisualizerPlugin& plugin)
        : audio(numChannels, numSamples)
    {
        for (auto channel = 0; channel < numChannels; ++channel)
            for (auto n = 0; n < numSamples; ++n)
                audio[channel][n] = getSample(channel, n);

        context.prepare(plugin.getBusLayout());

        auto* channels = audio.getChannelPointers();
        context.inputs[0].referTo(channels, numChannels, numSamples, 0);
        context.outputs[0].referTo(channels, numChannels, numSamples, 0);
    }

    MakeASound::Buffer audio;
    MakeASound::ProcessContext context;
};
} // namespace

auto tPassThrough = test("VisualizerPlugin/passesAudioThrough") = []
{
    auto plugin = ShaderVST::VisualizerPlugin {};
    auto block = Block {plugin};
    plugin.process(block.context);

    auto unchanged = true;

    for (auto channel = 0; channel < numChannels; ++channel)
        for (auto n = 0; n < numSamples; ++n)
            unchanged =
                unchanged && block.audio[channel][n] == getSample(channel, n);

    check(unchanged);
};

auto tTap = test("VisualizerPlugin/givesEveryEditorBothChannels") = []
{
    auto plugin = ShaderVST::VisualizerPlugin {};
    auto block = Block {plugin};
    auto& tap = plugin.audioTap;
    auto positions = std::array<std::int64_t, 2> {tap.getPosition(), 0};

    // Far more than the tap holds, read in between.
    for (auto count = 0; count < 500; ++count)
    {
        plugin.process(block.context);
        auto received = MakeASound::Buffer {numChannels, numSamples};

        for (auto& position: positions)
        {
            auto size = tap.read(position, received[0], received[1]);
            auto matches = size == numSamples;

            for (auto n = 0; n < size; ++n)
                matches = matches && received[0][n] == getSample(0, n)
                          && received[1][n] == getSample(1, n);

            check(matches);
        }
    }
};

auto tOverrun = test("VisualizerPlugin/keepsTheChannelsApartWhenNobodyReads") = []
{
    auto plugin = ShaderVST::VisualizerPlugin {};
    auto block = Block {plugin};

    for (auto count = 0; count < 500; ++count)
        plugin.process(block.context);

    auto position = std::int64_t {0};
    auto received = MakeASound::Buffer {numChannels, numSamples};
    auto mirrored = true;
    auto total = 0;

    while (auto size = plugin.audioTap.read(position, received[0], received[1]))
    {
        for (auto n = 0; n < size; ++n)
            mirrored = mirrored && received[0][n] == -received[1][n];

        total += size;
    }

    check(mirrored);
    check(total > 48000);
};

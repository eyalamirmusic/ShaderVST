#include <Visualizer/PlaceholderView.h>
#include <Visualizer/VisualizerPlugin.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>

using namespace nano;

namespace
{
constexpr auto numChannels = 2;
constexpr auto numSamples = 64;

bool canDraw()
{
    auto& device = eacp::GPU::Device::shared();
    return device.isValid() && device.supportsReadback();
}

float getBrightest(const eacp::Graphics::Image& image)
{
    auto brightest = 0.f;

    for (auto y = 0; y < image.height(); ++y)
        for (auto x = 0; x < image.width(); ++x)
        {
            auto pixel = image.at(x, y);
            brightest = std::max({brightest, pixel.r, pixel.g, pixel.b});
        }

    return brightest;
}
} // namespace

auto tPassThrough = test("VisualizerPlugin/passesAudioThrough") = []
{
    auto plugin = ShaderVST::VisualizerPlugin {};
    auto audio = MakeASound::Buffer {numChannels, numSamples};

    for (auto channel = 0; channel < numChannels; ++channel)
        for (auto n = 0; n < numSamples; ++n)
            audio[channel][n] = static_cast<float>(channel + n);

    auto context = MakeASound::ProcessContext {};
    context.prepare(plugin.getBusLayout());

    auto* channels = audio.getChannelPointers();
    context.inputs[0].referTo(channels, numChannels, numSamples, 0);
    context.outputs[0].referTo(channels, numChannels, numSamples, 0);
    plugin.process(context);

    auto unchanged = true;

    for (auto channel = 0; channel < numChannels; ++channel)
        for (auto n = 0; n < numSamples; ++n)
            unchanged =
                unchanged && audio[channel][n] == static_cast<float>(channel + n);

    check(unchanged);
};

auto tPlaceholder = test("PlaceholderView/drawsAPicture") = []
{
    if (!canDraw())
        return;

    auto view = ShaderVST::PlaceholderView {};
    view.setBounds({0.f, 0.f, 64.f, 40.f});

    check(getBrightest(view.renderToImage(1.f)) > 0.2f);
};

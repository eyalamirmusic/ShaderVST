#include "HeadlessRenderer.h"

#include <eacp/Core/Threads/EventLoop.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace ShaderVST
{
namespace
{
constexpr auto sampleRate = 48000.0;
constexpr auto framesPerSecond = 60;
} // namespace

HeadlessRenderer::HeadlessRenderer(const SceneInfo& sceneToUse,
                                   int width,
                                   int height,
                                   float scaleToUse)
    : controls(sceneToUse.controls)
    , look(Look::getControls())
    , analysis(Analysis::getControls())
    , scene(sceneToUse)
    , scale(scaleToUse)
{
    setMusic(EA::makeOwned<SyntheticMusic>(sampleRate));
    setSampleCount(1);
    setBounds({0.f,
               0.f,
               static_cast<float>(width) / scale,
               static_cast<float>(height) / scale});
}

void HeadlessRenderer::setMusic(MakeASound::OwningPointer<MusicSource> musicToUse)
{
    music = std::move(musicToUse);

    auto samplesPerFrame = std::lround(music->getSampleRate() / framesPerSecond);
    block = MakeASound::Buffer {2, std::max(static_cast<int>(samplesPerFrame), 1)};
}

void HeadlessRenderer::applySetting(const std::string& setting)
{
    auto equals = setting.find('=');

    if (equals == std::string::npos)
        throw std::runtime_error("Expected control=value: " + setting);

    auto id = setting.substr(0, equals);
    auto value = setting.substr(equals + 1);

    if (!controls.setText(id, value) && !look.setText(id, value)
        && !analysis.setText(id, value))
        throw std::runtime_error("Unknown control or value: " + setting);
}

void HeadlessRenderer::waitUntilReady()
{
    waitUntil(&Renderer::isSceneReady);
}

void HeadlessRenderer::waitUntilLoaded()
{
    waitUntil(&Renderer::isSceneLoaded);
}

void HeadlessRenderer::waitUntil(bool (Renderer::*isDone)() const)
{
    if (!renderer)
        drawAgain();

    if (!renderer || !renderer->isValid())
        return;

    // Scenes load on this thread's timers.
    if (!eacp::Threads::runEventLoopUntil([&] { return ((*renderer).*isDone)(); },
                                          longestSceneLoad))
        throw std::runtime_error("The scene took too long to load: "
                                 + std::string {scene.id});
}

eacp::Graphics::Image HeadlessRenderer::playMusic(double seconds)
{
    return play(seconds, true);
}

eacp::Graphics::Image HeadlessRenderer::playSilence(double seconds)
{
    return play(seconds, false);
}

eacp::Graphics::Image HeadlessRenderer::drawAgain()
{
    return renderToImage(scale);
}

eacp::Graphics::Image HeadlessRenderer::play(double seconds, bool withMusic)
{
    waitUntilReady();

    auto image = eacp::Graphics::Image {};
    auto numFrames =
        std::max(static_cast<int>(std::lround(seconds * framesPerSecond)), 1);

    for (auto frame = 0; frame < numFrames; ++frame)
    {
        if (withMusic)
            music->render(block[0], block[1]);
        else
            for (auto channel: block)
                std::fill(channel.begin(), channel.end(), 0.f);

        hasNewBlock = true;
        image = renderToImage(scale);
    }

    return image;
}

void HeadlessRenderer::render(eacp::GPU::Frame& frame)
{
    if (!frame.isValid())
        return;

    if (!renderer)
        renderer.emplace(sampleCount());

    if (!renderer->isValid())
    {
        frame.beginPass();
        return;
    }

    auto advances = std::exchange(hasNewBlock, false);

    if (advances)
        renderer->addSamples(block[0], block[1], music->getSampleRate());

    renderer->render(frame,
                     {.scene = scene,
                      .controls = controls.getValues(),
                      .look = look.getValues(),
                      .analysis = analysis.getValues(),
                      .palette = *palette,
                      .delta = advances ? 1.f / framesPerSecond : 0.f,
                      .transparentBackground = transparentBackground});
}

} // namespace ShaderVST

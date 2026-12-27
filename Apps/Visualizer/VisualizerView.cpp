#include "VisualizerView.h"

#include <algorithm>
#include <utility>

namespace ShaderVST
{
namespace
{
constexpr auto longestStep = 0.1;
} // namespace

VisualizerView::VisualizerView(AudioTap& tap, VisualizerParams& paramsToUse)
    : params(paramsToUse)
    , feed(tap)
{
    setInterceptsMouseClicks(false);
    onDeviceRestored = [this] { renderer.reset(); };
}

void VisualizerView::start()
{
    feed.restart();
    pendingSeconds = 0.0;
    setContinuous(true);
}

void VisualizerView::stop()
{
    setContinuous(false);
}

void VisualizerView::update(eacp::Threads::FrameTime frameTime)
{
    auto seconds = std::max(frameTime.delta, 0.0);
    pendingSeconds = std::min(pendingSeconds + seconds, longestStep);
    onTick(seconds);
}

void VisualizerView::render(eacp::GPU::Frame& frame)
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

    auto delta = std::exchange(pendingSeconds, 0.0);
    feed.feed(*renderer, delta);

    params.getSceneControls().copyValuesTo(sceneValues);
    params.look.copyValuesTo(lookValues);
    params.analysis.copyValuesTo(analysisValues);

    renderer->render(frame,
                     {.scene = params.getScene(),
                      .controls = sceneValues,
                      .look = lookValues,
                      .analysis = analysisValues,
                      .palette = params.getPalette(),
                      .delta = static_cast<float>(delta)});
}

} // namespace ShaderVST

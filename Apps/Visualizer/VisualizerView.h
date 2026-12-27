#pragma once

#include "AnalysisFeed.h"
#include "VisualizerParams.h"

#include <ShaderVST/Render/Renderer.h>

#include <eacp/UI/UI.h>

#include <functional>
#include <optional>

namespace ShaderVST
{

// The current scene, drawn from an AudioTap on every display refresh between start() and
// stop().
class VisualizerView final : public eacp::UI::GPUComponent
{
public:
    VisualizerView(AudioTap& tap, VisualizerParams& paramsToUse);

    void start();
    void stop();

    // On every refresh, drawn or not, with the seconds since the last.
    std::function<void(double)> onTick = [](double) {};

private:
    void update(eacp::Threads::FrameTime frameTime) override;
    void render(eacp::GPU::Frame& frame) override;

    VisualizerParams& params;
    AnalysisFeed feed;
    std::optional<Renderer> renderer;
    double pendingSeconds = 0.0;

    std::vector<float> sceneValues;
    std::vector<float> lookValues;
    std::vector<float> analysisValues;
};

} // namespace ShaderVST

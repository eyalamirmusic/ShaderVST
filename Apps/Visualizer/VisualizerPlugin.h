#pragma once

#include "AudioTap.h"
#include "MovieSession.h"
#include "PerformanceSession.h"
#include "RecordedParams.h"
#include "VisualizerParams.h"

#include <atomic>

namespace ShaderVST
{

struct VisualizerPlugin
    : MakeASound::StatePlugin<MakeASound::State<VisualizerParams>>
{
    std::string_view name() const override { return "ShaderVST"; }

    MakeASound::BusLayout getBusLayout() const override;
    bool acceptsLayout(const MakeASound::BusLayout& proposed) const override;

    void prepare(const MakeASound::ProcessSpec& spec) override;
    void process(MakeASound::ProcessContext& context) noexcept override;

    MakeASound::OwningPointer<MakeASound::Editor> createEditor() override;

    AudioTap audioTap;

    // Message thread. Records what the host plays and every parameter, with what the
    // tap still holds as the pre-roll. Throws std::runtime_error, with a message for the
    // user. The editors go through `recording` instead.
    void startPerformance(const eacp::FilePath& folder = getPerformanceFolder());

    // Before the performance, which reads it.
    RecordedParams recordedParams {params};

    // Hears every block. Records on when the host resets the plugin or stops calling it
    // for a while.
    PerformanceRecorder performance;

    // Goes on without an editor, and what it has recorded is kept when the plugin goes.
    PerformanceSession recording {performance,
                                  [this](const eacp::FilePath& folder)
                                  { startPerformance(folder); }};

    // A movie that is made goes on without an editor, and is cancelled when the plugin
    // goes.
    MovieSession movies {recording};

private:
    PlanarAudio readRecentAudio(int numChannelsToRead);

    std::atomic<int> numChannels {2};
};

} // namespace ShaderVST

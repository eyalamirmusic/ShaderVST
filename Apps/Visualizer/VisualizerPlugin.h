#pragma once

#include <MakeASound/Plugin/MakeASoundPlugin.h>

namespace ShaderVST
{

struct VisualizerParams : MakeASound::ParameterGroup
{
};

struct VisualizerPlugin
    : MakeASound::StatePlugin<MakeASound::State<VisualizerParams>>
{
    std::string_view name() const override { return "ShaderVST"; }

    MakeASound::BusLayout getBusLayout() const override;
    bool acceptsLayout(const MakeASound::BusLayout& proposed) const override;

    void prepare(const MakeASound::ProcessSpec& spec) override;
    void process(MakeASound::ProcessContext& context) noexcept override;

    MakeASound::OwningPointer<MakeASound::Editor> createEditor() override;
};

} // namespace ShaderVST

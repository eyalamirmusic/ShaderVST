#include "VisualizerPlugin.h"

#include "VisualizerEditor.h"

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

void VisualizerPlugin::prepare(const ProcessSpec&) {}

// The main output arrives holding the input.
void VisualizerPlugin::process(ProcessContext&) noexcept {}

OwningPointer<Editor> VisualizerPlugin::createEditor()
{
    return EA::makeOwned<VisualizerEditor>(*this);
}

} // namespace ShaderVST

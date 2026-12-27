#include "VisualizerParams.h"

#include <ShaderVST/Render/AnalysisControls.h>
#include <ShaderVST/Render/LookControls.h>

namespace ShaderVST
{
namespace
{
std::vector<IdChoiceParam::Choice> getSceneChoices()
{
    auto choices = std::vector<IdChoiceParam::Choice> {};

    for (auto* info: getScenes())
        choices.push_back({info->id, info->name});

    return choices;
}

std::vector<IdChoiceParam::Choice> getPaletteChoices()
{
    auto choices = std::vector<IdChoiceParam::Choice> {};

    for (auto& palette: getPalettes())
        choices.push_back({palette.id, palette.name});

    return choices;
}
} // namespace

VisualizerParams::VisualizerParams()
    : scene("scene", "Scene", getSceneChoices())
    , palette("palette", "Palette", getPaletteChoices())
    , look("look", "Look", Look::getControls())
    , analysis("analysis", "Analysis", Analysis::getControls())
{
    add(scene, palette, look.getParams(), analysis.getParams());

    for (auto* info: getScenes())
        add(sceneControls.emplace_back(info->id, info->name, info->controls)
                .getParams());
}

const SceneInfo& VisualizerParams::getScene() const
{
    return *getScenes()[static_cast<std::size_t>(scene.getIndex())];
}

const Palette& VisualizerParams::getPalette() const
{
    return getPalettes()[static_cast<std::size_t>(palette.getIndex())];
}

ControlParams& VisualizerParams::getSceneControls()
{
    return sceneControls[static_cast<std::size_t>(scene.getIndex())];
}

} // namespace ShaderVST

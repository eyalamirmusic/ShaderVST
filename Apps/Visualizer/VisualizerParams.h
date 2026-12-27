#pragma once

#include "ControlParam.h"

#include <ShaderVST/Scenes/Registry.h>

namespace ShaderVST
{

// Every parameter, made from the registry of scenes and the shared controls: "scene",
// "palette", "look.<id>", "analysis.<id>" and "<scene id>.<id>". Host ids are hashes of
// these. Sessions save the scene by id, but hosts automate it by its place in the
// registry, so scenes must keep their order after a release.
struct VisualizerParams : MakeASound::ParameterGroup
{
    VisualizerParams();

    const SceneInfo& getScene() const;
    const Palette& getPalette() const;

    // The current scene's.
    ControlParams& getSceneControls();

    IdChoiceParam scene;
    IdChoiceParam palette;
    ControlParams look;
    ControlParams analysis;

    // In the order of the registry.
    std::deque<ControlParams> sceneControls;
};

} // namespace ShaderVST

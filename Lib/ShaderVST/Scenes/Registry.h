#pragma once

#include <ShaderVST/Render/Scene.h>

namespace ShaderVST
{

// Every visualization, in the order of SceneList.inc. Static, and never empty.
std::span<const SceneInfo* const> getScenes();

// Null for an unknown id.
const SceneInfo* findScene(std::string_view id);

} // namespace ShaderVST

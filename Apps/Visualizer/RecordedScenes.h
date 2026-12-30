#pragma once

#include <ShaderVST/Render/Scene.h>

#include <eacp/Core/Utils/FilePath.h>

#include <string>
#include <vector>

namespace ShaderVST
{

using SceneInfos = std::vector<const SceneInfo*>;

// Those that a recording shows, in the order of the registry, or all there are if it
// cannot be read. Any thread, but it goes through the whole file.
SceneInfos findRecordedScenes(const eacp::FilePath& recording);

bool canAnyBeTransparent(const SceneInfos& scenes);

// What a transparent background does to these, for the user. The first is the best and
// the last the shortest.
std::vector<std::string> describeTransparency(const SceneInfos& scenes);

} // namespace ShaderVST

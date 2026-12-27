#pragma once

#include <EACPModels/Import/GltfImporter.h>

#include <string>

namespace ShaderVST
{

// Imports a .glb embedded in the binary, by its file name. Uses no GPU, so it
// may run on any thread; it takes a good part of a second.
EACPModels::ImportResult importStageModel(const std::string& fileName);

} // namespace ShaderVST

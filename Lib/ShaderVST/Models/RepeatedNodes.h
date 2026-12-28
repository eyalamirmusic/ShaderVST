#pragma once

#include <EACPModels/Model/Model.h>

namespace ShaderVST
{

// The nodes that share a mesh often enough for ModelStage to draw them as its
// instances, a list for each such mesh.
EACPModels::Vector<EACPModels::Vector<int>>
    findRepeatedNodes(const EACPModels::Model& model);

} // namespace ShaderVST

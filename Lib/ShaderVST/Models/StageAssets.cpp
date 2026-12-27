#include "StageAssets.h"

#include <EACPModels/Files/BundledAssets.h>

namespace ShaderVST
{

EACPModels::ImportResult importStageModel(const std::string& fileName)
{
    return EACPModels::importBundledGltf(fileName);
}

} // namespace ShaderVST

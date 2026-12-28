#pragma once

#include "StageLook.h"

#include <EACPModels/Model/Model.h>
#include <EACPModelsRender/Shaders/ShaderFeatures.h>

#include <string>

// For the EACP_SHADER_SET() of a scene with a model. D3D12 has a shader for each
// variant of eacpmodels' PbrShader, and one that no set lists compiles at run time.
// Nothing here uses the GPU, which the build's shader tool may not have.
namespace ShaderVST
{

// As importStageModel(), but throws, so that a missing model fails the build.
EACPModels::Model requireStageModel(const std::string& fileName);

// The part of eacpmodels' pbrFeaturesFor() that the material decides.
EACPModels::Render::PbrFeatures
    getMaterialFeatures(const EACPModels::Model& model,
                        const EACPModels::Material& material);

// The variants a ModelStage can draw the model with in this look, while it loads as
// well, without those that eacpmodels precompiles itself.
EACPModels::Vector<eacp::GPU::OverrideValues>
    findStageVariants(const EACPModels::Model& model, const StageLook& look);

} // namespace ShaderVST

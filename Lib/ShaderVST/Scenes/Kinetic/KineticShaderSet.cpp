#include "BallShaders.h"

#include <ShaderVST/Models/StageVariants.h>

#include <EACPModelsRender/Shaders/PbrShader.h>
#include <eacp/GPU/Codegen/ShaderSets.h>

using namespace ShaderVST;
using EACPModels::Render::PbrShader;

EACP_SHADER_SET()
{
    visit<Kinetic::PictureShader, Kinetic::BallShader, Kinetic::WireShader>();

    auto hall = requireStageModel("Kinetic.glb");
    auto look = makeKineticLook(StageQuality::High);
    visitWithOverrides<PbrShader>(findStageVariants(hall, look));
}

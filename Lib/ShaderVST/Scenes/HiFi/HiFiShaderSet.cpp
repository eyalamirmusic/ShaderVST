#include "HiFiPicture.h"

#include <ShaderVST/Models/StageVariants.h>

#include <EACPModelsRender/Shaders/PbrShader.h>
#include <eacp/GPU/Codegen/ShaderSets.h>

using namespace ShaderVST;
using EACPModels::Render::PbrShader;

EACP_SHADER_SET()
{
    visit<HiFi::PictureShader>();

    auto model = requireStageModel("HiFi.glb");

    for (auto canTraceRays: {false, true})
    {
        auto look = makeHiFiLook(StageQuality::High, canTraceRays);
        visitWithOverrides<PbrShader>(findStageVariants(model, look));
    }
}

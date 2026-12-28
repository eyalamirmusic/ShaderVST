#include "AlleyModel.h"
#include "AlleyPicture.h"
#include "RainShaders.h"

#include <ShaderVST/Models/StageVariants.h>

#include <EACPModelsRender/Shaders/PbrShader.h>
#include <eacp/GPU/Codegen/ShaderSets.h>

using namespace ShaderVST;
using EACPModels::Render::PbrShader;

EACP_SHADER_SET()
{
    visit<NeonAlley::PictureShader, NeonAlley::FallingRain, NeonAlley::RainRings>();

    auto model = requireStageModel("NeonAlley.glb");

    // As the scene pairs them.
    for (auto canTraceRays: {false, true})
    {
        auto puddles = canTraceRays ? NeonAlley::Puddles::Reflective
                                    : NeonAlley::Puddles::Mirrored;
        auto alley = NeonAlley::makeAlley(model, puddles);
        auto look = makeNeonAlleyLook(StageQuality::High, canTraceRays);
        visitWithOverrides<PbrShader>(findStageVariants(alley.model, look));
    }
}

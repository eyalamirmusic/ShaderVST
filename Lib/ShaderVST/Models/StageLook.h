#pragma once

#include <EACPModels/Lighting/HdrImage.h>
#include <EACPModelsRender/Renderer.h>

#include <optional>
#include <string>

namespace ShaderVST
{

enum class StageQuality
{
    // Shadow maps and a reflection probe.
    Low,
    // Ray-traced reflections, shadows, occlusion and bounced light where the
    // GPU traces rays in hardware; elsewhere Low with finer shadow maps.
    High
};

// How a scene is lit and drawn.
struct StageLook
{
    EACPModels::HdrImage environment;
    EACPModels::Render::RenderOptions options;
    std::optional<EACPModels::Render::ReflectionProbeSettings> reflectionProbe;

    // Drawn from behind as well; read when the stage is made.
    EACPModels::Vector<std::string> twoSidedMaterials;

    // What the cameras orbit.
    EACPModels::Vec3 focus;
};

bool canTraceStageRays();

StageLook makeHiFiLook(StageQuality quality,
                       bool canTraceRays = canTraceStageRays());
StageLook makeKineticLook(StageQuality quality);
StageLook makeNeonAlleyLook(StageQuality quality,
                            bool canTraceRays = canTraceStageRays());

} // namespace ShaderVST

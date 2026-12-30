#include "InkKernels.h"
#include "InkShader.h"

#include <eacp/GPU/Codegen/ShaderSets.h>

using namespace ShaderVST;

EACP_SHADER_SET()
{
    visit<Ink::StartDyeKernel,
          Ink::ClearKernel,
          Ink::AdvectVelocityKernel,
          Ink::CurlKernel,
          Ink::PressureKernel,
          Ink::ProjectKernel,
          Ink::AdvectDyeKernel>();
    visit<Ink::ForceKernel>(rendererAnalyzerOptions.numBands);
    visit<Ink::DivergenceKernel>(rendererAnalyzerOptions.numBands);
    visit<Ink::EmissionKernel>(rendererAnalyzerOptions.numBands);

    for (auto isClear: {false, true})
        visit<Ink::InkShader>(isClear);
}

#include "TubeShaders.h"

#include <ShaderVST/Render/Analyzer.h>

#include <eacp/GPU/Codegen/ShaderSets.h>

using namespace ShaderVST;
using namespace ShaderVST::Oscilloscope;

EACP_SHADER_SET()
{
    constexpr auto numSamples = rendererAnalyzerOptions.fftSize;

    visit<SmoothKernel>(numSamples);
    visit<SummaryKernel>(numSamples);
    visit<TraceKernel>(numSamples);
    visit<TriggerKernel, StateKernel, ReferenceKernel>();
    visit<BeamShader, PhosphorShader>();

    for (auto isClear: {false, true})
        visit<GlassShader>(isClear);
}

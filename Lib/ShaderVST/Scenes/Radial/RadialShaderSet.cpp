#include "RadialShaders.h"

#include <eacp/GPU/Codegen/ShaderSets.h>

using namespace ShaderVST;

EACP_SHADER_SET()
{
    constexpr auto& options = rendererAnalyzerOptions;

    visit<Radial::KnotsKernel>(options.numBands, options.numHistoryRows);
    visit<Radial::TriggerKernel, Radial::WavesKernel, Radial::HeartShader>();
    visit<Radial::ContourKernel>(options.fftSize);
    visit<Radial::BackdropShader>(options.numHistoryRows);
    visit<Radial::CrownShader>(options.numBands);
}

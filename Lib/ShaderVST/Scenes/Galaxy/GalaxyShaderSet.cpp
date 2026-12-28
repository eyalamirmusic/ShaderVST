#include "GalaxyShaders.h"

#include <eacp/GPU/Codegen/ShaderSets.h>

using namespace ShaderVST;

EACP_SHADER_SET()
{
    visit<Galaxy::FieldKernel, Galaxy::WaveKernel, Galaxy::StarShader>();
    visit<Galaxy::StarKernel>(rendererAnalyzerOptions.numBands);
    visit<Galaxy::GasShader>(rendererAnalyzerOptions.numBands);
}

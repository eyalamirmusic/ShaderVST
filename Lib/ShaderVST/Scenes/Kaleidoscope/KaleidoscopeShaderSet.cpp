#include "KaleidoscopeShaders.h"

#include <eacp/GPU/Codegen/ShaderSets.h>

using namespace ShaderVST;

EACP_SHADER_SET()
{
    visit<Kaleidoscope::MotionKernel, Kaleidoscope::KaleidoscopeShader>();
    visit<Kaleidoscope::ToneKernel>(rendererAnalyzerOptions.numBands);
}

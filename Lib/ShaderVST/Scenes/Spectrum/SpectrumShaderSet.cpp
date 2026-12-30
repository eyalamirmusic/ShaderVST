#include "SpectrumShader.h"

#include <ShaderVST/Render/Analyzer.h>

#include <eacp/GPU/Codegen/ShaderSets.h>

using namespace ShaderVST;

EACP_SHADER_SET()
{
    for (auto withoutBackdrop: {false, true})
        visit<Spectrum::SpectrumShader>(rendererAnalyzerOptions.numBands,
                                        withoutBackdrop);
}

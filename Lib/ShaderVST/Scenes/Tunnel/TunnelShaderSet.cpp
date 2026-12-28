#include "TunnelShader.h"

#include <eacp/GPU/Codegen/ShaderSets.h>

using namespace ShaderVST;

EACP_SHADER_SET()
{
    visit<TunnelDetail::PanelKernel>(rendererAnalyzerOptions.numBands,
                                     rendererAnalyzerOptions.numHistoryRows);
    visit<TunnelDetail::RingKernel, TunnelDetail::TunnelShader>();
}

#pragma once

#include <eacp/GPUWidgets/Path/BackdropKernels.h>
#include <eacp/GPUWidgets/Path/BinKernels.h>
#include <eacp/GPUWidgets/Path/PrefixSumKernels.h>
#include <eacp/Text/Text.h>
#include <eacp/UI/UI.h>

namespace ShaderVST
{

// The shaders that eacp's ComponentHost draws the editor's controls with: those of its
// ComponentHostShaders.cpp, then the kernels its CoverageAtlas fills paths with, which
// that list leaves out.
inline void forEachEditorShaderGraph(const eacp::GPU::ShaderGraphVisitor& visitGraph)
{
    using namespace eacp;

    UI::ShapeBatch::forEachShaderGraph(visitGraph);
    UI::MeshBatch::forEachShaderGraph(visitGraph);
    UI::ImageBatch::forEachShaderGraph(visitGraph);
    UI::LayerRenderer::forEachShaderGraph(visitGraph);
    Text::GlyphRenderer::forEachShaderGraph(visitGraph);

    visitGraph(GPUWidgets::ClearKernel {}.graph());
    visitGraph(GPUWidgets::BinKernel {}.graph());
    visitGraph(GPUWidgets::BackdropScanKernel {}.graph());
    visitGraph(GPUWidgets::ScanBlockKernel {}.graph());
    visitGraph(GPUWidgets::ScanAddKernel {}.graph());
    visitGraph(GPUWidgets::CoverageKernel {}.graph());
}

} // namespace ShaderVST

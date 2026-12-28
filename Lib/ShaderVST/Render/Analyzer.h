#pragma once

#include <ShaderVST/Analysis/Analysis.h>

// The one place that names the spectrum analyzer. Everything else uses the aliases.
namespace ShaderVST
{

using Analyzer = GPUSpectrumAnalyzer;
using AnalyzerOptions = GPUSpectrumOptions;

// What Renderer makes its analyzer with. A shader set builds its scene's shaders from
// the same counts, or they would not be the ones that are drawn.
inline constexpr auto rendererAnalyzerOptions =
    AnalyzerOptions {.minFrequency = 30.0, .maxFrequency = 16000.0};

} // namespace ShaderVST

#include "GPUSpectrumKernels.h"

#include <MakeASound/GPU/GPUFFTKernels.h>

#include <eacp/GPU/Codegen/ShaderSets.h>

EACP_SHADER_SET()
{
    using namespace ShaderVST::Detail;

    visit<GPUSpectrumWindowKernel,
          GPUSpectrumWaveformKernel,
          GPUSpectrumTargetsKernel,
          GPUSpectrumLevelsKernel,
          GPUSpectrumHistoryKernel,
          GPUSpectrumEnergiesKernel,
          GPUSpectrumFluxKernel,
          GPUSpectrumOnsetKernel>();
}

EACP_SHADER_SET()
{
    using namespace MakeASound::Detail;

    visit<GPUFFTFirstRadix2Kernel,
          GPUFFTFirstRadix4Kernel,
          GPUFFTRadix4Kernel,
          GPUFFTRealBinsKernel>();
}

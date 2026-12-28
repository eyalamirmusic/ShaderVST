#include "LiquidPicture.h"
#include "LiquidShading.h"

#include <eacp/GPU/Codegen/ShaderSets.h>

using namespace ShaderVST::Liquid;

EACP_SHADER_SET()
{
    visit<MotionKernel, PoolKernel>();
    visit<TileKernel, MarchKernel, BodyKernel, BackgroundKernel>();
    visit<EnlargeKernel, SmoothingShader>();
}

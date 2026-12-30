#include "LiquidPicture.h"
#include "LiquidShading.h"

#include <eacp/GPU/Codegen/ShaderSets.h>

using namespace ShaderVST::Liquid;

EACP_SHADER_SET()
{
    visit<MotionKernel, PoolKernel>();
    visit<TileKernel, MarchKernel, BackgroundKernel>();

    for (auto withoutBackdrop: {false, true})
    {
        visit<BodyKernel>(withoutBackdrop);
        visit<EnlargeKernel>(withoutBackdrop);
        visit<SmoothingShader>(withoutBackdrop);
    }
}

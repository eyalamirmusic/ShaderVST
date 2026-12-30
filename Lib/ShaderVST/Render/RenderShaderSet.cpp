#include "PostProcessShaders.h"

#include <eacp/GPU/Codegen/ShaderSets.h>

using namespace ShaderVST::Detail;

EACP_SHADER_SET()
{
    visit<BloomShrinkShader, BloomSpreadShader>();

    for (auto transparent: {false, true})
        visit<CompositeShader>(transparent);
}

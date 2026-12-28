#include "EditorShaders.h"

#include <eacp/GPU/Codegen/ShaderSets.h>

EACP_SHADER_SET()
{
    ShaderVST::forEachEditorShaderGraph(visitor());
}

#include "ShaderLoads.h"

#include <eacp/GPU/Shader/ShaderCompilation.h>

namespace ShaderVST
{
using namespace eacp::GPU;

ShaderLoads::ShaderLoads()
{
    auto record = [this](const ShaderCompilation& compilation)
    {
        printShaderCompilationDiagnostics(compilation);

        auto lock = std::scoped_lock {mutex};
        auto& names = compilation.isPrecompiled ? precompiled : compiledFromSource;
        names.insert(compilation.shaderName);
    };

    setShaderCompilationHandler(record);
}

ShaderLoads::~ShaderLoads()
{
    setShaderCompilationHandler({});
}

std::set<std::string> ShaderLoads::getPrecompiled() const
{
    auto lock = std::scoped_lock {mutex};
    return precompiled;
}

std::set<std::string> ShaderLoads::getCompiledFromSource() const
{
    auto lock = std::scoped_lock {mutex};
    return compiledFromSource;
}

} // namespace ShaderVST

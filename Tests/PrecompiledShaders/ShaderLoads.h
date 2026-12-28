#pragma once

#include <mutex>
#include <set>
#include <string>

namespace ShaderVST
{

// Every shader that eacp loads or compiles while this lives, on any thread. The device
// keeps each one, so of two that need the same shader only the first is seen to load it.
// One at a time: it replaces the process's handler.
class ShaderLoads
{
public:
    ShaderLoads();
    ~ShaderLoads();

    ShaderLoads(const ShaderLoads&) = delete;
    ShaderLoads& operator=(const ShaderLoads&) = delete;

    std::set<std::string> getPrecompiled() const;
    std::set<std::string> getCompiledFromSource() const;

private:
    mutable std::mutex mutex;
    std::set<std::string> precompiled;
    std::set<std::string> compiledFromSource;
};

} // namespace ShaderVST

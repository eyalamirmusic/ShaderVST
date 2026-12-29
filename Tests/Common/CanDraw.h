#pragma once

#include <eacp/GPU/Device/Device.h>

namespace ShaderVST
{

inline bool canDraw()
{
    auto& device = eacp::GPU::Device::shared();
    return device.isValid() && device.supportsReadback();
}

} // namespace ShaderVST

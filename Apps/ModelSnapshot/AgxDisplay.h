#pragma once

#include <eacp/GPU/GPU.h>
#include <eacp/Graphics/Graphics.h>

namespace ShaderVST
{

// Reads an RGBA16Float texture of linear light back and maps it as Blender's
// AgX view with its Medium High Contrast look, close to what the assets'
// previews were rendered with.
eacp::Graphics::Image developWithAgx(const eacp::GPU::Texture& light);

} // namespace ShaderVST

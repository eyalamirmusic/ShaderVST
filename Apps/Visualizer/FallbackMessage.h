#pragma once

#include <MakeASound/Common/Common.h>

#include <eacp/Graphics/View/View.h>

namespace ShaderVST
{

// What the editor shows without a GPU. Blank where the platform has no 2D drawing of its
// own, since only a GPU view reaches the window there.
MakeASound::OwningPointer<eacp::Graphics::View> makeFallbackMessage();

} // namespace ShaderVST

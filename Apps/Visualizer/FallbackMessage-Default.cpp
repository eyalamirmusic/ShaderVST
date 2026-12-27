#include "FallbackMessage.h"

namespace ShaderVST
{

MakeASound::OwningPointer<eacp::Graphics::View> makeFallbackMessage()
{
    return EA::makeOwned<eacp::Graphics::View>();
}

} // namespace ShaderVST

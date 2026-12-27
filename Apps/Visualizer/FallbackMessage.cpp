#include "FallbackMessage.h"

#include <eacp/Graphics/Graphics.h>

namespace ShaderVST
{
namespace
{
using namespace eacp::Graphics;

struct FallbackMessage final : View
{
    void paint(Context& context) override
    {
        auto bounds = getLocalBounds();
        context.setColor(Color {0.03f, 0.03f, 0.05f});
        context.fillRect(bounds);
        context.setColor(Color::white(0.6f));
        context.drawText("ShaderVST needs a GPU, and none is available. "
                         "The audio is not affected.",
                         {16.f, bounds.h * 0.5f},
                         font);
    }

    Font font {FontOptions {}.withSize(14.f)};
};
} // namespace

MakeASound::OwningPointer<View> makeFallbackMessage()
{
    return EA::makeOwned<FallbackMessage>();
}

} // namespace ShaderVST

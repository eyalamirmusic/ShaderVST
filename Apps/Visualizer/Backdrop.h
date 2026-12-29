#pragma once

#include <eacp/UI/UI.h>

namespace ShaderVST
{

// What is behind the controls, for them to read over any picture.
inline void paintBackdrop(eacp::UI::Graphics& g,
                          const eacp::UI::Component& component)
{
    constexpr auto cornerRadius = 10.f;
    constexpr auto fill = eacp::Graphics::Color {0.045f, 0.048f, 0.06f, 0.84f};

    auto area = component.getLocalBounds();
    g.setColour(fill);
    g.fillRoundedRect(area, cornerRadius);
    g.setColour(component.getHostTheme().get(eacp::UI::ThemeKeys::outline));
    g.drawRoundedRect(area, cornerRadius);
}

} // namespace ShaderVST

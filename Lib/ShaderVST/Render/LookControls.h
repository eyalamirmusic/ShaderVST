#pragma once

#include <ShaderVST/Controls/ControlValues.h>

// The controls every visualization shares, applied after it is drawn.
namespace ShaderVST::Look
{

inline constexpr auto bloom = Control::percent("bloom", "Bloom", 1.f, 3.f);
inline constexpr auto threshold =
    Control::slider("bloomThreshold", "Bloom Threshold", 0.f, 3.f, 0.55f);
inline constexpr auto exposure =
    Control::slider("exposure", "Exposure", -3.f, 3.f, 0.f)
        .withUnit(" EV")
        .withDecimals(1);
inline constexpr auto vignette = Control::percent("vignette", "Vignette", 0.45f);
inline constexpr auto grain = Control::percent("grain", "Grain", 0.1f);

std::span<const Control> getControls() noexcept;

} // namespace ShaderVST::Look

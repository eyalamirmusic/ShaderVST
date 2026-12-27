#pragma once

#include <ShaderVST/Controls/ControlValues.h>

// The controls of the sound analysis, which every visualization shares.
namespace ShaderVST::Analysis
{

// Also makes the waveforms and the loudness larger.
inline constexpr auto sensitivity =
    Control::slider("sensitivity", "Sensitivity", -24.f, 24.f, 0.f)
        .withUnit(" dB")
        .withDecimals(1);

// Time constants.
inline constexpr auto attack = Control::slider("attack", "Attack", 0.f, 200.f, 10.f)
                                   .withSkew(2.f)
                                   .withUnit(" ms")
                                   .withDecimals(0);
inline constexpr auto release =
    Control::slider("release", "Release", 20.f, 2000.f, 220.f)
        .withSkew(2.f)
        .withUnit(" ms")
        .withDecimals(0);

inline constexpr auto tilt = Control::slider("tilt", "Tilt", 0.f, 9.f, 4.f)
                                 .withUnit(" dB/oct")
                                 .withDecimals(1);

// Downwards from a fixed level.
inline constexpr auto range = Control::slider("range", "Range", 24.f, 96.f, 60.f)
                                  .withUnit(" dB")
                                  .withDecimals(0);
inline constexpr auto peakHold =
    Control::slider("peakHold", "Peak Hold", 0.f, 4.f, 0.5f)
        .withSkew(2.f)
        .withUnit(" s");

std::span<const Control> getControls() noexcept;

} // namespace ShaderVST::Analysis

#pragma once

#include <ShaderVST/Models/ModelStage.h>

#include <array>
#include <string>

namespace ShaderVST::NeonAlley
{

inline constexpr auto numSigns = 16;
inline constexpr auto numLights = 8;
inline constexpr auto numWindows = 6;

// The signs' strength relative to their halos, as exported.
inline constexpr auto haloShare = 0.027f;

// Added to the names of the nodes that stand upside down under the ground.
inline constexpr auto mirrored = "_Mirrored";

// Two cameras in one place that look along -Z: blending from one to the other gives
// any field of view between these, in radians.
inline constexpr auto narrowCamera = "Viewer_Narrow";
inline constexpr auto wideCamera = "Viewer_Wide";
inline constexpr auto narrowestView = 0.2f;
inline constexpr auto widestView = 2.4f;

std::string numbered(const std::string& name, int index);

struct Alley
{
    EACPModels::Model model;

    // The signs' own colours. They and the lights are white in the model, so that a
    // tint can be any colour.
    std::array<EACPModels::Vec3, numSigns> signColours;
};

enum class Puddles
{
    // For ray tracing.
    Reflective,
    // Windows onto a copy of the alley upside down below them: exact reflections
    // from any view, without ray tracing.
    Mirrored
};

// Changes only the model, so it may run on any thread.
Alley makeAlley(EACPModels::Model model, Puddles puddles);

} // namespace ShaderVST::NeonAlley

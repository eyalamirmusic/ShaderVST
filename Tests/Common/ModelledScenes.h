#pragma once

#include <eacp/Core/Utils/Environment.h>

#include <algorithm>
#include <array>
#include <iostream>
#include <string_view>

namespace ShaderVST
{

// By scene id. On a software renderer each takes minutes to compile and draw.
inline constexpr auto modelledScenes =
    std::array<std::string_view, 3> {"hifi", "neon-alley", "kinetic"};

inline bool isModelled(std::string_view sceneId)
{
    return std::ranges::find(modelledScenes, sceneId) != modelledScenes.end();
}

// With SHADERVST_SKIP_MODELLED_SCENES=1, for a machine without a GPU. Prints what is
// left out.
inline bool leavesOut(std::string_view what)
{
    static const auto skips = eacp::getEnvFlag("SHADERVST_SKIP_MODELLED_SCENES");

    if (skips)
        std::cout << "  LEFT OUT  " << what
                  << " (SHADERVST_SKIP_MODELLED_SCENES is set)" << std::endl;

    return skips;
}

} // namespace ShaderVST

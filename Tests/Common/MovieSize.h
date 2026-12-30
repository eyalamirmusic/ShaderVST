#pragma once

#include "ModelledScenes.h"

#include <Visualizer/PerformancePicture.h>

namespace ShaderVST
{

inline constexpr auto smallMovie = MovieFormat {.width = 480, .height = 270};

// What a user gets, but small on a software renderer, where a second of full size takes
// a minute to draw.
inline MovieFormat getMovieFormat()
{
    static const auto isSmall =
        leavesOut("movies at full size, which are small instead");
    return isSmall ? smallMovie : MovieFormat {};
}

} // namespace ShaderVST

#pragma once

namespace ShaderVST
{

// What becomes of a scene when its background is removed.
enum class Transparency
{
    // It has no background to remove: the picture stays as it is, and opaque.
    None,

    // All it draws is light. The alpha follows the brightness, and the alpha that the
    // scene writes is ignored.
    Light,

    // It also draws surfaces, which hide what is behind them however dark they are.
    // The scene's alpha is how much they hide, from 0 to 1, with their colour
    // multiplied by it. Light, such as the bloom, still adds alpha of its own.
    Coverage
};

} // namespace ShaderVST

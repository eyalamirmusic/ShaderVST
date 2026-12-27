#include "LookControls.h"

namespace ShaderVST::Look
{

std::span<const Control> getControls() noexcept
{
    static constexpr Control controls[] = {
        bloom, threshold, exposure, vignette, grain};

    return controls;
}

} // namespace ShaderVST::Look

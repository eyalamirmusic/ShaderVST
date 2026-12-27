#include "AnalysisControls.h"

namespace ShaderVST::Analysis
{

std::span<const Control> getControls() noexcept
{
    static constexpr Control controls[] = {
        sensitivity, attack, release, tilt, range, peakHold};

    return controls;
}

} // namespace ShaderVST::Analysis

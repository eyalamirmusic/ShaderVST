#pragma once

#include "VisualizerParams.h"

#include <ShaderVST/Performance/ControlSource.h>

namespace ShaderVST
{

// Every parameter, for recording a performance and for bringing one back. The
// parameters' values are atomic, so any thread may read them.
class RecordedParams final : public ControlSource
{
public:
    // Must outlive this.
    explicit RecordedParams(VisualizerParams& paramsToUse);

    int getNumControls() const override;
    std::string getId(int index) const override;
    float getValue(int index) const noexcept override;
    std::string getText(int index, float value) const override;

    // Ignores unknown ids. A parameter that is not among these, or whose value means
    // nothing to it, gets its default. For parameters of one's own, not for a host's,
    // which this does not tell.
    void apply(const std::vector<RecordedControl>& controls);

private:
    MakeASound::Parameter* find(std::string_view id) const;

    VisualizerParams& params;
    std::vector<MakeASound::Parameter*> all;
};

} // namespace ShaderVST

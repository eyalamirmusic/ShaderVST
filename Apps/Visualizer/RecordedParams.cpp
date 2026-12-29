#include "RecordedParams.h"

#include <algorithm>
#include <cmath>

namespace ShaderVST
{

RecordedParams::RecordedParams(VisualizerParams& paramsToUse)
    : params(paramsToUse)
    , all {&params.scene, &params.palette}
{
    auto add = [this](ControlParams& controls)
    {
        for (auto& param: controls.getParams())
            all.push_back(&param);
    };

    add(params.look);
    add(params.analysis);

    for (auto& controls: params.sceneControls)
        add(controls);
}

int RecordedParams::getNumControls() const
{
    return static_cast<int>(all.size());
}

std::string RecordedParams::getId(int index) const
{
    return all[static_cast<std::size_t>(index)]->id();
}

float RecordedParams::getValue(int index) const noexcept
{
    return all[static_cast<std::size_t>(index)]->getValue();
}

std::string RecordedParams::getText(int index, float value) const
{
    auto* param = all[static_cast<std::size_t>(index)];

    for (auto* choice: {&params.scene, &params.palette})
        if (param == choice)
            return choice->getChoiceId(static_cast<int>(value));

    auto isChoice = param->stateFormat() == MakeASound::Parameter::StateFormat::Text;
    return isChoice ? param->valueToText(value) : std::string {};
}

void RecordedParams::apply(const std::vector<RecordedControl>& controls)
{
    for (auto* param: all)
        param->setValue(param->defaultValue());

    for (auto& control: controls)
    {
        auto* param = find(control.id);

        if (param == nullptr)
            continue;

        if (!control.text.empty())
            param->fromStateText(control.text);
        else if (std::isfinite(control.value))
            param->setValue(
                std::clamp(control.value, param->minValue(), param->maxValue()));
    }
}

MakeASound::Parameter* RecordedParams::find(std::string_view id) const
{
    auto found = std::ranges::find_if(
        all, [id](const MakeASound::Parameter* param) { return param->id() == id; });
    return found == all.end() ? nullptr : *found;
}

} // namespace ShaderVST

#include "ControlValues.h"

#include <cassert>
#include <cmath>

namespace ShaderVST
{

int findControl(std::span<const Control> controls, std::string_view id) noexcept
{
    for (auto index = std::size_t {0}; index < controls.size(); ++index)
        if (controls[index].id == id)
            return static_cast<int>(index);

    return -1;
}

ControlValues::ControlValues(std::span<const Control> controlsToUse,
                             std::span<const float> valuesToUse) noexcept
    : controls(controlsToUse)
    , values(valuesToUse)
{
}

float ControlValues::getFloat(const Control& control) const noexcept
{
    auto index = findControl(controls, control.id);
    assert(index >= 0 && "The control is not in the scene's list");

    if (index < 0 || static_cast<std::size_t>(index) >= values.size())
        return control.defaultValue;

    return control.clamp(values[static_cast<std::size_t>(index)]);
}

int ControlValues::getInt(const Control& control) const noexcept
{
    return static_cast<int>(std::lround(getFloat(control)));
}

bool ControlValues::getBool(const Control& control) const noexcept
{
    return getFloat(control) > 0.5f;
}

float ControlValues::getSwitch(const Control& control) const noexcept
{
    return getBool(control) ? 1.f : 0.f;
}

ControlState::ControlState(std::span<const Control> controlsToUse)
    : controls(controlsToUse)
{
    reset();
}

bool ControlState::set(std::string_view id, float value)
{
    auto index = findControl(controls, id);

    if (index < 0)
        return false;

    auto position = static_cast<std::size_t>(index);
    values[position] = controls[position].clamp(value);
    return true;
}

bool ControlState::setText(std::string_view id, const std::string& text)
{
    auto index = findControl(controls, id);

    if (index < 0)
        return false;

    auto value = controls[static_cast<std::size_t>(index)].parse(text);
    return value && set(id, *value);
}

void ControlState::reset()
{
    values.clear();

    for (auto& control: controls)
        values.push_back(control.defaultValue);
}

} // namespace ShaderVST

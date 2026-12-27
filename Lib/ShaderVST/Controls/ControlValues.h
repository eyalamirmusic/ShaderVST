#pragma once

#include "Control.h"

#include <vector>

namespace ShaderVST
{

// The index of a control in its list, or -1.
int findControl(std::span<const Control> controls, std::string_view id) noexcept;

// A list of controls with their current values, one float each in the same order.
// Views both. Every read is clamped; a missing value reads as the default.
class ControlValues
{
public:
    ControlValues() = default;
    ControlValues(std::span<const Control> controlsToUse,
                  std::span<const float> valuesToUse) noexcept;

    float getFloat(const Control& control) const noexcept;
    int getInt(const Control& control) const noexcept;
    bool getBool(const Control& control) const noexcept;

    // 0 or 1, for a shader's uniform.
    float getSwitch(const Control& control) const noexcept;

    // An enum whose values are in the order of the control's choices.
    template <typename Enum>
    Enum getChoice(const Control& control) const noexcept
    {
        return static_cast<Enum>(getInt(control));
    }

    std::span<const Control> getControls() const noexcept { return controls; }

private:
    std::span<const Control> controls;
    std::span<const float> values;
};

// Owns the values of a list of controls, starting at the defaults.
class ControlState
{
public:
    explicit ControlState(std::span<const Control> controlsToUse);

    // Clamps. False for an unknown id.
    bool set(std::string_view id, float value);

    // False for an unknown id, or text the control cannot read.
    bool setText(std::string_view id, const std::string& text);

    void reset();

    std::span<const Control> getControls() const noexcept { return controls; }
    std::span<const float> getValues() const noexcept { return values; }

private:
    std::span<const Control> controls;
    std::vector<float> values;
};

} // namespace ShaderVST

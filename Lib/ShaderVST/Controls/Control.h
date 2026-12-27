#pragma once

#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace ShaderVST
{

enum class ControlKind
{
    Continuous,
    Toggle,
    Choice
};

enum class ControlFormat
{
    Number,

    // 1 reads "100%".
    Percent
};

// One knob of a visualization or of the shared look. Its strings and choices must be
// static. The id is saved in sessions: never change or reuse one.
struct Control
{
    static constexpr Control slider(std::string_view id,
                                    std::string_view name,
                                    float min,
                                    float max,
                                    float defaultValue)
    {
        return {.id = id,
                .name = name,
                .min = min,
                .max = max,
                .defaultValue = defaultValue};
    }

    static constexpr Control percent(std::string_view id,
                                     std::string_view name,
                                     float defaultValue,
                                     float max = 1.f)
    {
        auto control = slider(id, name, 0.f, max, defaultValue);
        control.format = ControlFormat::Percent;
        control.decimals = 0;
        return control;
    }

    static constexpr Control integer(std::string_view id,
                                     std::string_view name,
                                     int min,
                                     int max,
                                     int defaultValue)
    {
        auto control = slider(id,
                              name,
                              static_cast<float>(min),
                              static_cast<float>(max),
                              static_cast<float>(defaultValue));
        control.step = 1.f;
        control.decimals = 0;
        return control;
    }

    static constexpr Control
        toggle(std::string_view id, std::string_view name, bool defaultValue)
    {
        auto control = integer(id, name, 0, 1, defaultValue ? 1 : 0);
        control.kind = ControlKind::Toggle;
        return control;
    }

    static constexpr Control choice(std::string_view id,
                                    std::string_view name,
                                    std::span<const std::string_view> choices,
                                    int defaultValue = 0)
    {
        auto control =
            integer(id, name, 0, static_cast<int>(choices.size()) - 1, defaultValue);
        control.kind = ControlKind::Choice;
        control.choices = choices;
        return control;
    }

    constexpr Control withUnit(std::string_view newUnit) const
    {
        auto control = *this;
        control.unit = newUnit;
        return control;
    }

    // Above 1 gives the low values more of the knob's travel.
    constexpr Control withSkew(float newSkew) const
    {
        auto control = *this;
        control.skew = newSkew;
        return control;
    }

    constexpr Control withDecimals(int newDecimals) const
    {
        auto control = *this;
        control.decimals = newDecimals;
        return control;
    }

    // Within the range and on a step. The default for anything not finite.
    float clamp(float value) const noexcept;

    // The knob's position, from 0 to 1.
    float toNormalized(float value) const noexcept;
    float fromNormalized(float position) const noexcept;

    std::string getText(float value) const;

    // A number, with or without the unit, a choice's name, or on and off.
    std::optional<float> parse(const std::string& text) const;

    std::string_view id;
    std::string_view name;
    float min = 0.f;
    float max = 1.f;
    float defaultValue = 0.f;

    // 0 for a continuous range.
    float step = 0.f;
    float skew = 1.f;

    ControlKind kind = ControlKind::Continuous;
    ControlFormat format = ControlFormat::Number;
    int decimals = 2;

    // After the number, with its own leading space if it wants one.
    std::string_view unit = {};
    std::span<const std::string_view> choices = {};
};

} // namespace ShaderVST

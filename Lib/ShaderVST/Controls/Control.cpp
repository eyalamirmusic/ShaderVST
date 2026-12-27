#include "Control.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>

namespace ShaderVST
{
namespace
{
bool isOnlyUnit(const std::string& text, std::string_view unit)
{
    auto withoutSpaces = [](std::string_view source)
    {
        auto result = std::string {source};
        std::erase(result, ' ');
        return result;
    };

    auto rest = withoutSpaces(text);
    return rest.empty() || rest == withoutSpaces(unit);
}
} // namespace

float Control::clamp(float value) const noexcept
{
    if (!std::isfinite(value))
        return defaultValue;

    if (step > 0.f)
        value = min + std::round((value - min) / step) * step;

    return std::clamp(value, min, max);
}

float Control::toNormalized(float value) const noexcept
{
    if (max <= min)
        return 0.f;

    return std::pow((clamp(value) - min) / (max - min), 1.f / skew);
}

float Control::fromNormalized(float position) const noexcept
{
    auto limited = std::clamp(position, 0.f, 1.f);
    return clamp(min + (max - min) * std::pow(limited, skew));
}

std::string Control::getText(float value) const
{
    auto limited = clamp(value);

    if (kind == ControlKind::Toggle)
        return limited > 0.5f ? "On" : "Off";

    if (kind == ControlKind::Choice)
        return choices.empty()
                   ? std::string {}
                   : std::string {choices[static_cast<std::size_t>(limited)]};

    auto isPercent = format == ControlFormat::Percent;
    auto text = std::ostringstream {};
    text.imbue(std::locale::classic());
    text << std::fixed << std::setprecision(decimals)
         << (isPercent ? limited * 100.f : limited) << (isPercent ? "%" : "")
         << unit;
    return text.str();
}

std::optional<float> Control::parse(const std::string& text) const
{
    if (kind == ControlKind::Toggle)
    {
        if (text == "On" || text == "on" || text == "true")
            return 1.f;

        if (text == "Off" || text == "off" || text == "false")
            return 0.f;
    }

    for (auto index = std::size_t {0}; index < choices.size(); ++index)
        if (choices[index] == text)
            return static_cast<float>(index);

    auto stream = std::istringstream {text};
    stream.imbue(std::locale::classic());

    auto number = 0.f;

    if (!(stream >> number))
        return {};

    auto rest = std::string {};
    std::getline(stream, rest);

    if (rest == "%" && format == ControlFormat::Percent)
        return clamp(number / 100.f);

    if (!isOnlyUnit(rest, unit))
        return {};

    return clamp(number);
}

} // namespace ShaderVST

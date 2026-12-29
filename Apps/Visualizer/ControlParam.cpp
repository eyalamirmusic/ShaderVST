#include "ControlParam.h"

#include <algorithm>
#include <cmath>

namespace ShaderVST
{
namespace
{
// Every parameter of the first release has 1. Logic orders an AU's parameters by it.
constexpr auto firstRelease = 1;

std::string join(std::string_view first, char separator, std::string_view second)
{
    auto joined = std::string {first};
    joined += separator;
    joined += second;
    return joined;
}

MakeASound::Vector<std::string>
    getNames(const std::vector<IdChoiceParam::Choice>& choices)
{
    auto names = MakeASound::Vector<std::string> {};

    for (auto& choice: choices)
        names.add(std::string {choice.name});

    return names;
}
} // namespace

ControlParam::ControlParam(std::string_view idPrefix,
                           std::string_view namePrefix,
                           const Control& controlToUse)
    : Parameter(join(namePrefix, ' ', controlToUse.name),
                {.id = join(idPrefix, '.', controlToUse.id),
                 .shortName = controlToUse.name,
                 .versionHint = firstRelease})
    , control(controlToUse)
    , value(controlToUse.defaultValue)
{
}

int ControlParam::numSteps() const noexcept
{
    if (control.step <= 0.f)
        return 0;

    return static_cast<int>(std::lround((control.max - control.min) / control.step));
}

bool ControlParam::isDiscrete() const noexcept
{
    return control.kind != ControlKind::Continuous;
}

bool ControlParam::isBoolean() const noexcept
{
    return control.kind == ControlKind::Toggle;
}

MakeASound::Parameter::Curve ControlParam::curve() const noexcept
{
    return control.skew == 1.f ? Curve::Linear : Curve::Other;
}

float ControlParam::toNormalized(float plain) const noexcept
{
    return control.toNormalized(plain);
}

float ControlParam::toPlain(float normalized) const noexcept
{
    return control.fromNormalized(normalized);
}

void ControlParam::setValue(float plain) noexcept
{
    if (std::isfinite(plain))
        value.store(control.clamp(plain), std::memory_order_relaxed);
}

float ControlParam::getValue() const noexcept
{
    return value.load(std::memory_order_relaxed);
}

std::string ControlParam::valueToText(float plain) const
{
    return control.getText(plain);
}

float ControlParam::textToValue(std::string_view text) const
{
    return control.parse(std::string {text}).value_or(control.defaultValue);
}

MakeASound::Parameter::StateFormat ControlParam::stateFormat() const noexcept
{
    switch (control.kind)
    {
        case ControlKind::Toggle:
            return StateFormat::Bool;
        case ControlKind::Choice:
            return StateFormat::Text;
        case ControlKind::Continuous:
            break;
    }

    return StateFormat::Number;
}

std::string ControlParam::toStateText() const
{
    return control.kind == ControlKind::Choice ? getText()
                                               : Parameter::toStateText();
}

bool ControlParam::fromStateText(std::string_view text)
{
    auto parsed = control.parse(std::string {text});

    if (!parsed)
        return false;

    setValue(*parsed);
    return true;
}

ControlParams::ControlParams(std::string_view idPrefix,
                             std::string_view namePrefix,
                             std::span<const Control> controls)
{
    for (auto& control: controls)
        params.emplace_back(idPrefix, namePrefix, control);
}

void ControlParams::copyValuesTo(std::vector<float>& values) const
{
    values.clear();

    for (auto& param: params)
        values.push_back(param.getValue());
}

IdChoiceParam::IdChoiceParam(std::string_view id,
                             std::string_view name,
                             const std::vector<Choice>& choices)
    : ChoiceParam(
          name, getNames(choices), 0, {.id = id, .versionHint = firstRelease})
{
    for (auto& choice: choices)
        ids.emplace_back(choice.id);
}

const std::string& IdChoiceParam::getChoiceId(int choice) const
{
    return ids[static_cast<std::size_t>(choice)];
}

std::string IdChoiceParam::toStateText() const
{
    return getChoiceId(getIndex());
}

bool IdChoiceParam::fromStateText(std::string_view text)
{
    auto found = std::ranges::find(ids, text);

    if (found == ids.end())
        return false;

    setValue(static_cast<float>(found - ids.begin()));
    return true;
}

} // namespace ShaderVST

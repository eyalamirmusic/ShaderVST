#pragma once

#include <MakeASound/Plugin/MakeASoundPlugin.h>
#include <ShaderVST/Controls/Control.h>

#include <atomic>
#include <deque>
#include <vector>

namespace ShaderVST
{

// A Control as a host parameter. Its values, steps, curve and text are the control's.
class ControlParam final : public MakeASound::Parameter
{
public:
    // The id is "<idPrefix>.<control id>", and the name "<namePrefix> <control name>".
    // The control is static.
    ControlParam(std::string_view idPrefix,
                 std::string_view namePrefix,
                 const Control& controlToUse);

    const Control& getControl() const noexcept { return control; }

    // The value as the knob shows it.
    std::string getText() const { return control.getText(getValue()); }

    float minValue() const noexcept override { return control.min; }
    float maxValue() const noexcept override { return control.max; }
    float defaultValue() const noexcept override { return control.defaultValue; }

    int numSteps() const noexcept override;
    bool isDiscrete() const noexcept override;
    bool isBoolean() const noexcept override;
    Curve curve() const noexcept override;

    float toNormalized(float plain) const noexcept override;
    float toPlain(float normalized) const noexcept override;

    void setValue(float plain) noexcept override;
    float getValue() const noexcept override;

    std::string valueToText(float plain) const override;
    float textToValue(std::string_view text) const override;

    // A choice is saved by its name, so the order of the choices may change.
    StateFormat stateFormat() const noexcept override;
    std::string toStateText() const override;
    bool fromStateText(std::string_view text) override;

private:
    const Control& control;
    std::atomic<float> value;
};

// The parameters of a list of controls, in its order.
class ControlParams
{
public:
    ControlParams(std::string_view idPrefix,
                  std::string_view namePrefix,
                  std::span<const Control> controls);

    std::deque<ControlParam>& getParams() noexcept { return params; }

    // In the order of the controls, for RenderSettings.
    void copyValuesTo(std::vector<float>& values) const;

private:
    // Parameters can neither be copied nor moved.
    std::deque<ControlParam> params;
};

// A choice that is saved by a string id rather than by its name or its place. An
// unknown id loads as the default.
class IdChoiceParam final : public MakeASound::ChoiceParam
{
public:
    struct Choice
    {
        std::string_view id;
        std::string_view name;
    };

    IdChoiceParam(std::string_view id,
                  std::string_view name,
                  const std::vector<Choice>& choices);

    const std::string& getChoiceId(int choice) const;

    std::string toStateText() const override;
    bool fromStateText(std::string_view text) override;

private:
    std::vector<std::string> ids;
};

} // namespace ShaderVST

#pragma once

#include "ArcKnob.h"
#include "ControlParam.h"
#include "ParameterEdits.h"

#include <eacp/UI/UI.h>

#include <optional>

namespace ShaderVST
{

// A control's name over the widget that suits it: a knob with its value, a button for a
// toggle or a list for a choice.
class ControlCell final : public eacp::UI::Component
{
public:
    static constexpr auto height = 76.f;

    // Both outlive the cell.
    ControlCell(ControlParam& paramToUse, ParameterEdits& editsToUse);

    // Ends a drag that was going on.
    ~ControlCell() override;

    float getPreferredWidth() const;
    bool isInUse() const;

    // Shows the parameter's value, which the host may have moved.
    void refresh();

    void paint(eacp::UI::Graphics& g) override;
    void resized() override;

private:
    void addKnob();
    void addToggle();
    void addChoice();

    void showValue(float value);

    ControlParam& param;
    ParameterEdits& edits;

    std::optional<ArcKnob> knob;
    std::optional<eacp::UI::Button> toggle;
    std::optional<eacp::UI::ComboBox> choice;

    std::optional<float> shownValue;
    bool dragging = false;
};

// The cells of a list of controls, in rows as wide as fit.
class ControlGrid final : public eacp::UI::Component
{
public:
    explicit ControlGrid(ParameterEdits& editsToUse);

    // The controls outlive the grid.
    void show(ControlParams& controls);

    float getHeightFor(float width) const;
    bool isInUse() const;
    void refresh();

    void resized() override;

private:
    // Without `place` only measures. Returns the height.
    float layOut(float width, bool place) const;

    ParameterEdits& edits;
    std::vector<MakeASound::OwningPointer<ControlCell>> cells;
};

} // namespace ShaderVST

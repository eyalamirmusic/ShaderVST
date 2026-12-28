#pragma once

#include <eacp/UI/UI.h>

#include <functional>
#include <optional>

namespace ShaderVST
{

// eacp's Knob without its thumb, which that one always draws: an arc filled up to the
// value. Turned by dragging vertically; a double click resets it.
class ArcKnob final : public eacp::UI::Component
{
public:
    ArcKnob();

    // 0 to 1, clamped.
    void setValue(float newValue, bool notify = false);
    float getValue() const { return value; }

    void setDefaultValue(float newDefault) { defaultValue = newDefault; }
    float getDefaultValue() const { return defaultValue; }

    std::function<void(float)> onValueChange = [](float) {};
    std::function<void()> onDragStart = [] {};
    std::function<void()> onDragEnd = [] {};

    void paint(eacp::UI::Graphics& g) override;
    void resized() override;

    void mouseEnter(const eacp::UI::MouseEvent&) override;
    void mouseExit(const eacp::UI::MouseEvent&) override;
    void mouseDown(const eacp::UI::MouseEvent& event) override;
    void mouseDrag(const eacp::UI::MouseEvent& event) override;
    void mouseUp(const eacp::UI::MouseEvent&) override;

    // Claims a touch moving vertically, even inside a ScrollPanel.
    bool claimsTouchDrag(const eacp::UI::MouseEvent& event) override;
    void mouseCancel(const eacp::UI::MouseEvent& event) override;

private:
    void setArc(eacp::UI::PathShape& shape, float endPosition) const;

    float value = 0.5f;
    float defaultValue = 0.5f;
    std::optional<float> valueAtDragStart;

    eacp::UI::PathShape track {*this};
    eacp::UI::PathShape fill {*this};
};

} // namespace ShaderVST

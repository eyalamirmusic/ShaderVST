#include "ArcKnob.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace ShaderVST
{
using namespace eacp::UI;

namespace
{
// Radians clockwise from straight up.
constexpr auto startAngle = 1.2f * std::numbers::pi_v<float>;
constexpr auto endAngle = 2.8f * std::numbers::pi_v<float>;

constexpr auto widestInset = 10.f;
constexpr auto insetShare = 0.125f;
constexpr auto widestLine = 8.f;
constexpr auto arcFlatness = 0.05f;

constexpr auto dragPointsPerSweep = 200.f;
} // namespace

ArcKnob::ArcKnob()
{
    setInterceptsMouseClicks(true);
    setMouseCursor(eacp::Graphics::MouseCursor::ResizeUpDown);
}

void ArcKnob::setValue(float newValue, bool notify)
{
    auto clamped = std::clamp(newValue, 0.f, 1.f);

    if (clamped == value)
        return;

    value = clamped;
    setArc(fill, value);
    repaint();

    if (notify)
        onValueChange(value);
}

void ArcKnob::setArc(PathShape& shape, float endPosition) const
{
    auto bounds = getLocalBounds();
    auto size = std::min(bounds.w, bounds.h);
    auto outerRadius = size * 0.5f - std::min(widestInset, size * insetShare);

    if (outerRadius <= 0.f || endPosition <= 0.f)
    {
        shape.clear();
        return;
    }

    auto lineWidth = std::min(widestLine, outerRadius * 0.5f);
    auto radius = outerRadius - lineWidth * 0.5f;
    auto centre = bounds.center();

    auto path = eacp::GPUWidgets::Path {};
    path.setFlatness(arcFlatness);
    path.addCentredArc(centre.x,
                       centre.y,
                       radius,
                       radius,
                       0.f,
                       startAngle,
                       std::lerp(startAngle, endAngle, endPosition),
                       true);

    shape.setStroke(path,
                    {.width = lineWidth,
                     .cap = eacp::GPUWidgets::LineCap::Round,
                     .join = eacp::GPUWidgets::LineJoin::Round});
}

void ArcKnob::resized()
{
    setArc(track, 1.f);
    setArc(fill, value);
}

void ArcKnob::paint(Graphics& g)
{
    auto& theme = getHostTheme();

    g.setColour(theme.get(ThemeKeys::outline));
    g.fillPath(track);

    auto isLit = isMouseOver() || valueAtDragStart;
    g.setColour(theme.get(isLit ? ThemeKeys::text : ThemeKeys::accent));
    g.fillPath(fill);
}

void ArcKnob::mouseEnter(const MouseEvent&)
{
    repaint();
}

void ArcKnob::mouseExit(const MouseEvent&)
{
    repaint();
}

void ArcKnob::mouseDown(const MouseEvent& event)
{
    if (event.clickCount >= 2)
    {
        onDragStart();
        setValue(defaultValue, true);
        onDragEnd();
        return;
    }

    valueAtDragStart = value;
    onDragStart();
    repaint();
}

void ArcKnob::mouseDrag(const MouseEvent& event)
{
    if (!valueAtDragStart)
        return;

    auto travel = event.downPosition.y - event.position.y;
    setValue(*valueAtDragStart + travel / dragPointsPerSweep, true);
}

void ArcKnob::mouseUp(const MouseEvent&)
{
    if (!valueAtDragStart)
        return;

    valueAtDragStart.reset();
    onDragEnd();
    repaint();
}

bool ArcKnob::claimsTouchDrag(const MouseEvent& event)
{
    auto movement = event.position - event.downPosition;
    auto along = std::abs(movement.y);

    return valueAtDragStart && along > touchSlop && along >= std::abs(movement.x);
}

void ArcKnob::mouseCancel(const MouseEvent& event)
{
    if (valueAtDragStart)
        setValue(*valueAtDragStart, true);

    mouseUp(event);
}

} // namespace ShaderVST

#include "ControlGrid.h"

#include <algorithm>

namespace ShaderVST
{
using namespace eacp::UI;

namespace
{
constexpr auto labelSize = 11.f;
constexpr auto labelHeight = 16.f;
constexpr auto labelSpacing = 8.f;
constexpr auto narrowestCell = 54.f;
constexpr auto choiceWidth = 100.f;
constexpr auto toggleWidth = 46.f;
constexpr auto widgetHeight = 24.f;
constexpr auto rowGap = 6.f;

// How much wider than it asks a cell may be drawn to fill a row.
constexpr auto mostStretch = 1.3f;
} // namespace

ControlCell::ControlCell(ControlParam& paramToUse, ParameterEdits& editsToUse)
    : param(paramToUse)
    , edits(editsToUse)
{
    switch (param.getControl().kind)
    {
        case ControlKind::Continuous:
            addKnob();
            break;
        case ControlKind::Toggle:
            addToggle();
            break;
        case ControlKind::Choice:
            addChoice();
            break;
    }

    refresh();
}

ControlCell::~ControlCell()
{
    if (dragging)
        edits.end(param);
}

void ControlCell::addKnob()
{
    knob.emplace();
    knob->setDefaultValue(param.toNormalized(param.defaultValue()));
    knob->onDragStart = [this]
    {
        dragging = true;
        edits.begin(param);
    };
    knob->onDragEnd = [this]
    {
        dragging = false;
        edits.end(param);
        showValue(param.getValue());
    };
    knob->onValueChange = [this](float position)
    {
        // Exactly, where the way through the knob's position would round.
        auto isDefault = position == knob->getDefaultValue();
        edits.change(param,
                     isDefault ? param.defaultValue() : param.toPlain(position));
    };
    addAndMakeVisible(*knob);
}

void ControlCell::addToggle()
{
    toggle.emplace();
    toggle->setToggleable(true);
    toggle->onClick = [this]
    { edits.set(param, toggle->getToggleState() ? 1.f : 0.f); };
    addAndMakeVisible(*toggle);
}

void ControlCell::addChoice()
{
    choice.emplace();

    for (auto& name: param.getControl().choices)
        choice->addItem(std::string {name});

    choice->onChange = [this](int index)
    { edits.set(param, static_cast<float>(index)); };
    addAndMakeVisible(*choice);
}

float ControlCell::getPreferredWidth() const
{
    if (choice)
        return choiceWidth;

    auto font = getHostFont();
    font.pointSize = labelSize;
    return std::max(measureText(param.shortName(), font) + labelSpacing,
                    narrowestCell);
}

bool ControlCell::isInUse() const
{
    return dragging || (choice && choice->isPopupOpen());
}

void ControlCell::refresh()
{
    if (auto value = param.getValue(); shownValue != value)
    {
        shownValue = value;
        repaint();

        if (!dragging)
            showValue(value);
    }
}

void ControlCell::showValue(float value)
{
    if (knob)
        knob->setValue(param.toNormalized(value));

    if (toggle)
    {
        toggle->setToggleState(value > 0.5f);
        toggle->setText(param.getText());
    }

    if (choice)
        choice->setSelectedIndex(static_cast<int>(value));
}

void ControlCell::paint(Graphics& g)
{
    auto& theme = getHostTheme();
    auto area = getLocalBounds();

    g.setFontSize(labelSize);
    g.setColour(theme.get(ThemeKeys::dimText));
    g.drawText(
        param.shortName(), area.removeFromTop(labelHeight), Justification::Centred);

    if (!knob)
        return;

    g.setColour(theme.get(ThemeKeys::text));
    g.drawText(
        param.getText(), area.removeFromBottom(labelHeight), Justification::Centred);
}

void ControlCell::resized()
{
    auto area = getLocalBounds();
    area.removeFromTop(labelHeight);

    if (knob)
    {
        area.removeFromBottom(labelHeight);
        knob->setBounds(area);
        return;
    }

    auto width = choice ? area.w - labelSpacing : std::min(toggleWidth, area.w);
    auto widget = Rect {(area.w - width) * 0.5f,
                        area.y + (area.h - labelHeight - widgetHeight) * 0.5f,
                        width,
                        widgetHeight};

    if (choice)
        choice->setBounds(widget);

    if (toggle)
        toggle->setBounds(widget);
}

ControlGrid::ControlGrid(ParameterEdits& editsToUse)
    : edits(editsToUse)
{
}

void ControlGrid::show(ControlParams& controls)
{
    cells.clear();

    for (auto& param: controls.getParams())
    {
        cells.push_back(EA::makeOwned<ControlCell>(param, edits));
        addAndMakeVisible(*cells.back());
    }

    resized();
}

float ControlGrid::layOut(float width, bool place) const
{
    auto y = 0.f;

    for (auto rowStart = std::size_t {0}; rowStart < cells.size();)
    {
        auto rowEnd = rowStart;
        auto rowWidth = 0.f;

        while (rowEnd < cells.size())
        {
            auto next = rowWidth + cells[rowEnd]->getPreferredWidth();

            if (rowEnd > rowStart && next > width)
                break;

            rowWidth = next;
            ++rowEnd;
        }

        auto stretch = std::min(width / rowWidth, mostStretch);
        auto x = (width - rowWidth * stretch) * 0.5f;

        for (auto cell = rowStart; cell < rowEnd; ++cell)
        {
            auto cellWidth = cells[cell]->getPreferredWidth() * stretch;

            if (place)
                cells[cell]->setBounds({x, y, cellWidth, ControlCell::height});

            x += cellWidth;
        }

        rowStart = rowEnd;
        y += ControlCell::height + rowGap;
    }

    return std::max(y - rowGap, 0.f);
}

float ControlGrid::getHeightFor(float width) const
{
    return layOut(width, false);
}

bool ControlGrid::isInUse() const
{
    return std::ranges::any_of(cells, [](auto& cell) { return cell->isInUse(); });
}

void ControlGrid::refresh()
{
    for (auto& cell: cells)
        cell->refresh();
}

void ControlGrid::resized()
{
    layOut(getWidth(), true);
}

} // namespace ShaderVST

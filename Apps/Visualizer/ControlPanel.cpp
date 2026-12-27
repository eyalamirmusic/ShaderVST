#include "ControlPanel.h"

#include <algorithm>
#include <utility>

namespace ShaderVST
{
using namespace eacp::UI;

namespace
{
constexpr auto padding = 12.f;
constexpr auto cornerRadius = 10.f;
constexpr auto barHeight = 26.f;
constexpr auto barGap = 8.f;
constexpr auto itemGap = 6.f;
constexpr auto groupGap = 14.f;

constexpr auto stepWidth = 26.f;
constexpr auto sceneWidth = 160.f;
constexpr auto paletteWidth = 120.f;
constexpr auto tabsWidth = 210.f;
constexpr auto randomizeWidth = 84.f;
constexpr auto resetWidth = 54.f;
constexpr auto hideWidth = 48.f;

constexpr auto pickersWidth =
    2.f * stepWidth + sceneWidth + paletteWidth + 2.f * itemGap + groupGap;
constexpr auto actionsWidth =
    randomizeWidth + resetWidth + hideWidth + 2.f * itemGap;
constexpr auto oneBarWidth =
    pickersWidth + tabsWidth + actionsWidth + 2.f * groupGap;

// Random settings keep off the very ends of a knob, where pictures get extreme.
constexpr auto lowestRandom = 0.08f;
constexpr auto highestRandom = 0.92f;

constexpr auto fill = Color {0.045f, 0.048f, 0.06f, 0.84f};
} // namespace

ControlPanel::ControlPanel(VisualizerParams& paramsToUse, ParameterEdits& editsToUse)
    : params(paramsToUse)
    , edits(editsToUse)
    , grid(editsToUse)
{
    setInterceptsMouseClicks(true);

    for (auto* info: getScenes())
        scenes.addItem(std::string {info->name});

    for (auto& palette: getPalettes())
        palettes.addItem(std::string {palette.name});

    for (auto* name: {"Scene", "Look", "Analysis"})
        tabs.addTab(name);

    previous.onClick = [this] { stepScene(-1); };
    next.onClick = [this] { stepScene(1); };
    scenes.onChange = [this](int index)
    { edits.set(params.scene, static_cast<float>(index)); };
    palettes.onChange = [this](int index)
    { edits.set(params.palette, static_cast<float>(index)); };
    tabs.onChange = [this](int index) { show(static_cast<Section>(index)); };
    randomizeButton.onClick = [this] { randomize(); };
    resetButton.onClick = [this] { reset(); };
    hideButton.onClick = [this] { onHide(); };

    addChildren({previous,
                 scenes,
                 next,
                 palettes,
                 tabs,
                 randomizeButton,
                 resetButton,
                 hideButton,
                 scroll});
    scroll.setContent(grid);
    showScene();
}

ControlParams& ControlPanel::getShownControls()
{
    switch (section)
    {
        case Section::Look:
            return params.look;
        case Section::Analysis:
            return params.analysis;
        case Section::Scene:
            break;
    }

    return params.getSceneControls();
}

float ControlPanel::getHeaderHeight(float width) const
{
    return width >= oneBarWidth ? barHeight : 2.f * barHeight + barGap;
}

float ControlPanel::getHeightFor(float width, float mostHeight) const
{
    auto inner = width - 2.f * padding;
    auto fixed = getHeaderHeight(inner) + barGap + 2.f * padding;
    auto wanted = fixed + grid.getHeightFor(inner);

    return std::min(wanted, std::max(mostHeight, fixed + ControlCell::height));
}

bool ControlPanel::isInUse() const
{
    return grid.isInUse() || scenes.isPopupOpen() || palettes.isPopupOpen();
}

bool ControlPanel::refresh()
{
    if (params.scene.getIndex() != shownScene)
        showScene();

    palettes.setSelectedIndex(params.palette.getIndex());
    grid.refresh();

    return std::exchange(heightChanged, false);
}

void ControlPanel::showScene()
{
    shownScene = params.scene.getIndex();
    scenes.setSelectedIndex(shownScene);

    if (section == Section::Scene)
        showShownControls();
}

void ControlPanel::show(Section newSection)
{
    if (newSection == section)
        return;

    section = newSection;
    tabs.setCurrentTabIndex(static_cast<int>(section));
    showShownControls();
}

void ControlPanel::showShownControls()
{
    grid.show(getShownControls());
    scroll.setScrollPosition(0.f);
    resized();
    heightChanged = true;
}

void ControlPanel::stepScene(int step)
{
    auto count = params.scene.numChoices();
    auto index = (params.scene.getIndex() + step + count) % count;
    edits.set(params.scene, static_cast<float>(index));
}

void ControlPanel::randomize()
{
    auto position =
        std::uniform_real_distribution<float> {lowestRandom, highestRandom};

    edits.beginGroup();

    for (auto& param: getShownControls().getParams())
        edits.set(param, param.toPlain(position(random)));

    edits.endGroup();
}

void ControlPanel::reset()
{
    edits.beginGroup();

    for (auto& param: getShownControls().getParams())
        edits.set(param, param.defaultValue());

    edits.endGroup();
}

void ControlPanel::paint(Graphics& g)
{
    g.setColour(fill);
    g.fillRoundedRect(getLocalBounds(), cornerRadius);
    g.setColour(getHostTheme().get(ThemeKeys::outline));
    g.drawRoundedRect(getLocalBounds(), cornerRadius);
}

void ControlPanel::resized()
{
    auto area = getLocalBounds().inset(padding);
    auto isOneBar = area.w >= oneBarWidth;
    auto pickers = area.removeFromTop(barHeight);
    auto rest = pickers;

    if (!isOneBar)
    {
        area.removeFromTop(barGap);
        rest = area.removeFromTop(barHeight);
    }

    area.removeFromTop(barGap);

    // The pickers take what room there is, up to their full widths.
    auto room =
        isOneBar ? pickersWidth : std::min(pickers.w - hideWidth, pickersWidth);
    auto squeeze = std::min((room - 2.f * stepWidth - 2.f * itemGap - groupGap)
                                / (sceneWidth + paletteWidth),
                            1.f);

    previous.setBounds(pickers.removeFromLeft(stepWidth));
    pickers.removeFromLeft(itemGap);
    scenes.setBounds(pickers.removeFromLeft(sceneWidth * squeeze));
    pickers.removeFromLeft(itemGap);
    next.setBounds(pickers.removeFromLeft(stepWidth));
    pickers.removeFromLeft(groupGap);
    palettes.setBounds(pickers.removeFromLeft(paletteWidth * squeeze));

    if (isOneBar)
    {
        rest = pickers;
        rest.removeFromLeft(groupGap);
    }

    auto& hideBar = isOneBar ? rest : pickers;
    hideButton.setBounds(hideBar.removeFromRight(hideWidth));

    if (isOneBar)
        rest.removeFromRight(itemGap);

    resetButton.setBounds(rest.removeFromRight(resetWidth));
    rest.removeFromRight(itemGap);
    randomizeButton.setBounds(rest.removeFromRight(randomizeWidth));
    rest.removeFromRight(groupGap);
    tabs.setBounds(rest.removeFromLeft(std::min(rest.w, tabsWidth)));

    grid.setBounds({0.f, 0.f, area.w, grid.getHeightFor(area.w)});
    scroll.setBounds(area);
}

} // namespace ShaderVST

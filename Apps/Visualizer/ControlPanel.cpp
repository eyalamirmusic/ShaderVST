#include "ControlPanel.h"

#include "Backdrop.h"

#include <algorithm>
#include <utility>

namespace ShaderVST
{
using namespace eacp::UI;

namespace
{
constexpr auto padding = 12.f;
constexpr auto barHeight = 26.f;
constexpr auto barGap = 8.f;
constexpr auto itemGap = 6.f;
constexpr auto groupGap = 14.f;

constexpr auto stepWidth = 26.f;
constexpr auto sceneWidth = 160.f;
constexpr auto paletteWidth = 120.f;
constexpr auto tabsWidth = 210.f;
constexpr auto recordWidth = 62.f;
constexpr auto randomizeWidth = 84.f;
constexpr auto resetWidth = 54.f;
constexpr auto hideWidth = 48.f;

constexpr auto recordingsWidth = 82.f;

constexpr auto pickersWidth =
    2.f * stepWidth + sceneWidth + paletteWidth + 2.f * itemGap + groupGap;

// Where that keeps everything in one bar.
constexpr auto narrowPickersWidth = pickersWidth - 45.f;
constexpr auto actionsWidth =
    randomizeWidth + resetWidth + hideWidth + 2.f * itemGap;

// Random settings keep off the very ends of a knob, where pictures get extreme.
constexpr auto lowestRandom = 0.08f;
constexpr auto highestRandom = 0.92f;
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
    recordButton.onClick = [this] { onRecord(); };
    recordingsButton.onClick = [this] { onShowRecordings(); };
    randomizeButton.onClick = [this] { randomize(); };
    resetButton.onClick = [this] { reset(); };
    hideButton.onClick = [this] { onHide(); };

    addChildren({previous,
                 scenes,
                 next,
                 palettes,
                 tabs,
                 recordingsButton,
                 recordButton,
                 randomizeButton,
                 resetButton,
                 hideButton,
                 scroll});
    recordingsButton.setVisible(false);
    recordButton.setVisible(false);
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

void ControlPanel::setRecordText(const std::string& text)
{
    if (text == recordText)
        return;

    recordText = text;
    recordButton.setText(text);

    if (recordButton.isVisible() == !text.empty())
        return;

    recordingsButton.setVisible(!text.empty());
    recordButton.setVisible(!text.empty());
    resized();
    heightChanged = true;
}

float ControlPanel::getRestWidth() const
{
    auto width = tabsWidth + actionsWidth + 2.f * groupGap;

    return recordButton.isVisible()
               ? width + recordingsWidth + recordWidth + 2.f * itemGap
               : width;
}

float ControlPanel::getOneBarWidth() const
{
    return getRestWidth()
           + (recordButton.isVisible() ? narrowPickersWidth : pickersWidth);
}

float ControlPanel::getHeaderHeight(float width) const
{
    return width >= getOneBarWidth() ? barHeight : 2.f * barHeight + barGap;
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
    paintBackdrop(g, *this);
}

void ControlPanel::resized()
{
    auto area = getLocalBounds().inset(padding);
    auto isOneBar = area.w >= getOneBarWidth();
    auto pickers = area.removeFromTop(barHeight);
    auto rest = pickers;

    if (!isOneBar)
    {
        area.removeFromTop(barGap);
        rest = area.removeFromTop(barHeight);
    }

    area.removeFromTop(barGap);

    auto besidePickers = isOneBar ? getRestWidth() : hideWidth;

    if (!isOneBar && recordingsButton.isVisible())
        besidePickers += recordingsWidth + itemGap + groupGap;

    // The pickers take what room there is, up to their full widths.
    auto room = std::min(pickers.w - besidePickers, pickersWidth);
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

    if (recordButton.isVisible())
    {
        rest.removeFromRight(itemGap);
        recordButton.setBounds(rest.removeFromRight(recordWidth));

        auto& recordingsBar = isOneBar ? rest : pickers;
        recordingsBar.removeFromRight(itemGap);
        recordingsButton.setBounds(recordingsBar.removeFromRight(recordingsWidth));
    }

    rest.removeFromRight(groupGap);
    tabs.setBounds(rest.removeFromLeft(std::min(rest.w, tabsWidth)));

    grid.setBounds({0.f, 0.f, area.w, grid.getHeightFor(area.w)});
    scroll.setBounds(area);
}

} // namespace ShaderVST

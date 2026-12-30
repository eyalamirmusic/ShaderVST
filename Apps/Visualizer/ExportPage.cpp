#include "ExportPage.h"

#include "Backdrop.h"
#include "MovieControls.h"
#include "RecordingText.h"

#include <eacp/Core/Threads/ThreadPool.h>
#include <eacp/UI/Component/SafePointer.h>

#include <algorithm>
#include <cstddef>
#include <memory>

namespace ShaderVST
{
using namespace eacp::UI;

namespace
{
constexpr auto widestPage = 380.f;
constexpr auto padding = 12.f;
constexpr auto headerHeight = 26.f;
constexpr auto gap = 8.f;
constexpr auto titleWidth = 92.f;
constexpr auto labelWidth = 80.f;
constexpr auto controlHeight = 24.f;
constexpr auto lineHeight = 17.f;
constexpr auto exportWidth = 72.f;
constexpr auto cancelWidth = 62.f;
constexpr auto checkboxTextStart = 26.f;
constexpr auto numSettings = 2;

constexpr auto pageHeight = 2.f * padding + headerHeight + gap
                            + numSettings * (controlHeight + gap) + lineHeight + gap
                            + controlHeight;
constexpr auto transparencyHeight = controlHeight + lineHeight + gap;

constexpr auto transparencyText = "Transparent background";

// A movie from elsewhere may have other settings than those that are offered.
template <typename Value>
int findOrAdd(std::vector<Value>& values, const Value& value)
{
    auto found = std::ranges::find(values, value);

    if (found == values.end())
        found = values.insert(values.begin(), value);

    return static_cast<int>(found - values.begin());
}

std::string describeSize(int width, int height)
{
    auto text = getSizeText(width, height);

    if (width == height)
        return text + " (square)";

    if (width < height)
        return text + " (vertical)";

    return height == 2160 ? text + " (4K)" : text;
}
} // namespace

ExportPage::ExportPage(MovieSession& sessionToUse)
    : session(sessionToUse)
    , offersTransparency(MovieRender::canBeTransparent())
    , noTransparencyLabel(transparencyText)
{
    setInterceptsMouseClicks(true);
    addChildren({sizeLabel,
                 sizeBox,
                 rateLabel,
                 rateBox,
                 transparencyBox,
                 noTransparencyLabel,
                 exportButton,
                 cancelButton});

    for (auto* label: {&sizeLabel, &rateLabel, &noTransparencyLabel})
        label->setThemeColour(ThemeKeys::dimText);

    transparencyBox.setVisible(offersTransparency);
    transparencyBox.onChange = [this](bool isChecked)
    { format.transparentBackground = isChecked; };

    sizeBox.onChange = [this](int index)
    {
        auto& size = sizes[static_cast<std::size_t>(index)];
        format.width = size.width;
        format.height = size.height;
    };
    rateBox.onChange = [this](int index)
    { format.framesPerSecond = rates[static_cast<std::size_t>(index)]; };
    exportButton.onClick = [this] { exportMovie(); };
    cancelButton.onClick = [this] { onClose(); };
    setVisible(false);
}

void ExportPage::open(const eacp::FilePath& recordingToExport)
{
    recording = recordingToExport;
    auto movie = session.getMovie(recording);
    format = movie.path.empty() ? session.getFormat() : movie.format;
    secondsOpen = 0.0;
    scenes.clear();
    showFormat();
    showTransparency();
    setVisible(true);

    if (offersTransparency)
        readScenes();
}

// Of a long recording that takes too long for this thread.
void ExportPage::readScenes()
{
    auto found = std::make_shared<SceneInfos>();
    auto task = eacp::Threads::PoolTask {};
    task.work = [found, path = recording] { *found = findRecordedScenes(path); };
    task.onMainThread =
        [found, page = SafePointer<ExportPage> {*this}, path = recording]
    {
        auto* self = page.get();

        if (self == nullptr || self->recording != path)
            return;

        self->scenes = *found;
        self->showTransparency();
    };
    eacp::Threads::ThreadPool::shared().submit(std::move(task));
}

void ExportPage::showTransparency()
{
    auto canUse =
        offersTransparency && (scenes.empty() || canAnyBeTransparent(scenes));

    if (!canUse)
    {
        format.transparentBackground = false;
        transparencyBox.giveAwayKeyboardFocus();
    }

    transparencyBox.setChecked(format.transparentBackground);
    transparencyBox.setText(canUse ? transparencyText : "");
    transparencyBox.setInterceptsMouseClicks(canUse);
    transparencyBox.setWantsKeyboardFocus(canUse);
    noTransparencyLabel.setVisible(offersTransparency && !canUse);
    repaint();
}

std::string ExportPage::getTransparencyNote() const
{
    if (scenes.empty())
        return {};

    auto notes = describeTransparency(scenes);
    auto width = getLocalBounds().w - 2.f * padding;

    for (auto& note: notes)
        if (measureText(note, getHostFont()) <= width)
            return note;

    return notes.back();
}

void ExportPage::close()
{
    for (auto* box: {&sizeBox, &rateBox})
    {
        box->hidePopup();
        box->giveAwayKeyboardFocus();
    }

    transparencyBox.giveAwayKeyboardFocus();
    setVisible(false);
}

bool ExportPage::isChoosing() const
{
    return sizeBox.isPopupOpen() || rateBox.isPopupOpen();
}

void ExportPage::showFormat()
{
    sizes = {{1280, 720},
             {1920, 1080},
             {2560, 1440},
             {3840, 2160},
             {1080, 1920},
             {1080, 1080}};
    auto size = findOrAdd(sizes, {format.width, format.height});
    sizeBox.clear();

    for (auto& [width, height]: sizes)
        sizeBox.addItem(describeSize(width, height));

    sizeBox.setSelectedIndex(size);

    rates = {30, 60};
    auto rate = findOrAdd(rates, format.framesPerSecond);
    rateBox.clear();

    for (auto framesPerSecond: rates)
        rateBox.addItem(std::to_string(framesPerSecond) + " fps");

    rateBox.setSelectedIndex(rate);
}

// Not by the second click of the double-click that opened this.
void ExportPage::exportMovie()
{
    if (secondsOpen < MovieControls::settleSeconds || session.isMaking())
        return;

    session.setFormat(format);
    session.start(recording, format);
    onClose();
}

std::string ExportPage::findStatus() const
{
    if (session.isMaking())
        return "A movie is being made. Wait until it is finished.";

    auto movie = session.getMovie(recording);

    if (movie.path.empty())
        return {};

    return movie.format == format ? "The finished movie has these settings."
                                  : "The new movie will replace the finished one.";
}

float ExportPage::getWantedHeight() const
{
    return offersTransparency ? pageHeight + transparencyHeight : pageHeight;
}

float ExportPage::getWidthFor(float areaWidth)
{
    return std::min(areaWidth, widestPage);
}

void ExportPage::refresh(double seconds, const Rect& area)
{
    if (!isOpen())
        return;

    secondsOpen += seconds;
    exportButton.setVisible(!session.isMaking());

    if (auto newStatus = findStatus(); newStatus != status)
    {
        status = newStatus;
        repaint();
    }

    auto width = getWidthFor(area.w);
    setBounds({area.x + (area.w - width) * 0.5f, area.y, width, getWantedHeight()});
}

void ExportPage::resized()
{
    auto area = getLocalBounds().inset(padding);
    area.removeFromTop(headerHeight + gap);

    auto place = [&](Label& label, ComboBox& box)
    {
        auto row = area.removeFromTop(controlHeight);
        label.setBounds(row.removeFromLeft(labelWidth));
        box.setBounds(row);
        area.removeFromTop(gap);
    };

    place(sizeLabel, sizeBox);
    place(rateLabel, rateBox);

    auto transparencyRow = area.withHeight(controlHeight);
    transparencyBox.setBounds(transparencyRow);
    transparencyRow.removeFromLeft(checkboxTextStart);
    noTransparencyLabel.setBounds(transparencyRow);

    auto buttons = area.removeFromBottom(controlHeight);
    cancelButton.setBounds(buttons.removeFromRight(cancelWidth));
    buttons.removeFromRight(gap);
    exportButton.setBounds(buttons.removeFromRight(exportWidth));
}

void ExportPage::paint(Graphics& g)
{
    paintBackdrop(g, *this);

    auto& theme = getHostTheme();
    auto area = getLocalBounds().inset(padding);
    auto header = area.removeFromTop(headerHeight);
    g.setColour(theme.get(ThemeKeys::text));
    g.drawText("Export movie", header.removeFromLeft(titleWidth));

    g.setColour(theme.get(ThemeKeys::dimText));
    g.drawText(
        fitText(*this, recording.stem(), header.w), header, Justification::Right);

    area.removeFromBottom(controlHeight + gap);
    g.drawText(status, area.removeFromBottom(lineHeight));

    if (offersTransparency)
    {
        area.removeFromBottom(gap);
        g.drawText(getTransparencyNote(), area.removeFromBottom(lineHeight));
    }
}

} // namespace ShaderVST

#include "RecordingCard.h"

#include "Backdrop.h"
#include "RecordingText.h"

#include <algorithm>

namespace ShaderVST
{
using namespace eacp::UI;

namespace
{
constexpr auto widestCard = 264.f;
constexpr auto padding = 6.f;
constexpr auto textMargin = 12.f;
constexpr auto topMargin = 9.f;
constexpr auto gap = 6.f;
constexpr auto lineHeight = 18.f;
constexpr auto lengthGap = 12.f;
constexpr auto buttonHeight = 24.f;
constexpr auto recordingsWidth = 82.f;
constexpr auto dismissWidth = 62.f;

constexpr auto cardHeight =
    topMargin + 2.f * lineHeight + 2.f * (gap + buttonHeight) + padding;
} // namespace

RecordingCard::RecordingCard(PerformanceSession& sessionToUse, MovieSession& movies)
    : session(sessionToUse)
    , movieControls(movies)
{
    setInterceptsMouseClicks(true);
    addChildren({movieControls, recordingsButton, dismissButton});
    recordingsButton.onClick = [this] { onShowRecordings(); };
    dismissButton.onClick = [this] { session.dismissSaved(); };
    setVisible(false);
}

std::string RecordingCard::getTitle() const
{
    using State = MovieControls::State;
    auto isAboutMovie = movieControls.getState() == State::Making
                        || movieControls.getState() == State::Ready;
    return isAboutMovie ? movieControls.getStatus() : "Recording saved";
}

void RecordingCard::refresh(double seconds, const Rect& area, bool canShow)
{
    auto& saved = session.getSaved();
    setVisible(saved && canShow);

    if (!isVisible())
        return;

    if (movieControls.refresh(seconds, saved->path))
        repaint();

    auto newName = saved->getName();
    auto newLength = getClockText(saved->getSeconds());

    if (newName == name && newLength == length && area.w == placedIn.w
        && area.h == placedIn.h)
        return;

    name = newName;
    length = newLength;
    placedIn = area;

    auto width = std::min(area.w, widestCard);
    auto lengthWidth = measureText(length, getHostFont());
    shownName =
        fitText(*this, name, width - 2.f * textMargin - lengthGap - lengthWidth);
    setBounds({area.x + area.w - width, area.y, width, cardHeight});
    repaint();
}

void RecordingCard::paint(Graphics& g)
{
    paintBackdrop(g, *this);

    auto& theme = getHostTheme();
    auto area = getLocalBounds();
    area.removeFromLeft(textMargin);
    area.removeFromRight(textMargin);
    area.removeFromTop(topMargin);

    g.setColour(theme.get(ThemeKeys::dimText));
    g.drawText(getTitle(), area.removeFromTop(lineHeight));

    auto line = area.removeFromTop(lineHeight);
    g.setColour(theme.get(ThemeKeys::text));
    g.drawText(shownName, line);
    g.drawText(length, line, Justification::Right);
}

void RecordingCard::resized()
{
    auto area = getLocalBounds().inset(padding);
    auto buttons = area.removeFromBottom(buttonHeight);
    area.removeFromBottom(gap);
    movieControls.setBounds(area.removeFromBottom(buttonHeight));
    dismissButton.setBounds(buttons.removeFromRight(dismissWidth));
    buttons.removeFromRight(gap);
    recordingsButton.setBounds(buttons.removeFromRight(recordingsWidth));
}

} // namespace ShaderVST

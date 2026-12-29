#include "RecordingIndicator.h"

#include "Backdrop.h"
#include "RecordingText.h"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace ShaderVST
{
using namespace eacp::UI;

namespace
{
constexpr auto problemSeconds = 6.0;

constexpr auto padding = 6.f;
constexpr auto textMargin = 12.f;
constexpr auto dotSize = 9.f;
constexpr auto dotGap = 7.f;
constexpr auto buttonGap = 10.f;
constexpr auto buttonWidth = 48.f;
constexpr auto buttonHeight = 24.f;
constexpr auto lineHeight = 17.f;
constexpr auto barHeight = buttonHeight + 2.f * padding;

constexpr auto dotColour = Color {0.95f, 0.2f, 0.2f};

// As wide whatever the digits are, for the button to stay in place.
std::string withEqualDigits(std::string text)
{
    std::ranges::replace_if(
        text, [](unsigned char c) { return std::isdigit(c) != 0; }, '0');
    return text;
}
} // namespace

RecordingIndicator::RecordingIndicator(PerformanceSession& sessionToUse)
    : session(sessionToUse)
{
    setInterceptsMouseClicks(true);
    addAndMakeVisible(stopButton);
    stopButton.onClick = [this] { session.stop(); };
    setVisible(false);
}

void RecordingIndicator::ageProblem(double seconds)
{
    problemShownFor += seconds;

    if (session.getProblem() != problem)
    {
        problem = session.getProblem();
        problemShownFor = 0.0;
    }

    if (problemShownFor >= problemSeconds)
        session.clearProblem();
}

std::string RecordingIndicator::getWantedText(bool canShowProblem) const
{
    if (session.isRecording())
        return getClockText(session.getElapsedSeconds());

    return canShowProblem ? session.getProblem() : std::string {};
}

void RecordingIndicator::refresh(double seconds,
                                 const Rect& area,
                                 bool canShowProblem)
{
    // The clock is in a problem's place, unless the list shows it.
    if (!session.isRecording() || !canShowProblem)
        ageProblem(seconds);

    auto wanted = getWantedText(canShowProblem);
    auto hasMoved = area.w != placedIn.w || area.h != placedIn.h;

    if (wanted == text && !hasMoved && isRecording == session.isRecording())
        return;

    text = wanted;
    placedIn = area;
    isRecording = session.isRecording();
    setVisible(!text.empty());
    stopButton.setVisible(isRecording);

    if (isVisible())
        place(area);

    repaint();
}

void RecordingIndicator::place(const Rect& area)
{
    auto font = getHostFont();
    auto width = 0.f;
    auto height = barHeight;

    if (isRecording)
    {
        lines = {text};
        width = textMargin + dotSize + dotGap
                + measureText(withEqualDigits(text), font) + buttonGap + buttonWidth
                + padding;
    }
    else
    {
        lines = wrapText(*this, text, area.w - 2.f * textMargin);

        for (auto& line: lines)
            width = std::max(width, measureText(line, font));

        width += 2.f * textMargin;
        height += static_cast<float>(lines.size() - 1) * lineHeight;
    }

    width = std::ceil(width);
    setBounds({area.x + area.w - width, area.y, width, height});
}

void RecordingIndicator::paint(Graphics& g)
{
    paintBackdrop(g, *this);

    auto area = getLocalBounds();
    area.removeFromLeft(textMargin);

    if (isRecording)
    {
        auto dot = area.removeFromLeft(dotSize);
        g.setColour(dotColour);
        g.fillRoundedRect({dot.x, (area.h - dotSize) * 0.5f, dotSize, dotSize},
                          dotSize * 0.5f);
        area.removeFromLeft(dotGap);
    }

    area.removeFromTop((area.h - static_cast<float>(lines.size()) * lineHeight)
                       * 0.5f);
    g.setColour(getHostTheme().get(ThemeKeys::text));

    for (auto& line: lines)
        g.drawText(line, area.removeFromTop(lineHeight));
}

void RecordingIndicator::resized()
{
    auto area = getLocalBounds().inset(padding);
    stopButton.setBounds(area.removeFromRight(buttonWidth).fromTop(buttonHeight));
}

} // namespace ShaderVST

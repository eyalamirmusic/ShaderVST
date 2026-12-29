#pragma once

#include "PerformanceSession.h"

#include <eacp/UI/UI.h>

#include <string>
#include <vector>

namespace ShaderVST
{

// The recording's time with a Stop button, or for a while what went wrong. Invisible
// when there is nothing to show.
class RecordingIndicator final : public eacp::UI::Component
{
public:
    explicit RecordingIndicator(PerformanceSession& sessionToUse);

    // Follows the session, `seconds` after the last call, and sizes itself to end at
    // the area's top right corner. Shows no problem when told so, as when something else
    // does.
    void refresh(double seconds, const eacp::UI::Rect& area, bool canShowProblem);

    const std::string& getText() const { return text; }
    const eacp::UI::Button& getStopButton() const { return stopButton; }

    void paint(eacp::UI::Graphics& g) override;
    void resized() override;

private:
    void ageProblem(double seconds);
    std::string getWantedText(bool canShowProblem) const;
    void place(const eacp::UI::Rect& area);

    PerformanceSession& session;
    eacp::UI::Button stopButton {"Stop"};

    std::string text;
    std::vector<std::string> lines;
    eacp::UI::Rect placedIn;
    std::string problem;
    double problemShownFor = 0.0;

    // As last refreshed.
    bool isRecording = false;
};

} // namespace ShaderVST

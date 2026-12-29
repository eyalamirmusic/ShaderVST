#pragma once

#include "MovieControls.h"
#include "PerformanceSession.h"

#include <eacp/UI/UI.h>

#include <functional>
#include <string>

namespace ShaderVST
{

// That a recording was saved, with its movie and a way to the list it is in. Stays until
// it is dismissed, the list is opened or the next recording starts.
class RecordingCard final : public eacp::UI::Component
{
public:
    RecordingCard(PerformanceSession& sessionToUse, MovieSession& movies);

    std::function<void()> onShowRecordings = [] {};

    // Follows the session, `seconds` after the last call, and sizes itself to end at the
    // area's top right corner. Hidden without a saved recording, or when told to be.
    void refresh(double seconds, const eacp::UI::Rect& area, bool canShow);

    // As they are drawn.
    std::string getTitle() const;
    const std::string& getName() const { return shownName; }
    const std::string& getLength() const { return length; }

    MovieControls& getMovieControls() { return movieControls; }
    const eacp::UI::Button& getRecordingsButton() const { return recordingsButton; }
    const eacp::UI::Button& getDismissButton() const { return dismissButton; }

    void paint(eacp::UI::Graphics& g) override;
    void resized() override;

private:
    PerformanceSession& session;
    MovieControls movieControls;
    eacp::UI::Button recordingsButton {"Recordings"};
    eacp::UI::Button dismissButton {"Dismiss"};

    std::string name;
    std::string shownName;
    std::string length;
    eacp::UI::Rect placedIn;
};

} // namespace ShaderVST

#pragma once

#include "MovieSession.h"

#include <eacp/Core/App/FilePicker.h>
#include <eacp/UI/UI.h>

#include <functional>
#include <string>

namespace ShaderVST
{

// What the controls ask of the system, for the tests to replace.
struct MovieActions
{
    MovieActions();

    std::function<void(const eacp::Apps::FileSaveOptions&,
                       eacp::Apps::FileChosenCallback)>
        chooseSaveFile;

    std::function<bool(eacp::UI::Component& source,
                       const eacp::Vector<std::string>& paths,
                       const eacp::Graphics::FileDragOptions&)>
        startFileDrag;

    // Called on a pool thread, and may outlive the controls.
    std::function<bool(const eacp::FilePath& from, const eacp::FilePath& to)> copy;

    std::function<bool(const eacp::FilePath&)> reveal;
};

// The area to drag a movie from. A press starts one drag, once the mouse has moved.
class MovieDragArea final : public eacp::UI::Component
{
public:
    MovieDragArea();

    std::function<void()> onDrag = [] {};

    void paint(eacp::UI::Graphics& g) override;
    void mouseEnter(const eacp::UI::MouseEvent& event) override;
    void mouseExit(const eacp::UI::MouseEvent& event) override;
    void mouseDown(const eacp::UI::MouseEvent& event) override;
    void mouseDrag(const eacp::UI::MouseEvent& event) override;

private:
    bool hasStarted = false;
};

// Asks for the export of one recording, shows how far its movie is, and gives it away once
// it is finished: saved as a copy, which goes on without the controls, or dragged out.
class MovieControls final : public eacp::UI::Component
{
public:
    explicit MovieControls(MovieSession& sessionToUse);

    // The second click of a double-click must not land on what took a button's place.
    static constexpr auto settleSeconds = 0.4;

    // To choose the settings and start the movie, also when there is one already.
    std::function<void(const eacp::FilePath& recording)> onExport =
        [](const eacp::FilePath&) {};

    enum class State
    {
        Nothing,
        CanMake,
        Making,

        // While the plugin makes another.
        Waiting,
        Ready
    };

    // Follows the session, `seconds` after the last call. Returns whether the state or
    // the status is another one now.
    bool refresh(double seconds,
                 const eacp::FilePath& newRecording,
                 bool isUsable = true);

    State getState() const { return state; }

    // For whoever holds this to show, or empty.
    const std::string& getStatus() const { return status; }

    // The narrowest that shows it all. More goes to the progress or the drag area.
    float getNarrowestWidth() const;

    // From the dialog to the end of the copy.
    bool isSaving() const;

    const eacp::UI::Button& getExportButton() const { return exportButton; }
    const eacp::UI::Button& getCancelButton() const { return cancelButton; }

    // Says Show once the movie was saved, and shows the copy then.
    const eacp::UI::Button& getSaveButton() const { return saveButton; }
    const MovieDragArea& getDragArea() const { return dragArea; }

    void paint(eacp::UI::Graphics& g) override;
    void resized() override;

    MovieActions actions;

private:
    State findState(bool isUsable) const;
    std::string findStatus() const;
    bool hasSettled() const;
    bool canShowSaved() const;
    void save();
    void finishSaving(const FinishedMovie& saved,
                      const eacp::FilePath& target,
                      bool hasSucceeded);
    void showSavedFile();
    void drag();

    MovieSession& session;
    eacp::UI::Button exportButton {"Export..."};
    eacp::UI::Button cancelButton {"Cancel"};
    eacp::UI::Button saveButton {"Save"};
    MovieDragArea dragArea;

    eacp::FilePath recording;
    FinishedMovie movie;
    State state = State::Nothing;
    std::string status;
    int percent = 0;
    double secondsInState = 0.0;

    // Empty unless there is a dialog or a copy under way.
    FinishedMovie savingMovie;

    // The last one that was saved, for a while, and its copy.
    FinishedMovie savedMovie;
    eacp::FilePath savedFile;
    double savedShownFor = 0.0;
};

} // namespace ShaderVST

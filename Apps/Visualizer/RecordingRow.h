#pragma once

#include "MovieControls.h"

#include <ShaderVST/Performance/PerformanceFolder.h>

#include <eacp/UI/UI.h>

#include <functional>
#include <string>

namespace ShaderVST
{

// A recording in the list: its name over its length, and what can be done with it and
// with its movie, which has a line of its own once it is finished. Asks before it is
// deleted.
class RecordingRow final : public eacp::UI::Component
{
public:
    static constexpr auto height = 42.f;
    static constexpr auto heightWithMovie = height + 30.f;

    // One of those, for the list to give it.
    float getWantedHeight() const;

    enum class Mode
    {
        Shown,
        Renaming,
        ConfirmingDeletion
    };

    RecordingRow(const ListedPerformance& entryToShow, MovieSession& movies);

    // Neither may delete the row.
    std::function<void(const std::string& newName)> onRename =
        [](const std::string&) {};
    std::function<void()> onDelete = [] {};

    // Goes on with a renaming or a question, unless the recording no longer allows it.
    void show(const ListedPerformance& newEntry);
    const ListedPerformance& getEntry() const { return entry; }

    // Follows the movie, `seconds` after the last call.
    void refresh(double seconds);

    void setMode(Mode newMode);
    Mode getMode() const { return mode; }

    // The second line.
    std::string getDetail() const;

    MovieControls& getMovieControls() { return movieControls; }

    eacp::UI::TextEditor& getNameEditor() { return nameEditor; }
    const eacp::UI::Button& getRenameButton() const { return renameButton; }
    const eacp::UI::Button& getDeleteButton() const { return deleteButton; }

    // Only while it is renamed, or asks whether to delete it.
    const eacp::UI::Button& getConfirmButton() const { return confirmButton; }
    const eacp::UI::Button& getCancelButton() const { return cancelButton; }

    void paint(eacp::UI::Graphics& g) override;
    void resized() override;

private:
    bool canRename() const;
    bool canDelete() const;
    bool hasMovie() const;
    void confirm();
    void showButtons();

    ListedPerformance entry;
    std::string description;
    Mode mode = Mode::Shown;

    // What the buttons leave for the name.
    eacp::UI::Rect textArea;

    MovieControls movieControls;
    eacp::UI::TextEditor nameEditor;
    eacp::UI::Button renameButton {"Rename"};
    eacp::UI::Button deleteButton {"Delete"};
    eacp::UI::Button confirmButton;
    eacp::UI::Button cancelButton;
};

} // namespace ShaderVST

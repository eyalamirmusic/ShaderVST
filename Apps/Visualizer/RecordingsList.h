#pragma once

#include "PerformanceSession.h"
#include "RecordingRow.h"

#include <eacp/UI/UI.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace ShaderVST
{

// Every recording in the session's folder, over the picture. Follows the folder while it
// is open, as other instances share it, and reads it on a thread of the pool.
class RecordingsList final : public eacp::UI::Component
{
public:
    RecordingsList(PerformanceSession& sessionToUse, MovieSession& moviesToUse);
    ~RecordingsList() override;

    std::function<void()> onClose = [] {};
    std::function<void(const eacp::FilePath& recording)> onExport =
        [](const eacp::FilePath&) {};

    void open();
    void close();
    bool isOpen() const { return isVisible(); }

    // `seconds` after the last call. Takes the middle of the area, and of its height
    // from the top what it needs.
    void refresh(double seconds, const eacp::UI::Rect& area);
    static float getWidthFor(float areaWidth);

    // In the order of the list, also those that are scrolled out of view.
    const std::vector<std::unique_ptr<RecordingRow>>& getRows() const
    {
        return rows;
    }

    // False until the folder was read for the first time.
    bool hasRead() const { return hasReadOnce; }

    // For a while: what a row could not do, for the user.
    void showMessage(const std::string& newMessage);

    // That, or else the session's problem.
    const std::string& getMessage() const;

    eacp::UI::ScrollPanel& getScrollPanel() { return scroll; }
    const eacp::UI::Button& getCloseButton() const { return closeButton; }

    void paint(eacp::UI::Graphics& g) override;
    void resized() override;

private:
    void read();
    void readAgain();
    void show(const std::vector<ListedPerformance>& entries);
    std::unique_ptr<RecordingRow> makeRow(const ListedPerformance& entry);
    void renameRow(RecordingRow& row, const std::string& newName);
    void deleteRow(RecordingRow& row);
    void removeDeletedRows();
    void placeRows();
    void showRowsInView(double seconds);
    void placeMessage(float width);
    float getMessageHeight() const;
    float getHeightFor(float areaHeight) const;

    PerformanceSession& session;
    MovieSession& movies;
    eacp::UI::Button closeButton {"Close"};
    eacp::UI::Component content;
    eacp::UI::ScrollPanel scroll;
    std::vector<std::unique_ptr<RecordingRow>> rows;

    // The rows, once their own buttons have returned.
    std::vector<eacp::FilePath> deleted;

    bool isReading = false;
    bool hasReadOnce = false;

    // What is being read may be from before a change.
    bool isOutdated = false;
    double sinceRead = 0.0;
    bool wasRecording = false;
    int moviesRevision = 0;

    std::string message;
    double messageShownFor = 0.0;

    // As it is drawn: beside the title, or in lines below it where that is too narrow.
    std::string shownMessage;
    std::vector<std::string> messageLines;
};

} // namespace ShaderVST

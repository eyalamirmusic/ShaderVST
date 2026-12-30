#pragma once

#include "MovieSession.h"
#include "RecordedScenes.h"

#include <eacp/UI/UI.h>

#include <functional>
#include <string>
#include <vector>

namespace ShaderVST
{

// Over the picture: the settings of a movie, before it is made. Starts with those of the
// recording's finished movie, or else with the last that were used.
class ExportPage final : public eacp::UI::Component
{
public:
    explicit ExportPage(MovieSession& sessionToUse);

    // By Cancel, or once Export has started the movie.
    std::function<void()> onClose = [] {};

    void open(const eacp::FilePath& recordingToExport);
    void close();
    bool isOpen() const { return isVisible(); }

    // `seconds` after the last call. Takes the middle of the area, from the top.
    void refresh(double seconds, const eacp::UI::Rect& area);
    static float getWidthFor(float areaWidth);

    // Whether the list of a box is open.
    bool isChoosing() const;

    // What is chosen.
    const MovieFormat& getFormat() const { return format; }

    // What Export would do to the finished movie, or why there is no Export now.
    const std::string& getStatus() const { return status; }

    // What a transparent background does to this recording, or why it cannot have one.
    // Empty until the recording has been read, and where no movie can be transparent.
    std::string getTransparencyNote() const;

    eacp::UI::ComboBox& getSizeBox() { return sizeBox; }
    eacp::UI::ComboBox& getRateBox() { return rateBox; }
    const eacp::UI::Checkbox& getTransparencyBox() const { return transparencyBox; }
    const eacp::UI::Button& getExportButton() const { return exportButton; }
    const eacp::UI::Button& getCancelButton() const { return cancelButton; }

    void paint(eacp::UI::Graphics& g) override;
    void resized() override;

private:
    struct Size
    {
        bool operator==(const Size& other) const = default;

        int width = 0;
        int height = 0;
    };

    void showFormat();
    void showTransparency();
    void readScenes();
    void exportMovie();
    std::string findStatus() const;
    float getWantedHeight() const;

    MovieSession& session;
    const bool offersTransparency;
    eacp::FilePath recording;
    MovieFormat format;

    // The recording's. Empty until they have been read.
    SceneInfos scenes;

    // As in the boxes.
    std::vector<Size> sizes;
    std::vector<int> rates;

    eacp::UI::Label sizeLabel {"Size"};
    eacp::UI::ComboBox sizeBox;
    eacp::UI::Label rateLabel {"Frame rate"};
    eacp::UI::ComboBox rateBox;
    eacp::UI::Checkbox transparencyBox;

    // Instead of the box's own text while it cannot be used.
    eacp::UI::Label noTransparencyLabel;
    eacp::UI::Button exportButton {"Export"};
    eacp::UI::Button cancelButton {"Cancel"};

    std::string status;
    double secondsOpen = 0.0;
};

} // namespace ShaderVST

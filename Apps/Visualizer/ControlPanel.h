#pragma once

#include "ControlGrid.h"
#include "VisualizerParams.h"

#include <functional>
#include <random>
#include <string>

namespace ShaderVST
{

// The scene and palette pickers over the knobs of one section: the current scene's own,
// the shared look or the analysis. Randomize and Reset act on that section.
class ControlPanel final : public eacp::UI::Component
{
public:
    enum class Section
    {
        Scene,
        Look,
        Analysis
    };

    ControlPanel(VisualizerParams& paramsToUse, ParameterEdits& editsToUse);

    std::function<void()> onHide = [] {};
    std::function<void()> onRecord = [] {};
    std::function<void()> onShowRecordings = [] {};

    // Empty, as at first, for neither a Record nor a Recordings button.
    void setRecordText(const std::string& text);
    const eacp::UI::Button& getRecordButton() const { return recordButton; }
    const eacp::UI::Button& getRecordingsButton() const { return recordingsButton; }

    // At most `mostHeight`: further rows of knobs scroll.
    float getHeightFor(float width, float mostHeight) const;

    // While a knob is dragged or a list is open.
    bool isInUse() const;

    // Follows the parameters, which the host may have moved. True when the panel now
    // wants another height.
    bool refresh();

    void show(Section newSection);
    void stepScene(int step);
    void randomize();
    void reset();

    void paint(eacp::UI::Graphics& g) override;
    void resized() override;

private:
    ControlParams& getShownControls();

    // Of the bar, without the pickers.
    float getRestWidth() const;
    float getOneBarWidth() const;
    float getHeaderHeight(float width) const;
    void showScene();
    void showShownControls();

    VisualizerParams& params;
    ParameterEdits& edits;

    eacp::UI::Button previous {"<"};
    eacp::UI::ComboBox scenes;
    eacp::UI::Button next {">"};
    eacp::UI::ComboBox palettes;
    eacp::UI::TabBar tabs;
    eacp::UI::Button recordingsButton {"Recordings"};
    eacp::UI::Button recordButton;
    eacp::UI::Button randomizeButton {"Randomize"};
    eacp::UI::Button resetButton {"Reset"};
    eacp::UI::Button hideButton {"Hide"};

    ControlGrid grid;
    eacp::UI::ScrollPanel scroll;

    Section section = Section::Scene;
    std::string recordText;
    int shownScene = -1;
    bool heightChanged = false;
    std::minstd_rand random {std::random_device {}()};
};

} // namespace ShaderVST

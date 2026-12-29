#include "../Common/OpenEditor.h"

#include <Visualizer/ArcKnob.h>
#include <Visualizer/ControlPanel.h>
#include <Visualizer/MovieRender.h>

#include <NanoTest/NanoTest.h>

#include <cmath>
#include <string>
#include <vector>

using namespace nano;
using namespace ShaderVST;

namespace
{
struct RecordedEdits final : MakeASound::HostEditListener
{
    void beginParameterEdit(int index) noexcept override
    {
        indices.push_back(index);
        ++numOpen;
    }

    void performParameterEdit(int, float normalized) noexcept override
    {
        ++numPerformed;
        lastValue = normalized;
    }

    void endParameterEdit(int) noexcept override { --numOpen; }

    std::vector<int> indices;
    int numPerformed = 0;
    int numOpen = 0;
    float lastValue = -1.f;
};

void play(VisualizerPlugin& plugin,
          std::initializer_list<OpenEditor*> editors,
          double seconds)
{
    auto music = Music {};
    auto numFrames = static_cast<int>(std::lround(seconds * framesPerSecond));

    for (auto frame = 0; frame < numFrames; ++frame)
    {
        music.play(plugin);

        for (auto* editor: editors)
            editor->drawFrame();
    }
}

bool areAlike(const eacp::Graphics::Image& first,
              const eacp::Graphics::Image& second)
{
    if (first.width() != second.width() || first.height() != second.height())
        return false;

    for (auto y = 0; y < first.height(); ++y)
        for (auto x = 0; x < first.width(); ++x)
        {
            auto a = first.at(x, y);
            auto b = second.at(x, y);

            if (a.r != b.r || a.g != b.g || a.b != b.b)
                return false;
        }

    return true;
}
} // namespace

auto tEditorDraws = test("VisualizerEditor/drawsAPicture") = []
{
    if (!canDraw())
        return;

    auto plugin = VisualizerPlugin {};
    prepare(plugin);

    auto editor = OpenEditor {plugin, 960.f, 600.f};
    play(plugin, {&editor}, 1.5);
    editor.save("editor");

    // Above the panel.
    check(editor.getBrightest(0.7f) > 0.2f);
};

auto tSmallEditor = test("VisualizerEditor/fitsASmallWindow") = []
{
    if (!canDraw())
        return;

    auto plugin = VisualizerPlugin {};
    prepare(plugin);

    auto editor = OpenEditor {plugin, 640.f, 400.f};
    play(plugin, {&editor}, 1.0);
    editor.save("editor-small");

    check(editor.getBrightest(0.5f) > 0.2f);
};

auto tHidesPanel = test("VisualizerEditor/hidesThePanelWithAKeyAndWhenIdle") = []
{
    if (!canDraw())
        return;

    auto plugin = VisualizerPlugin {};
    auto shown = OpenEditor {plugin, 480.f, 300.f};
    auto hidden = OpenEditor {plugin, 480.f, 300.f};
    hidden.press(eacp::Graphics::KeyCode::H);

    // Silent and without grain, so the panel is the only difference.
    plugin.params.look.getParams().back().setValue(0.f);
    play(plugin, {}, 0.1);

    for (auto frame = 0; frame < framesPerSecond; ++frame)
    {
        shown.drawFrame();
        hidden.drawFrame();
    }

    check(!areAlike(shown.image, hidden.image));
    hidden.save("editor-hidden");

    for (auto frame = 0; frame < 5 * framesPerSecond; ++frame)
    {
        shown.drawFrame();
        hidden.drawFrame();
    }

    check(areAlike(shown.image, hidden.image));
};

auto tReopens = test("VisualizerEditor/opensTwiceAndAgain") = []
{
    if (!canDraw())
        return;

    auto plugin = VisualizerPlugin {};
    prepare(plugin);

    {
        auto first = OpenEditor {plugin, 480.f, 300.f};
        auto second = OpenEditor {plugin, 480.f, 300.f};
        play(plugin, {&first, &second}, 0.7);

        check(first.getBrightest(0.4f) > 0.1f);
        check(second.getBrightest(0.4f) > 0.1f);
    }

    auto again = OpenEditor {plugin, 480.f, 300.f};
    play(plugin, {&again}, 0.7);
    check(again.getBrightest(0.4f) > 0.1f);
};

auto tKnob = test("VisualizerEditor/tellsTheHostAboutAKnob") = []
{
    if (!canDraw())
        return;

    auto plugin = VisualizerPlugin {};
    auto edits = RecordedEdits {};
    plugin.setHostEditListener(&edits);

    auto editor = OpenEditor {plugin, 960.f, 600.f};
    editor.drawFrame();

    auto* knob = editor.find<ArcKnob>(editor.getRoot());
    check(knob != nullptr);

    if (knob == nullptr)
        return;

    auto& param = plugin.params.getSceneControls().getParams().front();
    auto centre = editor.getCentre(*knob);
    editor.click(centre, {centre.x, centre.y - 30.f});

    check(param.getValue() > param.defaultValue());
    check(edits.indices.size() == 1 && edits.indices[0] == param.index());
    check(edits.numPerformed > 0 && edits.numOpen == 0);
    check(edits.lastValue == param.getNormalized());

    editor.click(centre, centre, 2);
    check(param.getValue() == param.defaultValue());
    check(edits.indices.size() == 2 && edits.numOpen == 0);

    plugin.setHostEditListener(nullptr);
};

auto tRandomize = test("ControlPanel/randomizesAndResetsOnlyWhatItShows") = []
{
    auto plugin = VisualizerPlugin {};
    auto edits = ParameterEdits {plugin};
    auto panel = ControlPanel {plugin.params, edits};

    auto getValues = [](ControlParams& controls)
    {
        auto values = std::vector<float> {};
        controls.copyValuesTo(values);
        return values;
    };

    auto& scene = plugin.params.getSceneControls();
    auto sceneDefaults = getValues(scene);
    auto lookDefaults = getValues(plugin.params.look);

    panel.randomize();
    check(getValues(scene) != sceneDefaults);
    check(getValues(plugin.params.look) == lookDefaults);

    panel.reset();
    check(getValues(scene) == sceneDefaults);

    panel.show(ControlPanel::Section::Look);
    panel.randomize();
    check(getValues(scene) == sceneDefaults);
    check(getValues(plugin.params.look) != lookDefaults);
};

auto tRecordButton = test("ControlPanel/leavesNoRoomForAnAbsentRecordButton") = []
{
    auto plugin = VisualizerPlugin {};
    auto edits = ParameterEdits {plugin};
    auto panel = ControlPanel {plugin.params, edits};
    auto& button = panel.getRecordButton();
    auto& recordings = panel.getRecordingsButton();

    // In one row and in two.
    for (auto width: {940.f, 460.f})
    {
        panel.setRecordText({});
        panel.setBounds({0.f, 0.f, width, 200.f});

        auto getAllBounds = [&]
        {
            auto all = std::vector<eacp::UI::Rect> {};

            for (auto* child: panel.getChildren())
                if (child->isVisible())
                    all.push_back(child->getBounds());

            return all;
        };

        auto isApart = [&]
        {
            auto all = getAllBounds();

            for (auto n = std::size_t {0}; n < all.size(); ++n)
                for (auto other = n + 1; other < all.size(); ++other)
                {
                    auto& a = all[n];
                    auto& b = all[other];
                    auto isBeside = a.x + a.w <= b.x || b.x + b.w <= a.x;
                    auto isAbove = a.y + a.h <= b.y || b.y + b.h <= a.y;

                    if (!isBeside && !isAbove)
                        return false;
                }

            return true;
        };

        auto without = getAllBounds();
        check(!button.isVisible() && !recordings.isVisible());
        check(isApart());

        panel.setRecordText("Record");
        check(button.isVisible() && button.getWidth() > 0.f);
        check(recordings.isVisible() && recordings.getWidth() > 0.f);
        check(getAllBounds().size() == without.size() + 2);
        check(isApart());

        // Randomize is next to the tabs again, where Record was.
        panel.setRecordText({});
        auto again = getAllBounds();
        check(again.size() == without.size());

        for (auto n = std::size_t {0}; n < again.size(); ++n)
            check(again[n].x == without[n].x && again[n].w == without[n].w);
    }
};

auto tRecordingOffered =
    test("VisualizerEditor/offersToRecordOnlyWhereMoviesCanBeMade") = []
{
    if (!canDraw())
        return;

    auto plugin = VisualizerPlugin {};
    auto editor = OpenEditor {plugin, 960.f, 600.f};
    editor.drawFrame();
    auto* panel = editor.find<ControlPanel>(editor.getRoot());
    check(panel != nullptr);

    if (panel == nullptr)
        return;

    check(panel->getRecordButton().isVisible() == MovieRender::isSupported());
    check(panel->getRecordingsButton().isVisible() == MovieRender::isSupported());
};

auto tSections = test("VisualizerEditor/showsTheLookAndTheAnalysis") = []
{
    if (!canDraw())
        return;

    auto plugin = VisualizerPlugin {};
    prepare(plugin);
    plugin.params.palette.setValue(1.f);

    auto editor = OpenEditor {plugin, 960.f, 600.f};
    play(plugin, {&editor}, 0.5);
    auto* tabs = editor.find<eacp::UI::TabBar>(editor.getRoot());
    check(tabs != nullptr);

    if (tabs == nullptr)
        return;

    auto scene = editor.image;

    for (auto tab: {1, 2})
    {
        auto position = tabs->localPointToRoot(tabs->getTabBounds(tab).center());
        editor.click(position, position);
        play(plugin, {&editor}, 0.5);
        editor.save("editor-" + tabs->getTabName(tab));
        check(tabs->getCurrentTabIndex() == tab);
        check(!areAlike(scene, editor.image));
    }
};

auto tStepsScenes = test("VisualizerEditor/stepsScenesWithTheArrows") = []
{
    if (!canDraw())
        return;

    auto plugin = VisualizerPlugin {};
    auto editor = OpenEditor {plugin, 640.f, 400.f};
    auto count = plugin.params.scene.numChoices();

    editor.press(eacp::Graphics::KeyCode::LeftArrow);
    check(plugin.params.scene.getIndex() == count - 1);
    editor.drawFrame();

    editor.press(eacp::Graphics::KeyCode::RightArrow);
    check(plugin.params.scene.getIndex() == 0);
    editor.drawFrame();
};

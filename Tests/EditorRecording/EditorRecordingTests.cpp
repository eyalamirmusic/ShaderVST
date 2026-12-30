#include "RecordingEditor.h"

#include <eacp/Core/Utils/Files.h>

#include <cmath>
#include <optional>

using namespace nano;
using namespace ShaderVST;

namespace
{
// What the host plays while no editor is open.
void playAlone(VisualizerPlugin& plugin, Music& music, double seconds)
{
    auto numFrames = std::lround(seconds * framesPerSecond);

    for (auto frame = 0; frame < numFrames; ++frame)
    {
        music.play(plugin);
        TestClock::advance(1.0 / framesPerSecond);
        waitFor(1.0 / framesPerSecond);
    }
}

void changeRate(VisualizerPlugin& plugin, Music& music)
{
    prepare(plugin, 96000.0);
    music.play(plugin);
}

bool lasts(const PerformanceInfo& info, double seconds)
{
    return std::abs(info.getSeconds() - seconds) < 0.001;
}

std::string getSize(float width)
{
    return width == 960.f ? "-960x600" : "-480x300";
}
} // namespace

auto tClicks = test("EditorRecording/savesBetweenTwoClicks") = []
{
    if (!canDraw())
        return;

    for (auto width: {960.f, 480.f})
    {
        auto folder = TestFolder {};
        auto plugin = RecordingPlugin {folder};
        auto music = Music {};
        auto editor = RecordingEditor {plugin, width, width * 0.625f};
        editor.play(0.5, &music);
        editor.save("idle" + getSize(width));
        check(!editor.indicator.isVisible());
        check(!editor.card.isVisible());
        check(folder.count() == 0);

        editor.clickRecord();
        check(plugin.recording.isRecording());
        editor.play(1.2, &music);
        editor.save("recording" + getSize(width));
        check(editor.indicator.isVisible());
        check(editor.indicator.getStopButton().isVisible());
        check(editor.indicator.getText() == "0:01");

        // The panel's button says Stop now. Saved at once.
        editor.clickRecord();
        check(!plugin.recording.isRecording());
        check(areComplete(folder, 1));
        check(folder.count() == 1);

        editor.drawFrame();
        editor.save("saved" + getSize(width));
        check(!editor.indicator.isVisible());
        check(editor.card.isVisible());
        check(editor.isInside(editor.card));
        check(plugin.recording.getProblem().empty());

        auto info = list(folder).front().info;
        check(lasts(info, 1.2));
        check(editor.card.getName() == info.getName());
        check(editor.card.getLength() == "0:01");

        editor.click(editor.card.getDismissButton());
        editor.drawFrame();
        check(!editor.card.isVisible());
        check(areComplete(folder, 1));
    }
};

auto tPanelBox = test("EditorRecording/choosesASceneWithTheMouse") = []
{
    if (!canDraw())
        return;

    auto folder = TestFolder {};
    auto plugin = RecordingPlugin {folder};
    auto editor = RecordingEditor {plugin, 960.f, 600.f};
    auto& scenes = *editor.find<eacp::UI::ComboBox>(editor.panel);
    editor.letPass(0.5);
    editor.choose(scenes, scenes.getItemText(1));
    check(scenes.getSelectedIndex() == 1);
};

auto tHiddenPanel = test("EditorRecording/stopsFromTheIndicator") = []
{
    if (!canDraw())
        return;

    auto folder = TestFolder {};
    auto plugin = RecordingPlugin {folder};
    auto editor = RecordingEditor {plugin, 480.f, 300.f};
    editor.clickRecord();
    editor.press(eacp::Graphics::KeyCode::H);
    editor.play(0.5);
    editor.save("recording-hidden-panel-480x300");
    check(!editor.panel.isVisible());
    check(editor.indicator.isVisible());
    check(editor.isInside(editor.indicator));

    editor.click(editor.indicator.getStopButton());
    editor.drawFrame();
    check(!plugin.recording.isRecording());
    check(editor.card.isVisible());

    // The next recording takes the card's place.
    plugin.recording.start();
    editor.drawFrame();
    check(!editor.card.isVisible());
    check(editor.indicator.isVisible());
    plugin.recording.stop();
    check(areComplete(folder, 2));
};

auto tReopens = test("EditorRecording/goesOnWhileTheEditorIsClosed") = []
{
    if (!canDraw())
        return;

    auto folder = TestFolder {};
    auto plugin = RecordingPlugin {folder};
    auto music = Music {};

    {
        auto editor = RecordingEditor {plugin, 480.f, 300.f};
        editor.clickRecord();
        editor.play(0.5, &music);
    }

    check(plugin.recording.isRecording());
    playAlone(plugin, music, 0.7);

    auto again = RecordingEditor {plugin, 480.f, 300.f};
    check(plugin.recording.isRecording());
    check(again.indicator.isVisible());
    check(again.indicator.getText() == "0:01");

    again.clickRecord();
    again.drawFrame();
    check(again.card.isVisible());
    check(areComplete(folder, 1));
    check(lasts(list(folder).front().info, 1.2));
};

auto tNotRemoved = test("EditorRecording/goesOnWhenTheEditorIsOnlyDestroyed") = []
{
    if (!canDraw())
        return;

    auto folder = TestFolder {};
    auto plugin = RecordingPlugin {folder};
    auto editor = plugin.createEditor();
    editor->view().setBounds({0.f, 0.f, 480.f, 300.f});
    editor->onAttached();
    plugin.recording.start();
    editor.reset();
    check(plugin.recording.isRecording());
    plugin.recording.stop();
    check(areComplete(folder, 1));
};

auto tTwoEditors = test("EditorRecording/showsInEveryEditor") = []
{
    if (!canDraw())
        return;

    auto folder = TestFolder {};
    auto plugin = RecordingPlugin {folder};
    auto editor = RecordingEditor {plugin, 480.f, 300.f};

    {
        auto other = RecordingEditor {plugin, 480.f, 300.f};
        editor.clickRecord();
        other.drawFrame();
        check(other.indicator.isVisible());
    }

    check(plugin.recording.isRecording());
    auto other = RecordingEditor {plugin, 480.f, 300.f};
    check(other.indicator.isVisible());

    other.click(other.indicator.getStopButton());

    for (auto* each: {&editor, &other})
    {
        each->drawFrame();
        check(!each->indicator.isVisible());
        check(each->card.isVisible());
    }

    editor.click(editor.card.getDismissButton());

    for (auto* each: {&editor, &other})
    {
        each->drawFrame();
        check(!each->card.isVisible());
    }

    check(areComplete(folder, 1));
};

auto tInterrupted = test("EditorRecording/keepsWhatAnotherRateInterrupts") = []
{
    if (!canDraw())
        return;

    auto folder = TestFolder {};
    auto plugin = RecordingPlugin {folder};
    auto music = Music {};
    auto editor = RecordingEditor {plugin, 480.f, 300.f};
    editor.clickRecord();
    editor.play(0.5, &music);
    changeRate(plugin, music);
    editor.drawFrame();
    check(!plugin.recording.isRecording());
    check(editor.card.isVisible());
    check(plugin.recording.getProblem().empty());
    check(areComplete(folder, 1));
};

auto tInterruptedAlone =
    test("EditorRecording/keepsWhatIsInterruptedWithoutAnEditor") = []
{
    if (!canDraw())
        return;

    // With the host's event loop, and in a host that runs none.
    for (auto hasEventLoop: {true, false})
    {
        auto folder = TestFolder {};
        auto plugin = RecordingPlugin {folder};
        auto music = Music {};

        {
            auto editor = RecordingEditor {plugin, 480.f, 300.f};
            editor.clickRecord();
            editor.play(0.3, &music);
        }

        changeRate(plugin, music);
        check(plugin.recording.isRecording());

        if (hasEventLoop)
        {
            waitFor(0.8);
            check(!plugin.recording.isRecording());
        }

        auto again = RecordingEditor {plugin, 480.f, 300.f};
        check(!plugin.recording.isRecording());
        check(!again.indicator.isVisible());
        check(again.card.isVisible());
        check(areComplete(folder, 1));

        // At the new rate.
        again.clickRecord();
        again.drawFrame();
        check(plugin.recording.isRecording());
    }
};

auto tFailedStart = test("EditorRecording/showsWhyItCouldNotStart") = []
{
    if (!canDraw())
        return;

    auto folder = TestFolder {};
    auto plugin = RecordingPlugin {folder};
    auto editor = RecordingEditor {plugin, 480.f, 300.f};
    editor.clickRecord();
    editor.clickRecord();
    editor.drawFrame();
    check(editor.card.isVisible());

    // A file where the folder should be.
    eacp::Files::writeFile(folder / "file", "text");
    plugin.recording.setFolder(folder / "file");
    editor.clickRecord();
    editor.drawFrame();
    editor.save("problem-480x300");
    check(!plugin.recording.isRecording());
    check(editor.indicator.isVisible());
    check(!editor.indicator.getStopButton().isVisible());
    check(editor.indicator.getText().starts_with("The folder for recordings"));
    check(editor.isInside(editor.indicator));
    check(!editor.card.isVisible());

    editor.letPass(7.0);

    // The last recording is still there.
    check(!editor.indicator.isVisible());
    check(plugin.recording.getProblem().empty());
    check(editor.card.isVisible());
};

auto tGoneFile = test("EditorRecording/saysThatTheFileIsGone") = []
{
    if (!canDraw())
        return;

    auto folder = TestFolder {};
    auto plugin = RecordingPlugin {folder};
    auto editor = RecordingEditor {plugin, 480.f, 300.f};
    editor.clickRecord();

    if (!eacp::Files::removeFile(list(folder).front().info.path))
        return;

    editor.clickRecord();
    editor.drawFrame();
    check(!plugin.recording.isRecording());
    check(editor.indicator.isVisible());
    check(!editor.card.isVisible());
};

auto tPluginGone = test("EditorRecording/keepsTheRecordingWhenThePluginGoes") = []
{
    if (!canDraw())
        return;

    enum class Stage
    {
        Recording,
        Interrupted,
        InterruptedAndNoticed,
        Saved
    };

    for (auto stage: {Stage::Recording,
                      Stage::Interrupted,
                      Stage::InterruptedAndNoticed,
                      Stage::Saved})
    {
        auto folder = TestFolder {};
        auto plugin = std::optional<RecordingPlugin> {};
        plugin.emplace(folder);
        auto music = Music {};

        {
            auto editor = RecordingEditor {*plugin, 480.f, 300.f};
            editor.clickRecord();
            editor.play(0.2, &music);
        }

        if (stage == Stage::Saved)
            plugin->recording.stop();
        else if (stage != Stage::Recording)
            changeRate(*plugin, music);

        // Long enough for the timer, and no time for what it then asks for.
        if (stage == Stage::InterruptedAndNoticed)
            eacp::Time::sleep(eacp::Time::MS {400});

        plugin.reset();
        waitFor(0.4);
        check(areComplete(folder, 1));
    }
};

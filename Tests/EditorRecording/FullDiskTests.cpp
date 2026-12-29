#include "../Common/FileSizeLimit.h"
#include "RecordingEditor.h"

#include <memory>

using namespace nano;
using namespace ShaderVST;

namespace
{
constexpr auto fullDiskText = "The recording ended early";

// More than fits, with some to spare for whatever the audio looks like.
void playUntilFull(VisualizerPlugin& plugin, Music& music)
{
    for (auto frame = 0; frame < 300 && !plugin.performance.isInterrupted(); ++frame)
    {
        music.play(plugin);
        eacp::Time::sleep(eacp::Time::MS {3});
    }

    check(plugin.performance.isInterrupted());
}

void checkIsKept(const TestFolder& folder)
{
    auto listed = list(folder);
    check(listed.size() == 1);
    check(listed.front().problem.empty());
    check(!listed.front().info.isComplete);
    check(!listed.front().isBeingRecorded);
    check(listed.front().info.numFrames > 0);
}
} // namespace

auto tWithEditor = test("EditorRecording/reportsAFullDisk") = []
{
    if (!canDraw())
        return;

    auto folder = TestFolder {};
    auto plugin = RecordingPlugin {folder};
    auto music = Music {};
    auto editor = RecordingEditor {plugin, 480.f, 300.f};

    {
        auto limit = FileSizeLimit {600000};
        editor.clickRecord();
        playUntilFull(plugin, music);
        editor.drawFrame();
    }

    editor.save("full-disk-480x300");
    check(!plugin.recording.isRecording());
    check(editor.indicator.isVisible());
    check(editor.indicator.getText().starts_with(fullDiskText));
    check(!editor.card.isVisible());
    checkIsKept(folder);

    // Then where to find what was kept.
    for (auto frame = 0; frame < 7 * framesPerSecond; ++frame)
        editor.drawFrame();

    check(!editor.indicator.isVisible());
    check(editor.card.isVisible());
};

auto tMovie = test("Movies/reportAFullDisk") = []
{
    if (!canDraw() || !MovieRender::isSupported())
        return;

    auto folder = TestFolder {};
    auto plugin = RecordingPlugin {folder};
    auto music = Music {};
    auto editor = RecordingEditor {plugin, 480.f, 300.f};
    editor.clickRecord();
    editor.play(1.0, &music);
    editor.clickRecord();
    editor.drawFrame();

    {
        auto limit = FileSizeLimit {100000};
        editor.click(editor.card.getMovieControls().getMakeButton());
        check(plugin.movies.isMaking());

        for (auto attempt = 0; attempt < 6 && plugin.movies.isMaking(); ++attempt)
            editor.drawUntil([&] { return !plugin.movies.isMaking(); });

        editor.drawFrame();
    }

    // In the card's place, which then offers it again.
    editor.save("movie-full-disk-480x300");
    check(editor.indicator.isVisible());
    check(editor.indicator.getText().starts_with("The movie could not be"));
    check(eacp::Files::listFiles(folder / "Movies").size() == 0);

    for (auto frame = 0; frame < 7 * framesPerSecond; ++frame)
        editor.drawFrame();

    check(editor.card.isVisible());
    check(editor.card.getMovieControls().getMakeButton().isVisible());
};

auto tWithoutEditor = test("EditorRecording/reportsAFullDiskOnceAnEditorOpens") = []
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
            auto limit = FileSizeLimit {600000};
            plugin.recording.start();
            playUntilFull(plugin, music);

            if (hasEventLoop)
                waitFor(0.8);
        }

        check(plugin.recording.isRecording() == !hasEventLoop);

        auto editor = RecordingEditor {plugin, 480.f, 300.f};
        check(!plugin.recording.isRecording());
        check(editor.indicator.isVisible());
        check(editor.indicator.getText().starts_with(fullDiskText));
        checkIsKept(folder);
    }
};

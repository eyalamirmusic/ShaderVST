#include "RecordingEditor.h"

#include <ShaderVST/Performance/PerformanceWriter.h>

#include <eacp/Core/Utils/Files.h>

#include <iostream>
#include <memory>
#include <optional>

using namespace nano;
using namespace ShaderVST;

namespace
{
using Mode = RecordingRow::Mode;
using Names = std::vector<std::string>;

struct Sample
{
    std::string name;
    std::int64_t creationTime = 0;
    int seconds = 10;
    bool isFinished = true;
};

void write(const TestFolder& folder, const Sample& sample)
{
    auto start = PerformanceFile::Start {.creationTime = sample.creationTime,
                                         .controls = {{"scene", 0.f, "spectrum"}}};
    auto writer = PerformanceWriter {folder / (sample.name + ".shadervst"), start};
    auto silence = std::vector<float>(48000);
    auto channels = std::array {silence.data(), silence.data()};

    for (auto second = 0; second < sample.seconds; ++second)
        writer.addAudio(channels.data(), 48000);

    if (sample.isFinished)
        writer.finish();
}

void writeMany(const TestFolder& folder, int number)
{
    constexpr auto scenes = std::array {"Spectrum", "Hi-Fi", "Waveform", "Tunnel"};

    for (auto n = 0; n < number; ++n)
    {
        auto scene = std::string {scenes[static_cast<std::size_t>(n) % 4]};
        auto clock = std::to_string(100 + n % 60).substr(1);
        auto hour = std::to_string(10 + n / 60);
        write(folder,
              {.name = scene + " 2026-12-28 " + hour + "." + clock,
               .creationTime = n + 1,
               .seconds = 5 + n * 37 % 600});
    }
}

std::string getSize(float width)
{
    return width == 960.f ? "-960x600" : "-480x300";
}

void scrollByWheel(RecordingEditor& editor, float points)
{
    auto event = eacp::Graphics::MouseEvent {};
    event.pos = editor.getCentre(editor.recordings.getScrollPanel());
    event.delta = {0.f, points};
    event.preciseScrolling = true;
    editor.host.mouseWheel(event);
    editor.drawFrame();
}
} // namespace

auto tEmpty = test("RecordingsList/saysThatItIsEmpty") = []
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
        editor.openRecordings();
        editor.play(0.1, &music);
        editor.save("list-empty" + getSize(width));
        check(editor.recordings.getRows().empty());
        check(editor.isInside(editor.recordings));

        // The panel comes back.
        editor.click(editor.recordings.getCloseButton());
        editor.play(0.3);
        check(!editor.recordings.isOpen());
        check(editor.panel.isVisible());

        editor.openRecordings();
        editor.press(eacp::Graphics::KeyCode::Escape);
        check(!editor.recordings.isOpen());

        // A folder that is not there yet.
        plugin.recording.setFolder(folder / "missing");
        editor.play(0.3);
        editor.openRecordings();
        check(editor.recordings.getRows().empty());
    }
};

auto tOrder = test("RecordingsList/listsTheNewestFirst") = []
{
    if (!canDraw())
        return;

    auto folder = TestFolder {};
    write(folder, {.name = "Oldest", .creationTime = 1, .seconds = 5});
    write(folder, {.name = "Newest", .creationTime = 30, .seconds = 65});
    write(folder, {.name = "Middle", .creationTime = 20, .seconds = 3661});

    auto plugin = RecordingPlugin {folder};
    auto editor = RecordingEditor {plugin, 480.f, 300.f};
    editor.openRecordings();
    check(editor.getNames() == Names {"Newest", "Middle", "Oldest"});
    check(editor.getRow(0).getDetail() == "1:05");
    check(editor.getRow(1).getDetail() == "1:01:01");
    check(editor.getRow(2).getDetail() == "0:05");

    // Another instance adds one.
    write(folder, {.name = "Later", .creationTime = 40});
    check(editor.drawUntil([&] { return editor.recordings.getRows().size() == 4; }));
    check(editor.getNames().front() == "Later");
};

auto tScroll = test("RecordingsList/scrollsALongList") = []
{
    if (!canDraw())
        return;

    for (auto width: {960.f, 480.f})
    {
        auto folder = TestFolder {};
        writeMany(folder, 40);
        auto plugin = RecordingPlugin {folder};
        auto music = Music {};
        auto editor = RecordingEditor {plugin, width, width * 0.625f};
        editor.play(0.5, &music);
        editor.openRecordings();
        editor.play(0.1, &music);
        editor.save("list-full" + getSize(width));
        check(editor.recordings.getRows().size() == 40);
        check(editor.isInside(editor.recordings));
        check(editor.getRow(0).isVisible());
        check(!editor.getRow(39).isVisible());

        auto& scroll = editor.recordings.getScrollPanel();
        scrollByWheel(editor, -60.f);
        check(scroll.getScrollPosition() > 0.f);

        scrollByWheel(editor, -100000.f);
        editor.save("list-end" + getSize(width));
        check(!editor.getRow(0).isVisible());
        check(editor.getRow(39).isVisible());

        // The last row ends where the list does, and its buttons can be reached.
        auto& last = editor.getRow(39);
        auto end = last.localPointToRoot({0.f, last.getHeight()}).y;
        auto listEnd = scroll.localPointToRoot({0.f, scroll.getHeight()}).y;
        check(std::abs(end - listEnd) < 1.f);
        editor.click(last.getDeleteButton());
        check(last.getMode() == Mode::ConfirmingDeletion);

        // It is the first that was made. The rest moves up.
        editor.click(last.getConfirmButton());
        editor.drawFrame();
        check(editor.recordings.getRows().size() == 39);
        check(editor.getRow(38).isVisible());
        check(folder.count() == 39);
    }
};

auto tDelete = test("RecordingsList/deletesOnlyWhatIsConfirmed") = []
{
    if (!canDraw())
        return;

    for (auto width: {960.f, 480.f})
    {
        auto folder = TestFolder {};
        writeMany(folder, 4);
        auto plugin = RecordingPlugin {folder};
        auto music = Music {};
        auto editor = RecordingEditor {plugin, width, width * 0.625f};
        editor.play(0.5, &music);
        editor.openRecordings();

        auto kept = editor.getNames();
        auto& row = editor.getRow(1);
        auto path = row.getEntry().info.path;
        editor.click(row.getDeleteButton());
        editor.play(0.1, &music);
        editor.save("list-deleting" + getSize(width));
        check(row.getMode() == Mode::ConfirmingDeletion);
        check(folder.count() == 4);

        // The second click of a double-click.
        editor.click(row.getCancelButton());
        check(row.getMode() == Mode::Shown);
        check(folder.count() == 4);

        // Nor does closing the list leave the question there.
        editor.click(row.getDeleteButton());
        editor.click(editor.recordings.getCloseButton());
        editor.play(0.3);
        editor.openRecordings();
        check(editor.getRow(1).getMode() == Mode::Shown);

        editor.click(editor.getRow(1).getDeleteButton());
        editor.click(editor.getRow(1).getConfirmButton());
        check(!eacp::Files::exists(path));
        editor.drawFrame();
        kept.erase(kept.begin() + 1);
        check(editor.getNames() == kept);

        // And it stays away.
        editor.play(0.3);
        check(editor.getNames() == kept);
        check(folder.count() == 3);
    }
};

auto tKeepWhereDeleteWas = test("RecordingRow/keepsOnADoubleClickOnDelete") = []
{
    auto entry = ListedPerformance {};
    entry.info.path = "Take.shadervst";
    entry.info.isComplete = true;
    auto folder = TestFolder {};
    auto plugin = RecordingPlugin {folder};
    auto row = RecordingRow {entry, plugin.movies};
    row.setBounds({0.f, 0.f, 440.f, RecordingRow::height});
    auto deleteBounds = row.getDeleteButton().getBounds();
    row.setMode(Mode::ConfirmingDeletion);
    check(row.getCancelButton().getBounds().x == deleteBounds.x);
    check(row.getCancelButton().getBounds().w == deleteBounds.w);
};

auto tRename = test("RecordingsList/renames") = []
{
    if (!canDraw())
        return;

    auto folder = TestFolder {};
    write(folder, {.name = "One", .creationTime = 1});
    write(folder, {.name = "Two", .creationTime = 2});
    auto plugin = RecordingPlugin {folder};
    auto editor = RecordingEditor {plugin, 480.f, 300.f};
    editor.openRecordings();

    auto& row = editor.getRow(0);
    editor.click(row.getRenameButton());
    editor.drawFrame();
    editor.save("list-renaming-480x300");
    check(row.getMode() == Mode::Renaming);
    check(row.getNameEditor().hasKeyboardFocus());
    check(row.getNameEditor().getText() == "Two");

    // Escape gives up, and leaves the list open.
    row.getNameEditor().setText("Wrong");
    editor.press(eacp::Graphics::KeyCode::Escape);
    check(row.getMode() == Mode::Shown);
    check(editor.recordings.isOpen());

    // Taken.
    editor.click(row.getRenameButton());
    row.getNameEditor().setText("One");
    editor.press(eacp::Graphics::KeyCode::Return);
    editor.drawFrame();
    editor.save("list-name-taken-480x300");
    check(row.getMode() == Mode::Renaming);
    check(!editor.recordings.getMessage().empty());
    check(eacp::Files::isFile(folder / "Two.shadervst"));

    // What no file may be called is left out.
    row.getNameEditor().setText(" ../My: take. ");
    editor.click(row.getConfirmButton());
    editor.play(0.3);
    check(editor.recordings.getMessage().empty());
    check(editor.getNames() == Names {"My take", "One"});
    check(eacp::Files::isFile(folder / "My take.shadervst"));
    check(folder.count() == 2);

    // The keys are the picture's again.
    check(!row.getNameEditor().hasKeyboardFocus());
};

auto tDamaged = test("RecordingsList/showsWhatIsDamagedOrCutShort") = []
{
    if (!canDraw())
        return;

    for (auto width: {960.f, 480.f})
    {
        auto folder = TestFolder {};
        write(folder, {.name = "Fine", .creationTime = 1});
        write(folder, {.name = "Cut", .creationTime = 2, .isFinished = false});
        eacp::Files::writeFile(folder / "Damaged.shadervst", "SVSTPERF nothing");
        eacp::Files::writeFile(folder / "Empty.shadervst", "");
        eacp::Files::createDirectories(folder / "Folder.shadervst");

        auto plugin = RecordingPlugin {folder};
        auto other = RecordingPlugin {folder};
        other.recording.start();

        auto editor = RecordingEditor {plugin, width, width * 0.625f};
        editor.openRecordings();
        editor.save("list-damaged" + getSize(width));
        check(editor.recordings.getRows().size() == 5);

        // Another instance's.
        auto& recorded = editor.getRow(0);
        check(recorded.getEntry().isBeingRecorded);
        check(recorded.getDetail() == "Recording now");
        check(!recorded.getDeleteButton().isVisible());
        check(!recorded.getRenameButton().isVisible());
        auto path = recorded.getEntry().info.path;
        check(!deletePerformance(path));

        auto& cut = editor.getRow(1);
        check(cut.getEntry().info.getName() == "Cut");
        check(cut.getDetail() == "0:09, ended early");
        check(cut.getRenameButton().isVisible());

        for (auto index: {3, 4})
        {
            auto& damaged = editor.getRow(static_cast<std::size_t>(index));
            check(!damaged.getEntry().problem.empty());
            check(!damaged.getRenameButton().isVisible());
        }

        for (auto index: {4, 3, 1})
        {
            auto& row = editor.getRow(static_cast<std::size_t>(index));

            // Within reach.
            editor.recordings.getScrollPanel().setScrollPosition(row.getBounds().y);
            editor.drawFrame();
            editor.click(row.getDeleteButton());
            editor.click(row.getConfirmButton());
            editor.drawFrame();
        }

        check(editor.recordings.getRows().size() == 2);

        // Once it has ended it is a recording like any other.
        other.recording.stop();
        check(editor.drawUntil(
            [&] { return !editor.getRow(0).getEntry().isBeingRecorded; }));
        check(editor.getRow(0).getEntry().info.path == path);
        check(editor.getRow(0).getDeleteButton().isVisible());
        check(areComplete(folder, 2));
    }
};

auto tFromCard = test("RecordingsList/opensFromTheCard") = []
{
    if (!canDraw())
        return;

    auto folder = TestFolder {};
    write(folder, {.name = "Old", .creationTime = 1});
    auto plugin = RecordingPlugin {folder};
    auto editor = RecordingEditor {plugin, 480.f, 300.f};
    editor.clickRecord();
    editor.play(0.2);

    // The list goes below the indicator, and shows no way to delete what runs.
    editor.openRecordings();
    editor.save("list-recording-480x300");
    check(editor.isInside(editor.recordings));
    check(editor.recordings.getBounds().y
          >= editor.indicator.getBounds().y + editor.indicator.getHeight());
    check(!editor.getRow(0).getDeleteButton().isVisible());
    editor.click(editor.recordings.getCloseButton());

    editor.click(editor.indicator.getStopButton());
    editor.drawFrame();
    check(editor.card.isVisible());
    auto name = plugin.recording.getSaved()->getName();

    editor.click(editor.card.getRecordingsButton());
    check(editor.drawUntil(
        [&]
        {
            return editor.recordings.getRows().size() == 2
                   && editor.getRow(0).getDeleteButton().isVisible();
        }));
    check(!editor.card.isVisible());
    check(editor.getNames() == Names {name, "Old"});
};

auto tMany = test("RecordingsList/staysQuickWithManyFiles") = []
{
    if (!canDraw())
        return;

    auto folder = TestFolder {};
    writeMany(folder, 600);
    auto plugin = RecordingPlugin {folder};
    auto editor = RecordingEditor {plugin, 480.f, 300.f};
    auto longest = 0.0;
    editor.click(editor.panel.getRecordingsButton());

    check(editor.drawUntil(
        [&]
        {
            auto clock = eacp::Time::Stopwatch {};
            editor.host.advanceAnimations(1.0 / framesPerSecond);
            waitFor(0.001);
            longest = std::max(longest, clock.elapsedMilliseconds());
            return !editor.recordings.getRows().empty();
        }));

    check(editor.recordings.getRows().size() == 600);
    std::cout << "  600 files held the interface up for at most " << longest << " ms"
              << std::endl;
    check(longest < 100.0);
};

auto tDestroyed = test("RecordingsList/canGoAtAnyTime") = []
{
    if (!canDraw())
        return;

    enum class Stage
    {
        Reading,
        Asking,
        Renaming,
        Deleted
    };

    for (auto stage:
         {Stage::Reading, Stage::Asking, Stage::Renaming, Stage::Deleted})
    {
        auto folder = TestFolder {};
        writeMany(folder, 50);
        auto plugin = std::optional<RecordingPlugin> {};
        plugin.emplace(folder);

        {
            auto editor = RecordingEditor {*plugin, 480.f, 300.f};

            if (stage == Stage::Reading)
            {
                editor.click(editor.panel.getRecordingsButton());
                editor.drawFrame();
            }
            else
            {
                editor.openRecordings();
                auto& row = editor.getRow(0);
                editor.click(stage == Stage::Renaming ? row.getRenameButton()
                                                      : row.getDeleteButton());

                if (stage == Stage::Deleted)
                    editor.click(row.getConfirmButton());
            }
        }

        plugin.reset();
        waitFor(0.2);
        check(areComplete(folder, stage == Stage::Deleted ? 49 : 50));
    }
};

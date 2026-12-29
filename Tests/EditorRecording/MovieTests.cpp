#include "../Common/MovieFrames.h"
#include "../MovieRender/TestPerformance.h"
#include "RecordingEditor.h"

#include <Visualizer/MovieFile.h>

#include <eacp/Core/Threads/ThreadPool.h>
#include <eacp/Core/Utils/StdPath.h>

#include <memory>
#include <optional>
#include <utility>

using namespace nano;
using namespace ShaderVST;
namespace Files = eacp::Files;
using eacp::FilePath;
using State = MovieControls::State;
using Mode = RecordingRow::Mode;

namespace
{
constexpr auto takeName = "Tunnel 2026-12-28 14.20";
constexpr auto secondFrames = 48000;

// A folder with one recording, and room for its movie.
struct Studio
{
    explicit Studio(int seconds = 1)
    {
        TestPerformance {.numFrames = seconds * secondFrames}.write(take);
    }

    FilePath getMovies() const { return folder / "Movies"; }

    // Also half-made ones.
    int countMovies() const { return Files::listFiles(getMovies()).size(); }

    TestFolder folder;
    FilePath take = folder / (std::string {takeName} + ".shadervst");
};

std::string getSize(float width)
{
    return width == 960.f ? "-960x600" : "-480x300";
}

bool drawUntil(RecordingEditor& editor, const std::function<bool()>& isDone)
{
    for (auto attempt = 0; attempt < 6; ++attempt)
        if (editor.drawUntil(isDone))
            return true;

    return false;
}

bool drawUntilState(RecordingEditor& editor, MovieControls& controls, State state)
{
    if (drawUntil(editor, [&] { return controls.getState() == state; }))
        return true;

    std::cout << "  The editor says: \"" << editor.recordings.getMessage() << "\""
              << std::endl;
    return false;
}

// Until the render is well under way.
void startMaking(RecordingEditor& editor, MovieControls& controls)
{
    editor.click(controls.getMakeButton());
    check(editor.plugin.movies.isMaking());
    check(drawUntil(editor,
                    [&]
                    {
                        return editor.plugin.movies.getProgress() > 0.05
                               || !editor.plugin.movies.isMaking();
                    }));
    check(controls.getState() == State::Making);

    // For a second click of a double-click to do no harm.
    editor.play(0.5);
}

void make(RecordingEditor& editor, MovieControls& controls)
{
    editor.click(controls.getMakeButton());
    check(drawUntilState(editor, controls, State::Ready));
    editor.play(0.5);
}

FilePath getOnlyMovie(const Studio& studio)
{
    auto files = Files::listFiles(studio.getMovies());
    check(files.size() == 1);
    return files.size() == 1 ? files[0] : FilePath {};
}

void checkIsMovie(const FilePath& path, int numFrames)
{
    auto movie = decode(path);
    check(movie.count == numFrames);
    check(movie.width == 1920 && movie.height == 1080);
}

bool isReadableName(const std::string& name)
{
    return name.ends_with(".mp4") && !name.starts_with("eacp")
           && name.find_first_of("<>:\"/\\|?*") == std::string::npos;
}

// A dialog that stays open until the test answers.
struct SaveDialog
{
    void attachTo(MovieControls& controls)
    {
        controls.actions.chooseSaveFile = [this](const auto& options, auto onChosen)
        {
            ++numOpened;
            suggestedName = options.suggestedName;
            answer = onChosen;
        };
    }

    int numOpened = 0;
    std::string suggestedName;
    eacp::Apps::FileChosenCallback answer;
};

struct DragSystem
{
    void attachTo(MovieControls& controls)
    {
        controls.actions.startFileDrag =
            [this](eacp::UI::Component&, const auto& draggedPaths, const auto&)
        {
            ++numDrags;
            paths = draggedPaths;
            return canDrag;
        };
    }

    bool canDrag = true;
    int numDrags = 0;
    eacp::Vector<std::string> paths;
};

void dragOut(RecordingEditor& editor, MovieControls& controls)
{
    auto from = editor.getCentre(controls.getDragArea());
    editor.click(from, {from.x - 40.f, from.y + 60.f});
}

void waitUntilSaved(RecordingEditor& editor, MovieControls& controls)
{
    check(drawUntil(editor, [&] { return !controls.isSaving(); }));
}

bool isMovieTest()
{
    return canDraw() && MovieRender::isSupported();
}
} // namespace

auto tRow = test("Movies/areMadeFromTheRow") = []
{
    if (!isMovieTest())
        return;

    for (auto width: {960.f, 480.f})
    {
        auto studio = Studio {3};
        TestPerformance {}.write(studio.folder / "Another take.shadervst");
        auto plugin = RecordingPlugin {studio.folder};
        auto music = Music {};
        auto editor = RecordingEditor {plugin, width, width * 0.625f};
        editor.play(0.5, &music);
        editor.openRecordings();
        editor.save("movie-row-before" + getSize(width));

        auto isTake = editor.getNames().front() == takeName;
        auto& row = editor.getRow(isTake ? 0 : 1);
        auto& other = editor.getRow(isTake ? 1 : 0);
        auto& controls = row.getMovieControls();
        check(controls.getState() == State::CanMake);
        check(controls.getMakeButton().isVisible());
        check(row.getDetail() == "0:03");

        startMaking(editor, controls);
        editor.play(0.1, &music);
        editor.save("movie-row-making" + getSize(width));
        check(controls.getCancelButton().isVisible());
        check(row.getDetail().starts_with("Making movie, "));

        // One at a time.
        check(other.getMovieControls().getState() == State::Waiting);
        check(!other.getMovieControls().getMakeButton().isVisible());

        check(drawUntilState(editor, controls, State::Ready));
        editor.play(0.1, &music);
        editor.save("movie-row-ready" + getSize(width));
        check(controls.getSaveButton().isVisible());
        check(controls.getDragArea().isVisible());
        check(!controls.getMakeButton().isVisible());
        check(row.getDetail() == "0:03  Movie ready");
        check(other.getMovieControls().getState() == State::CanMake);

        auto movie = getOnlyMovie(studio);
        check(movie.fileName() == std::string {takeName} + ".mp4");
        checkIsMovie(movie, 180);

        // Its movie goes with it.
        editor.click(row.getDeleteButton());
        editor.play(0.1, &music);
        editor.save("movie-row-deleting" + getSize(width));
        check(row.getDetail() == "Delete it and its movie for good?");
        editor.click(row.getCancelButton());
        check(studio.countMovies() == 1);
        editor.click(row.getDeleteButton());
        editor.click(row.getConfirmButton());
        check(studio.countMovies() == 0);
        check(!Files::exists(studio.take));
    }
};

auto tCard = test("Movies/areMadeFromTheCard") = []
{
    if (!isMovieTest())
        return;

    for (auto width: {960.f, 480.f})
    {
        auto folder = TestFolder {};
        auto plugin = RecordingPlugin {folder};
        auto music = Music {};
        auto editor = RecordingEditor {plugin, width, width * 0.625f};
        editor.play(0.3, &music);
        editor.clickRecord();
        editor.play(1.5, &music);
        editor.clickRecord();
        editor.play(0.1, &music);

        auto& card = editor.card;
        auto& controls = card.getMovieControls();
        editor.save("movie-card-before" + getSize(width));
        check(card.getTitle() == "Recording saved");
        check(controls.getState() == State::CanMake);
        check(card.getBounds().y + card.getHeight() <= editor.panel.getBounds().y);

        startMaking(editor, controls);
        editor.save("movie-card-making" + getSize(width));
        check(card.getTitle().starts_with("Making movie, "));

        check(drawUntilState(editor, controls, State::Ready));
        editor.save("movie-card-ready" + getSize(width));
        check(card.getTitle() == "Movie ready");

        auto info = list(folder).front().info;
        auto movies = Files::listFiles(folder / "Movies");
        check(movies.size() == 1);
        check(movies[0].fileName() == info.getName() + ".mp4");
        auto numFrames = decode(movies[0]).count;
        check(std::abs(numFrames - info.getSeconds() * 60.0) <= 1.0);

        // It is the row's too.
        editor.click(card.getRecordingsButton());
        check(editor.drawUntil([&] { return editor.recordings.hasRead(); }));
        check(editor.getRow(0).getMovieControls().getState() == State::Ready);

        // Neither dismissing the card nor another recording deletes it.
        plugin.recording.start();
        plugin.recording.stop();
        check(Files::isFile(movies[0]));
    }
};

auto tCancel = test("Movies/leaveNothingWhenCancelled") = []
{
    if (!isMovieTest())
        return;

    auto studio = Studio {20};
    auto plugin = RecordingPlugin {studio.folder};
    auto editor = RecordingEditor {plugin, 480.f, 300.f};
    editor.openRecordings();
    auto& controls = editor.getRow(0).getMovieControls();

    // The second click of a double-click.
    editor.click(controls.getMakeButton());
    editor.drawFrame();
    editor.click(controls.getCancelButton());
    check(plugin.movies.isMaking());

    check(drawUntil(editor, [&] { return plugin.movies.getProgress() > 0.05; }));
    auto before = plugin.movies.getProgress();
    editor.play(0.5);
    check(plugin.movies.getProgress() > before);
    check(studio.countMovies() > 0);

    editor.click(controls.getCancelButton());
    editor.play(0.5);
    check(!plugin.movies.isMaking());
    check(controls.getState() == State::CanMake);
    check(studio.countMovies() == 0);
    check(plugin.recording.getProblem().empty());
    check(Files::isFile(studio.take));
};

auto tEditors = test("Movies/goOnWithoutAnEditorAndShowInEveryOne") = []
{
    if (!isMovieTest())
        return;

    auto studio = Studio {8};
    auto plugin = RecordingPlugin {studio.folder};

    {
        auto editor = RecordingEditor {plugin, 480.f, 300.f};
        editor.openRecordings();
        startMaking(editor, editor.getRow(0).getMovieControls());
    }

    auto before = plugin.movies.getProgress();
    waitFor(0.5);
    check(plugin.movies.getProgress() > before);

    auto first = RecordingEditor {plugin, 480.f, 300.f};
    auto second = RecordingEditor {plugin, 960.f, 600.f};

    for (auto* editor: {&first, &second})
    {
        editor->openRecordings();
        check(editor->getRow(0).getMovieControls().getState() == State::Making);
    }

    // Each has its own controls, for the one render.
    for (auto* editor: {&first, &second})
    {
        auto& controls = editor->getRow(0).getMovieControls();
        check(drawUntilState(*editor, controls, State::Ready));
    }

    checkIsMovie(getOnlyMovie(studio), 480);
};

auto tCancelInOther = test("Movies/areCancelledInEveryEditor") = []
{
    if (!isMovieTest())
        return;

    auto studio = Studio {20};
    auto plugin = RecordingPlugin {studio.folder};
    auto first = RecordingEditor {plugin, 480.f, 300.f};
    auto second = RecordingEditor {plugin, 480.f, 300.f};
    first.openRecordings();
    second.openRecordings();
    startMaking(first, first.getRow(0).getMovieControls());
    second.play(0.5);
    second.click(second.getRow(0).getMovieControls().getCancelButton());

    for (auto* editor: {&first, &second})
    {
        editor->drawFrame();
        check(editor->getRow(0).getMovieControls().getState() == State::CanMake);
    }

    waitFor(0.3);
    check(studio.countMovies() == 0);
};

auto tGoneWhileMaking = test("Movies/leaveNothingWhenThePluginGoes") = []
{
    if (!isMovieTest())
        return;

    for (auto isEditorOpen: {false, true})
    {
        auto studio = Studio {20};
        auto plugin = std::optional<RecordingPlugin> {};
        plugin.emplace(studio.folder);
        auto editor = std::optional<RecordingEditor> {};
        editor.emplace(*plugin, 480.f, 300.f);
        editor->openRecordings();
        startMaking(*editor, editor->getRow(0).getMovieControls());

        if (!isEditorOpen)
        {
            editor.reset();
            waitFor(0.2);
        }

        check(plugin->movies.isMaking());
        editor.reset();
        plugin.reset();
        waitFor(0.5);
        check(studio.countMovies() == 0);
        check(Files::isFile(studio.take));
    }
};

auto tDeleted = test("Movies/areNotMadeOfWhatIsDeleted") = []
{
    if (!isMovieTest())
        return;

    // Here, and by another instance.
    for (auto isElsewhere: {false, true})
    {
        auto studio = Studio {3};
        auto plugin = RecordingPlugin {studio.folder};
        auto other = RecordingPlugin {studio.folder};
        auto editor = RecordingEditor {plugin, 480.f, 300.f};
        editor.openRecordings();
        auto& row = editor.getRow(0);
        startMaking(editor, row.getMovieControls());

        if (isElsewhere)
            check(other.movies.deleteRecording(studio.take));
        else
        {
            editor.click(row.getDeleteButton());
            editor.click(row.getConfirmButton());
            check(!plugin.movies.isMaking());
        }

        check(drawUntil(editor, [&] { return !plugin.movies.isMaking(); }));
        editor.play(0.5);
        check(!Files::exists(studio.take));
        check(studio.countMovies() == 0);
        check(editor.recordings.getRows().empty());
    }
};

auto tRenamed = test("Movies/followWhatIsRenamed") = []
{
    if (!isMovieTest())
        return;

    for (auto isElsewhere: {false, true})
    {
        auto studio = Studio {3};
        auto plugin = RecordingPlugin {studio.folder};
        auto other = RecordingPlugin {studio.folder};
        auto editor = RecordingEditor {plugin, 480.f, 300.f};
        editor.openRecordings();
        startMaking(editor, editor.getRow(0).getMovieControls());

        if (isElsewhere)
            other.movies.renameRecording(studio.take, "Mine");
        else
        {
            auto& row = editor.getRow(0);
            editor.click(row.getRenameButton());
            row.getNameEditor().setText("Mine");
            editor.click(row.getConfirmButton());
            editor.drawFrame();
            check(row.getMovieControls().getState() == State::Making);
        }

        check(drawUntil(editor, [&] { return !plugin.movies.isMaking(); }));
        check(drawUntil(editor,
                        [&]
                        {
                            return editor.getNames().front() == "Mine"
                                   && editor.getRow(0).getMovieControls().getState()
                                          == State::Ready;
                        }));
        auto movie = getOnlyMovie(studio);
        check(movie.fileName() == "Mine.mp4");
        checkIsMovie(movie, 180);

        // A host's project may refer to the movie, which stays.
        plugin.movies.renameRecording(studio.folder / "Mine.shadervst", "Yours");
        check(getOnlyMovie(studio) == movie);
        check(plugin.movies.getMovie(studio.folder / "Yours.shadervst") == movie);
    }
};

auto tRestart = test("Movies/areThereAgainAfterARestart") = []
{
    if (!isMovieTest())
        return;

    auto studio = Studio {};

    {
        auto plugin = RecordingPlugin {studio.folder};
        auto editor = RecordingEditor {plugin, 480.f, 300.f};
        editor.openRecordings();
        make(editor, editor.getRow(0).getMovieControls());
    }

    // Under another name too.
    renamePerformance(studio.take, "Renamed");
    auto plugin = RecordingPlugin {studio.folder};
    auto editor = RecordingEditor {plugin, 480.f, 300.f};
    editor.openRecordings();
    auto& controls = editor.getRow(0).getMovieControls();
    check(controls.getState() == State::Ready);

    auto dialog = SaveDialog {};
    dialog.attachTo(controls);
    editor.click(controls.getSaveButton());
    check(dialog.suggestedName == "Renamed.mp4");
};

auto tStale = test("Movies/areNotOfferedWhenStaleOrPartial") = []
{
    if (!isMovieTest())
        return;

    auto studio = Studio {};
    auto plugin = RecordingPlugin {studio.folder};
    auto editor = RecordingEditor {plugin, 480.f, 300.f};
    editor.openRecordings();
    make(editor, editor.getRow(0).getMovieControls());
    auto movie = getOnlyMovie(studio);
    auto content = movie.read();

    auto getState = [&]
    {
        auto again = RecordingPlugin {studio.folder};
        auto fresh = RecordingEditor {again, 480.f, 300.f};
        fresh.openRecordings();
        return fresh.getRow(0).getMovieControls().getState();
    };

    check(getState() == State::Ready);

    // Cut short, and without the last piece, which is ours.
    for (auto size: {content.size() / 2, content.size() - 32, content.size() - 1})
    {
        Files::writeFile(movie, content.substr(0, size));
        check(getState() == State::CanMake);
    }

    // Another recording of the same name.
    Files::writeFile(movie, content);
    check(getState() == State::Ready);
    TestPerformance {.scene = "spectrum"}.write(studio.take);
    check(getState() == State::CanMake);

    // The open editor notices as well. Its movie does not replace the other's.
    auto& controls = editor.getRow(0).getMovieControls();
    check(drawUntilState(editor, controls, State::CanMake));
    editor.play(0.5);
    make(editor, controls);
    check(studio.countMovies() == 2);
    check(movie.read() == content);
    check(isReadableName(plugin.movies.getMovie(studio.take).fileName()));
};

auto tAbandoned = test("Movies/clearAwayWhatACrashLeft") = []
{
    if (!isMovieTest())
        return;

    auto studio = Studio {};
    auto old = studio.getMovies() / "eacp-temp-0123456789abcdef.mp4";
    auto current = studio.getMovies() / "eacp-temp-1123456789abcdef.mp4";
    auto foreign = studio.getMovies() / "Mine.mp4";

    for (auto& path: {old, current, foreign})
        Files::writeFile(path, "movie");

    for (auto& path: {old, foreign})
        std::filesystem::last_write_time(
            eacp::toStdPath(path),
            std::filesystem::file_time_type::clock::now() - std::chrono::hours {48});

    auto plugin = RecordingPlugin {studio.folder};
    plugin.movies.start(studio.take);
    check(!Files::exists(old));
    check(Files::exists(current));
    check(Files::exists(foreign));
};

auto tSaves = test("Movies/areSavedAsAnIdenticalFile") = []
{
    if (!isMovieTest())
        return;

    auto studio = Studio {};
    auto targets = TestFolder {};
    auto existing = targets / "existing.mp4";
    Files::writeFile(existing, "precious");

    auto plugin = RecordingPlugin {studio.folder};
    auto editor = RecordingEditor {plugin, 480.f, 300.f};
    editor.openRecordings();
    auto& row = editor.getRow(0);
    auto& controls = row.getMovieControls();
    auto dialog = SaveDialog {};
    dialog.attachTo(controls);
    make(editor, controls);
    auto movie = getOnlyMovie(studio);

    // Cancelled.
    editor.click(controls.getSaveButton());
    editor.drawFrame();
    check(controls.isSaving());
    check(row.getDetail() == "0:01  Saving the movie...");
    check(dialog.suggestedName == std::string {takeName} + ".mp4");
    dialog.answer({});
    editor.drawFrame();
    check(!controls.isSaving());
    check(controls.getSaveButton().isVisible());
    check(row.getDetail() == "0:01  Movie ready");
    check(editor.recordings.getMessage().empty());
    check(targets.count() == 1);

    // As with a full disk, while the real one copies nothing.
    auto copy = std::exchange(controls.actions.copy,
                              [](const FilePath&, const FilePath& to)
                              { return copyMovie("/nowhere/missing.mp4", to); });
    editor.click(controls.getSaveButton());
    dialog.answer(existing.nativeString());
    waitUntilSaved(editor, controls);
    editor.save("movie-not-saved-480x300");
    check(existing.read() == "precious");
    check(targets.count() == 1);
    check(
        editor.recordings.getMessage().starts_with("The movie could not be saved"));
    check(row.getDetail() == "0:01  Movie ready");

    // At last.
    controls.actions.copy = copy;
    editor.click(controls.getSaveButton());
    dialog.answer(existing.nativeString());
    waitUntilSaved(editor, controls);
    editor.save("movie-saved-480x300");
    check(existing.read() == movie.read());
    check(targets.count() == 1);
    check(row.getDetail() == "0:01  Movie saved");
    check(editor.recordings.getMessage().empty());

    auto shown = FilePath {};
    controls.actions.reveal = [&](const FilePath& file)
    {
        shown = file;
        return true;
    };
    editor.click(controls.getSaveButton());
    check(shown == existing);
    check(dialog.numOpened == 3);

    for (auto frame = 0; frame < 9 * framesPerSecond; ++frame)
        editor.drawFrame();

    check(row.getDetail() == "0:01  Movie ready");
    editor.click(controls.getSaveButton());
    check(dialog.numOpened == 4);
};

auto tSavesAlone = test("Movies/areSavedWhenTheEditorOrPluginGoes") = []
{
    if (!isMovieTest())
        return;

    for (auto isPluginGone: {false, true})
        for (auto isCancelled: {false, true})
        {
            auto studio = Studio {};
            auto targets = TestFolder {};
            auto target = targets / "chosen.mp4";
            auto dialog = SaveDialog {};
            auto plugin = std::make_unique<RecordingPlugin>(studio.folder);

            {
                auto editor = RecordingEditor {*plugin, 480.f, 300.f};
                editor.openRecordings();
                auto& controls = editor.getRow(0).getMovieControls();
                dialog.attachTo(controls);
                make(editor, controls);
                editor.click(controls.getSaveButton());
            }

            check(dialog.numOpened == 1);

            if (dialog.numOpened != 1)
                return;

            if (isPluginGone)
                plugin.reset();

            auto answer = std::exchange(dialog.answer, {});
            answer(isCancelled ? std::nullopt
                               : std::optional {target.nativeString()});
            answer = {};
            eacp::Threads::ThreadPool::shared().waitUntilIdle();
            waitFor(0.1);

            check(Files::exists(target) != isCancelled);
            check(isCancelled || target.read() == getOnlyMovie(studio).read());
        }
};

auto tDrags = test("Movies/areDraggedOnceTheMouseHasMoved") = []
{
    if (!isMovieTest())
        return;

    auto studio = Studio {};
    auto plugin = RecordingPlugin {studio.folder};
    auto editor = RecordingEditor {plugin, 480.f, 300.f};
    editor.openRecordings();
    auto& controls = editor.getRow(0).getMovieControls();
    auto drags = DragSystem {};
    drags.attachTo(controls);
    make(editor, controls);

    editor.click(controls.getDragArea());
    check(drags.numDrags == 0);

    dragOut(editor, controls);
    check(drags.numDrags == 1);
    check(drags.paths.size() == 1);

    if (drags.paths.size() != 1)
        return;

    auto path = FilePath {drags.paths[0]};
    check(Files::isFile(path));
    check(path.isAbsolute());
    check(isReadableName(path.fileName()));
    check(path == getOnlyMovie(studio));

    drags.canDrag = false;
    dragOut(editor, controls);
    editor.drawFrame();
    editor.save("movie-not-dragged-480x300");
    check(editor.recordings.getMessage().starts_with(
        "The movie could not be dragged"));
    check(Files::isFile(path));

    // Somebody else has deleted it. On Windows that has to wait while the list reads it.
    check(drawUntil(editor, [&] { return Files::removeFile(path); }));
    dragOut(editor, controls);
    editor.drawFrame();
    check(drags.numDrags == 2);
    check(editor.recordings.getMessage().starts_with("The movie is gone"));
    check(controls.getState() == State::CanMake);
};

auto tClosesInDrag = test("Movies/canBeDraggedWhileTheEditorCloses") = []
{
    if (!isMovieTest())
        return;

    // As on Windows, where the drag runs an event loop of its own.
    auto studio = Studio {};
    auto plugin = RecordingPlugin {studio.folder};

    {
        auto editor = RecordingEditor {plugin, 480.f, 300.f};
        editor.openRecordings();
        make(editor, editor.getRow(0).getMovieControls());
    }

    auto controls = std::make_unique<MovieControls>(plugin.movies);
    controls->refresh(0.0, studio.take);
    controls->actions.startFileDrag = [&](auto&, const auto&, const auto&)
    {
        controls.reset();
        return false;
    };

    auto onDrag = controls->getDragArea().onDrag;
    onDrag();
    check(controls == nullptr);
    check(plugin.recording.getProblem().empty());
    check(studio.countMovies() == 1);
};

auto tError = test("Movies/sayWhyTheyCouldNotBeMade") = []
{
    if (!isMovieTest())
        return;

    for (auto width: {960.f, 480.f})
    {
        // A message too long for one line of the smallest editor.
        auto studio = Studio {3};
        studio.take = renamePerformance(
            studio.take, "Tunnel 2026-12-28 14.20 with the second chorus");
        auto plugin = RecordingPlugin {studio.folder};
        auto editor = RecordingEditor {plugin, width, width * 0.625f};
        editor.openRecordings();
        auto& controls = editor.getRow(0).getMovieControls();

        // In the middle, where only reading it all finds it.
        auto content = studio.take.read();
        content[content.size() / 2] ^= 0x55;
        Files::writeFile(studio.take, content);

        editor.click(controls.getMakeButton());
        check(plugin.movies.isMaking());
        check(drawUntil(editor, [&] { return !plugin.movies.isMaking(); }));
        editor.save("movie-error" + getSize(width));
        check(editor.recordings.getMessage().ends_with("is damaged."));
        check(controls.getState() == State::CanMake);
        check(!editor.indicator.isVisible());
        check(editor.isInside(editor.recordings));
        check(studio.countMovies() == 0);

        // The next editor shows it too, in the corner.
        auto other = RecordingEditor {plugin, width, width * 0.625f};
        check(other.indicator.isVisible());
        check(other.indicator.getText().ends_with("is damaged."));

        for (auto frame = 0; frame < 7 * framesPerSecond; ++frame)
            editor.drawFrame();

        check(editor.recordings.getMessage().empty());

        // A file where the folder should be.
        plugin.movies.setFolder(studio.take);
        editor.click(controls.getMakeButton());
        editor.drawFrame();
        check(!plugin.movies.isMaking());
        check(editor.recordings.getMessage().starts_with("The folder for movies"));
    }
};

auto tBoth = test("Movies/areMadeWhileSomethingIsRecorded") = []
{
    if (!isMovieTest())
        return;

    auto studio = Studio {4};
    auto plugin = RecordingPlugin {studio.folder};
    auto music = Music {};
    auto editor = RecordingEditor {plugin, 480.f, 300.f};
    editor.openRecordings();
    startMaking(editor, editor.getRow(0).getMovieControls());

    plugin.recording.start();
    editor.play(1.0, &music);
    check(plugin.recording.isRecording());
    plugin.recording.stop();
    check(drawUntil(editor, [&] { return !plugin.movies.isMaking(); }));

    check(areComplete(studio.folder, 2));
    check(plugin.recording.getProblem().empty());
    check(list(studio.folder).front().info.getSeconds() > 0.8);
    checkIsMovie(getOnlyMovie(studio), 240);
};

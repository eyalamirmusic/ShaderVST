#include "../Common/MovieFrames.h"
#include "../MovieRender/TestPerformance.h"
#include "RecordingEditor.h"

#include <Visualizer/MovieFile.h>
#include <Visualizer/RecordingText.h>

#include <eacp/Core/Threads/ThreadPool.h>
#include <eacp/Core/Utils/StdPath.h>

#include <fstream>
#include <iterator>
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
        TestPerformance {.scene = "spectrum", .numFrames = seconds * secondFrames}
            .write(take);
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
    editor.startExport(controls);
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
    editor.startExport(controls);
    check(drawUntilState(editor, controls, State::Ready));
    editor.play(0.5);
}

FilePath getOnlyMovie(const Studio& studio)
{
    auto files = Files::listFiles(studio.getMovies());
    check(files.size() == 1);
    return files.size() == 1 ? files[0] : FilePath {};
}

void checkIsMovie(const FilePath& path,
                  int numFrames,
                  const MovieFormat& format = getMovieFormat())
{
    auto movie = decode(path);
    check(movie.count == numFrames);
    check(movie.width == format.width && movie.height == format.height);
}

constexpr auto smallerMovie =
    MovieFormat {.width = 320, .height = 180, .framesPerSecond = 30};
constexpr auto slowMovie =
    MovieFormat {.width = 480, .height = 270, .framesPerSecond = 30};
constexpr auto clearMovie =
    MovieFormat {.width = 480, .height = 270, .transparentBackground = true};

std::string getReadyText(const MovieFormat& format = getMovieFormat())
{
    return "Movie ready, " + getSettingsText(format);
}

bool waitForMovie(const MovieSession& movies, const std::function<bool()>& isDone)
{
    constexpr auto longestWait = 60000.0;
    auto clock = eacp::Time::Stopwatch {};

    while (movies.isMaking() && !isDone())
    {
        if (clock.elapsedMilliseconds() > longestWait)
            return false;

        waitFor(0.002);
    }

    return true;
}

bool finishMovie(const MovieSession& movies)
{
    return waitForMovie(movies, [] { return false; });
}

void exportMovie(MovieSession& movies,
                 const FilePath& recording,
                 const MovieFormat& format)
{
    movies.start(recording, format);
    check(movies.isMaking());
    check(finishMovie(movies));
    check(movies.getMovie(recording).format == format);
}

// As a session finds them after a restart.
FinishedMovie findAgain(const Studio& studio)
{
    auto found = MovieSession::findMoviesOf(list(studio.folder), studio.getMovies());
    return found[studio.take.str()];
}

// The end of a movie from before movies remembered their format.
std::string makeFirstMark(const FilePath& recording)
{
    auto id = getRecordingId(recording).value_or(0);
    auto mark = std::string {"\0\0\0\x20", 4} + "uuidShaderVST movie1";

    for (auto n = 0; n < 8; ++n)
        mark += static_cast<char>(id >> (8 * n) & 0xff);

    return mark;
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
            extensions = options.allowedExtensions;
            answer = onChosen;
        };
    }

    int numOpened = 0;
    std::string suggestedName;
    eacp::Vector<std::string> extensions;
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

bool isTransparentMovieTest()
{
    return isMovieTest() && MovieRender::canBeTransparent();
}

// Opens the page and waits until it has read the recording.
void openReadPage(RecordingEditor& editor, const MovieControls& controls)
{
    editor.openExportPage(controls);
    check(drawUntil(
        editor, [&] { return !editor.exportPage.getTransparencyNote().empty(); }));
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
        check(controls.getExportButton().isVisible());
        check(row.getDetail() == "0:03");

        startMaking(editor, controls);
        editor.play(0.1, &music);
        editor.save("movie-row-making" + getSize(width));
        check(controls.getCancelButton().isVisible());
        check(row.getDetail().starts_with("Making movie, "));

        // One at a time.
        check(other.getMovieControls().getState() == State::Waiting);
        check(!other.getMovieControls().getExportButton().isVisible());

        check(drawUntilState(editor, controls, State::Ready));
        editor.play(0.1, &music);
        editor.save("movie-row-ready" + getSize(width));
        check(controls.getSaveButton().isVisible());
        check(controls.getDragArea().isVisible());
        check(controls.getExportButton().isVisible());
        check(row.getDetail() == "0:03  " + getReadyText());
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
        check(card.getTitle() == getReadyText());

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
    editor.startExport(controls);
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

auto tRenamed = test("MovieFiles/followWhatIsRenamed") = []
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
        check(plugin.movies.getMovie(studio.folder / "Yours.shadervst").path
              == movie);
    }
};

auto tRestart = test("MovieFiles/areThereAgainAfterARestart") = []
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

auto tStale = test("MovieFiles/areNotOfferedWhenStaleOrPartial") = []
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
    for (auto size: {content.size() / 2, content.size() - 48, content.size() - 1})
    {
        Files::writeFile(movie, content.substr(0, size));
        check(getState() == State::CanMake);
    }

    // Another recording of the same name.
    Files::writeFile(movie, content);
    check(getState() == State::Ready);
    TestPerformance {.scene = "radial"}.write(studio.take);
    check(getState() == State::CanMake);

    // The open editor notices as well. Its movie does not replace the other's.
    auto& controls = editor.getRow(0).getMovieControls();
    check(drawUntilState(editor, controls, State::CanMake));
    editor.play(0.5);
    make(editor, controls);
    check(studio.countMovies() == 2);
    check(movie.read() == content);
    check(isReadableName(plugin.movies.getMovie(studio.take).path.fileName()));
};

auto tFormats = test("MovieFormats/areMadeAgainOnlyWhenTheyChange") = []
{
    if (!isMovieTest())
        return;

    auto studio = Studio {};
    auto plugin = RecordingPlugin {studio.folder};
    auto other = RecordingPlugin {studio.folder};
    auto& movies = plugin.movies;
    exportMovie(movies, studio.take, smallMovie);
    auto path = getOnlyMovie(studio);
    auto content = path.read();
    check(findAgain(studio) == FinishedMovie {path, smallMovie});

    for (auto* session: {&movies, &other.movies})
    {
        session->start(studio.take, smallMovie);
        check(!session->isMaking());
        check(session->getMovie(studio.take) == FinishedMovie {path, smallMovie});
        check(getOnlyMovie(studio).read() == content);
    }

    // The old one is there until the new one is finished.
    movies.start(studio.take, smallerMovie);
    check(movies.isMaking());
    check(movies.getMovie(studio.take) == FinishedMovie {path, smallMovie});
    check(path.read() == content);
    check(finishMovie(movies));

    // Under its old name, as a host's project may refer to it.
    check(getOnlyMovie(studio) == path);
    checkIsMovie(path, 30, smallerMovie);
    check(movies.getMovie(studio.take) == FinishedMovie {path, smallerMovie});
    check(findAgain(studio) == FinishedMovie {path, smallerMovie});

    // Only the frame rate, and by another instance that knows the older one.
    exportMovie(other.movies, studio.take, slowMovie);
    check(getOnlyMovie(studio) == path);
    checkIsMovie(path, 30, slowMovie);
    check(movies.checkIsThere(studio.take));

    // Back to what this instance made last, which is gone.
    exportMovie(movies, studio.take, smallerMovie);
    check(getOnlyMovie(studio) == path);
};

auto tBothMake = test("MovieFormats/keepTheLastOfTwoInstances") = []
{
    if (!isMovieTest())
        return;

    for (auto& format: {smallMovie, smallerMovie})
    {
        auto studio = Studio {};
        auto plugin = RecordingPlugin {studio.folder};
        auto other = RecordingPlugin {studio.folder};
        plugin.movies.start(studio.take, smallMovie);
        other.movies.start(studio.take, format);
        check(plugin.movies.isMaking() && other.movies.isMaking());
        check(finishMovie(plugin.movies));
        check(finishMovie(other.movies));

        auto path = getOnlyMovie(studio);
        auto kept = findAgain(studio);
        check(kept.path == path);
        check(kept.format == smallMovie || kept.format == format);
        checkIsMovie(path, kept.format.framesPerSecond, kept.format);
    }
};

auto tKeepsOld = test("MovieFormats/keepTheOldMovieWhenANewOneFails") = []
{
    if (!isMovieTest())
        return;

    auto studio = Studio {3};
    auto plugin = RecordingPlugin {studio.folder};
    auto& movies = plugin.movies;
    exportMovie(movies, studio.take, smallMovie);
    auto old = movies.getMovie(studio.take);
    auto content = old.path.read();

    auto checkIsOld = [&]
    {
        check(!movies.isMaking());
        check(getOnlyMovie(studio) == old.path);
        check(old.path.read() == content);
        check(movies.getMovie(studio.take) == old);
        check(findAgain(studio) == old);
    };

    movies.start(studio.take, smallerMovie);
    check(waitForMovie(movies, [&] { return movies.getProgress() > 0.05; }));
    check(movies.isMaking());
    movies.cancel();
    checkIsOld();
    check(plugin.recording.getProblem().empty());

    // In the middle, where only reading it all finds it.
    auto recorded = studio.take.read();
    recorded[recorded.size() / 2] ^= 0x55;
    Files::writeFile(studio.take, recorded);
    movies.start(studio.take, smallerMovie);
    check(finishMovie(movies));
    check(plugin.recording.getProblem().ends_with("is damaged."));
    checkIsOld();
};

auto tFirstMark = test("MovieFormats/ofOlderMoviesAreFullSize") = []
{
    if (!isMovieTest())
        return;

    constexpr auto fullSize =
        MovieFormat {.width = 1920, .height = 1080, .framesPerSecond = 60};

    auto studio = Studio {};
    auto movie = studio.getMovies() / "Old.mp4";
    auto content = "movie" + makeFirstMark(studio.take);
    Files::createDirectories(studio.getMovies());
    Files::writeFile(movie, content);
    check(findAgain(studio) == FinishedMovie {movie, fullSize});

    auto plugin = RecordingPlugin {studio.folder};
    plugin.movies.start(studio.take, fullSize);
    check(!plugin.movies.isMaking());
    check(plugin.movies.getMovie(studio.take) == FinishedMovie {movie, fullSize});
    check(movie.read() == content);

    exportMovie(plugin.movies, studio.take, smallerMovie);
    check(getOnlyMovie(studio) == movie);
    checkIsMovie(movie, 30, smallerMovie);
};

auto tFileTypes = test("MovieFormats/replaceEachOtherAcrossFileTypes") = []
{
    if (!isTransparentMovieTest())
        return;

    auto studio = Studio {};
    auto plugin = RecordingPlugin {studio.folder};
    auto other = RecordingPlugin {studio.folder};
    auto& movies = plugin.movies;
    auto usual = studio.getMovies() / (std::string {takeName} + ".mp4");
    auto clear = studio.getMovies() / (std::string {takeName} + ".mov");

    auto checkIsOnly = [&](const FilePath& path, const MovieFormat& format)
    {
        check(getOnlyMovie(studio) == path);
        checkIsMovie(path, format.framesPerSecond, format);
        check(findAgain(studio) == FinishedMovie {path, format});
        check(movies.getMovie(studio.take) == FinishedMovie {path, format});
        check(movies.checkIsThere(studio.take));
    };

    exportMovie(movies, studio.take, smallMovie);
    checkIsOnly(usual, smallMovie);
    auto content = usual.read();

    // Given up, the old one stays.
    movies.start(studio.take, clearMovie);
    check(waitForMovie(movies, [&] { return movies.getProgress() > 0.05; }));
    check(movies.isMaking());
    movies.cancel();
    checkIsOnly(usual, smallMovie);
    check(usual.read() == content);

    exportMovie(movies, studio.take, clearMovie);
    checkIsOnly(clear, clearMovie);

    // Asked for again, also by another instance.
    content = clear.read();

    for (auto* session: {&movies, &other.movies})
    {
        session->start(studio.take, clearMovie);
        check(!session->isMaking());
        check(session->getMovie(studio.take) == FinishedMovie {clear, clearMovie});
        check(clear.read() == content);
    }

    auto smallerClear = smallerMovie;
    smallerClear.transparentBackground = true;
    exportMovie(movies, studio.take, smallerClear);
    checkIsOnly(clear, smallerClear);

    exportMovie(movies, studio.take, slowMovie);
    checkIsOnly(usual, slowMovie);

    exportMovie(movies, studio.take, clearMovie);
    check(movies.deleteRecording(studio.take));
    check(studio.countMovies() == 0);
};

auto tTwoTypes = test("MovieFormats/keepOnlyTheLastOfTwoFileTypes") = []
{
    if (!isTransparentMovieTest())
        return;

    // One of each is what a crash leaves between keeping the new and deleting the old.
    auto studio = Studio {};
    auto plugin = RecordingPlugin {studio.folder};
    exportMovie(plugin.movies, studio.take, smallMovie);
    auto usual = getOnlyMovie(studio);
    auto content = usual.read();
    exportMovie(plugin.movies, studio.take, clearMovie);
    auto clear = getOnlyMovie(studio);
    Files::writeFile(usual, content);
    std::filesystem::last_write_time(eacp::toStdPath(usual),
                                     std::filesystem::file_time_type::clock::now()
                                         - std::chrono::minutes {1});
    check(findAgain(studio) == FinishedMovie {clear, clearMovie});

    exportMovie(plugin.movies, studio.take, slowMovie);
    check(getOnlyMovie(studio) == usual);
    checkIsMovie(usual, 30, slowMovie);
};

auto tMarks = test("MovieFormats/tellTransparentFromOlderMarks") = []
{
    if (!isTransparentMovieTest())
        return;

    auto studio = Studio {};
    auto plugin = RecordingPlugin {studio.folder};
    exportMovie(plugin.movies, studio.take, smallMovie);
    auto movie = getOnlyMovie(studio);
    auto content = movie.read();

    // As every movie had it before there were transparent ones.
    check(content.ends_with(std::string {"\x3c\0\0\0\0\0\0\0", 8}));

    // Settings of a later version.
    content[content.size() - 4] = 2;
    Files::writeFile(movie, content);
    check(findAgain(studio).path.empty());
};

auto tReplacedInUse = test("MovieFormats/areReplacedWhileTheOldMovieIsRead") = []
{
    if (!isMovieTest())
        return;

    auto studio = Studio {};
    auto plugin = RecordingPlugin {studio.folder};
    auto& movies = plugin.movies;
    exportMovie(movies, studio.take, smallMovie);
    auto old = getOnlyMovie(studio);
    auto content = old.read();

    // As a copy that is under way, or a host.
    {
        auto reader = std::ifstream {eacp::toStdPath(old), std::ios::binary};
        auto half = std::string(content.size() / 2, '\0');
        reader.read(half.data(), static_cast<std::streamsize>(half.size()));

        exportMovie(movies, studio.take, smallerMovie);
        checkIsMovie(movies.getMovie(studio.take).path, 30, smallerMovie);
        check(findAgain(studio) == movies.getMovie(studio.take));

        auto rest = std::string {std::istreambuf_iterator<char> {reader}, {}};
        check(half + rest == content);
        check(Files::isFile(old));
    }

    exportMovie(movies, studio.take, slowMovie);
    check(getOnlyMovie(studio) == movies.getMovie(studio.take).path);
};

auto tReplacedSaving = test("MovieFormats/areNotSaidToBeSavedForTheOldMovie") = []
{
    if (!isMovieTest())
        return;

    auto studio = Studio {};
    auto targets = TestFolder {};
    auto plugin = RecordingPlugin {studio.folder};
    auto editor = RecordingEditor {plugin, 480.f, 300.f};
    editor.openRecordings();
    auto& controls = editor.getRow(0).getMovieControls();
    auto dialog = SaveDialog {};
    dialog.attachTo(controls);
    make(editor, controls);

    editor.click(controls.getSaveButton());
    dialog.answer((targets / "chosen.mp4").nativeString());
    waitUntilSaved(editor, controls);
    check(controls.getStatus() == "Movie saved");

    plugin.movies.start(studio.take, smallerMovie);
    check(finishMovie(plugin.movies));
    editor.drawFrame();
    check(controls.getState() == State::Ready);
    check(controls.getStatus() == getReadyText(smallerMovie));
    checkIsMovie(targets / "chosen.mp4", 60);
};

auto tAbandoned = test("MovieFiles/clearAwayWhatACrashLeft") = []
{
    if (!isMovieTest())
        return;

    auto studio = Studio {};
    auto old = studio.getMovies() / "eacp-temp-0123456789abcdef.mp4";
    auto oldClear = studio.getMovies() / "eacp-temp-2123456789abcdef.mov";
    auto current = studio.getMovies() / "eacp-temp-1123456789abcdef.mp4";
    auto foreign = studio.getMovies() / "Mine.mp4";

    for (auto& path: {old, oldClear, current, foreign})
        Files::writeFile(path, "movie");

    for (auto& path: {old, oldClear, foreign})
        std::filesystem::last_write_time(
            eacp::toStdPath(path),
            std::filesystem::file_time_type::clock::now() - std::chrono::hours {48});

    auto plugin = RecordingPlugin {studio.folder};
    plugin.movies.start(studio.take, smallMovie);
    check(!Files::exists(old));
    check(!Files::exists(oldClear));
    check(Files::exists(current));
    check(Files::exists(foreign));
};

auto tSaves = test("MovieFiles/areSavedAsAnIdenticalFile") = []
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
    check(row.getDetail() == "0:01  " + getReadyText());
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
    check(row.getDetail() == "0:01  " + getReadyText());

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

    editor.letPass(9.0);
    check(row.getDetail() == "0:01  " + getReadyText());
    editor.click(controls.getSaveButton());
    check(dialog.numOpened == 4);
};

auto tSavesAlone = test("MovieFiles/areSavedWhenTheEditorOrPluginGoes") = []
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

auto tDrags = test("MovieFiles/areDraggedOnceTheMouseHasMoved") = []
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

auto tClosesInDrag = test("MovieFiles/canBeDraggedWhileTheEditorCloses") = []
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

        editor.startExport(controls);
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

        editor.letPass(7.0);
        check(editor.recordings.getMessage().empty());

        // A file where the folder should be.
        plugin.movies.setFolder(studio.take);
        editor.startExport(controls);
        editor.drawFrame();
        check(!plugin.movies.isMaking());
        check(editor.recordings.getMessage().starts_with("The folder for movies"));
    }
};

auto tPage = test("ExportPage/opensForARecordingAndGivesUp") = []
{
    if (!isMovieTest())
        return;

    for (auto width: {960.f, 480.f})
    {
        auto studio = Studio {};
        auto plugin = RecordingPlugin {studio.folder};
        auto music = Music {};
        auto editor = RecordingEditor {plugin, width, width * 0.625f};
        editor.play(0.5, &music);
        editor.openRecordings();
        auto& page = editor.exportPage;
        auto& controls = editor.getRow(0).getMovieControls();

        auto cancel = [&] { editor.click(page.getCancelButton()); };
        auto escape = [&] { editor.press(eacp::Graphics::KeyCode::Escape); };
        auto hide = [&] { editor.press(eacp::Graphics::KeyCode::H); };
        auto clickOutside = [&]
        {
            auto corner = eacp::UI::Point {3.f, editor.host.getBounds().h - 3.f};
            editor.click(corner, corner);
            editor.click(corner, corner, 2);
        };

        for (auto& giveUp:
             std::vector<std::function<void()>> {cancel, escape, hide, clickOutside})
        {
            editor.openExportPage(controls);
            check(!editor.recordings.isOpen());
            check(!editor.panel.isVisible());
            check(editor.isInside(page));
            check(page.getExportButton().isVisible());
            check(page.getFormat() == getMovieFormat());

            editor.choose(page.getSizeBox(), "1080x1920 (vertical)");
            editor.choose(page.getRateBox(), "30 fps");
            giveUp();
            editor.drawFrame();
            check(!page.isOpen());
            check(editor.recordings.isOpen());
            check(!plugin.movies.isMaking());
            check(plugin.movies.getFormat() == getMovieFormat());
            check(controls.getState() == State::CanMake);
        }

        // Escape closes an open box first.
        editor.openExportPage(controls);
        editor.click(page.getSizeBox());
        editor.drawFrame();
        editor.save("export-sizes" + getSize(width));
        check(page.getSizeBox().isPopupOpen());
        escape();
        check(!page.getSizeBox().isPopupOpen());
        check(page.isOpen());

        // And H takes one with it.
        editor.click(page.getSizeBox());
        hide();
        editor.drawFrame();
        check(!page.isOpen());
        check(!page.getSizeBox().isPopupOpen());

        // The second click of a double-click.
        editor.click(controls.getExportButton());
        editor.drawFrame();
        editor.click(page.getExportButton());
        check(page.isOpen());
        check(!plugin.movies.isMaking());
        cancel();
        check(studio.countMovies() == 0);
    }
};

auto tChoices = test("ExportPage/makesWhatIsChosen") = []
{
    if (!isMovieTest())
        return;

    constexpr auto chosen =
        MovieFormat {.width = 1280, .height = 720, .framesPerSecond = 30};

    for (auto width: {960.f, 480.f})
    {
        auto studio = Studio {2};
        TestPerformance {}.write(studio.folder / "Another take.shadervst");
        auto plugin = RecordingPlugin {studio.folder};
        auto music = Music {};
        auto editor = RecordingEditor {plugin, width, width * 0.625f};
        editor.play(0.5, &music);
        editor.openRecordings();

        auto isTake = editor.getNames().front() == takeName;
        auto& row = editor.getRow(isTake ? 0 : 1);
        auto& other = editor.getRow(isTake ? 1 : 0).getMovieControls();
        auto& controls = row.getMovieControls();
        auto drags = DragSystem {};
        drags.attachTo(controls);
        auto& page = editor.exportPage;

        editor.openExportPage(controls);
        editor.choose(page.getSizeBox(), "1280x720");
        editor.choose(page.getRateBox(), "30 fps");
        editor.save("export-page" + getSize(width));
        check(page.getStatus().empty());
        editor.clickExport();
        check(plugin.movies.isMaking(studio.take));
        check(editor.recordings.isOpen());
        check(drawUntilState(editor, controls, State::Ready));
        editor.play(0.5, &music);
        editor.save("export-finished" + getSize(width));
        check(row.getDetail() == "0:02  " + getReadyText(chosen));
        check(editor.isInside(editor.recordings));

        auto movie = getOnlyMovie(studio);
        checkIsMovie(movie, 60, chosen);
        dragOut(editor, controls);
        check(drags.paths.size() == 1 && FilePath {drags.paths[0]} == movie);

        // The next one starts with the same.
        editor.openExportPage(other);
        check(page.getFormat() == chosen);
        editor.click(page.getCancelButton());

        // The finished movie, whatever was used since.
        plugin.movies.setFormat(slowMovie);
        editor.openExportPage(controls);
        editor.save("export-again" + getSize(width));
        check(page.getFormat() == chosen);
        check(page.getSizeBox().getText() == "1280x720");
        check(page.getRateBox().getText() == "30 fps");
        check(page.getStatus() == "The finished movie has these settings.");

        // It is kept with the same settings.
        auto content = movie.read();
        editor.clickExport();
        editor.drawFrame();
        check(!plugin.movies.isMaking());
        check(controls.getState() == State::Ready);
        check(getOnlyMovie(studio) == movie);
        check(movie.read() == content);

        editor.openExportPage(controls);
        editor.choose(page.getSizeBox(), "1080x1080 (square)");
        check(page.getStatus().starts_with("The new movie will replace"));
        editor.clickExport();
        editor.drawFrame();
        check(controls.getState() == State::Making);
        check(drawUntilState(editor, controls, State::Ready));
        check(getOnlyMovie(studio) == movie);
        checkIsMovie(
            movie, 60, {.width = 1080, .height = 1080, .framesPerSecond = 30});
    }
};

auto tTransparent = test("ExportPage/leavesOutTheBackground") = []
{
    if (!isTransparentMovieTest())
        return;

    for (auto width: {960.f, 480.f})
    {
        auto studio = Studio {2};
        auto plugin = RecordingPlugin {studio.folder};
        plugin.movies.setFormat(smallMovie);
        auto music = Music {};
        auto editor = RecordingEditor {plugin, width, width * 0.625f};
        editor.play(0.5, &music);
        editor.openRecordings();
        auto& row = editor.getRow(0);
        auto& controls = row.getMovieControls();
        auto drags = DragSystem {};
        drags.attachTo(controls);
        auto dialog = SaveDialog {};
        dialog.attachTo(controls);

        openReadPage(editor, controls);
        auto& page = editor.exportPage;
        auto& box = page.getTransparencyBox();
        check(editor.isInside(page));
        check(!box.isChecked());
        check(page.getTransparencyNote()
              == "To put the visuals over another video.");
        editor.click(box);
        editor.drawFrame();
        check(box.isChecked());
        check(page.getFormat() == clearMovie);
        editor.save("export-transparent" + getSize(width));

        // The keyboard still works.
        editor.press(eacp::Graphics::KeyCode::Escape);
        editor.drawFrame();
        check(!page.isOpen());
        check(plugin.movies.getFormat() == smallMovie);

        openReadPage(editor, controls);
        check(!box.isChecked());
        editor.click(box);
        editor.clickExport();
        check(drawUntilState(editor, controls, State::Ready));
        editor.play(0.5, &music);
        editor.save("export-transparent-finished" + getSize(width));
        check(row.getDetail() == "0:02  Movie ready, 480x270, 60 fps, transparent");

        auto movie = getOnlyMovie(studio);
        check(movie.fileName() == std::string {takeName} + ".mov");
        checkIsMovie(movie, 120, clearMovie);
        dragOut(editor, controls);
        check(drags.paths.size() == 1 && FilePath {drags.paths[0]} == movie);

        auto targets = TestFolder {};
        auto target = targets / "Mine.mov";
        editor.click(controls.getSaveButton());
        check(dialog.suggestedName == std::string {takeName} + ".mov");
        check(dialog.extensions.size() == 1 && dialog.extensions[0] == "mov");
        dialog.answer(target.nativeString());
        waitUntilSaved(editor, controls);
        check(target.read() == movie.read());
        check(targets.count() == 1);

        // Back to the usual one.
        openReadPage(editor, controls);
        check(box.isChecked());
        check(page.getStatus() == "The finished movie has these settings.");
        editor.click(box);
        editor.drawFrame();
        check(page.getStatus() == "The new movie will replace the finished one.");
        editor.clickExport();
        editor.drawFrame();
        check(drawUntilState(editor, controls, State::Ready));
        check(getOnlyMovie(studio).fileName() == std::string {takeName} + ".mp4");
        check(row.getDetail() == "0:02  " + getReadyText(smallMovie));
    }
};

auto tSolid = test("ExportPage/tellsWhichVisualsStaySolid") = []
{
    if (!isTransparentMovieTest())
        return;

    auto makeChanges = [](const std::vector<std::string>& scenes)
    {
        auto changes = std::vector<TestChange> {};

        for (auto& scene: scenes)
            changes.push_back({static_cast<std::int64_t>(changes.size() + 1) * 6000,
                               "scene",
                               scene});

        return changes;
    };

    struct Case
    {
        std::string picture;
        std::string scene;
        std::vector<std::string> others;
        std::string note;
        bool canUse;
    };

    auto cases = std::vector<Case> {
        {"one-solid", "tunnel", {}, "Tunnel has no background to leave out.", false},
        {"two-solid",
         "tunnel",
         {"hifi", "tunnel"},
         "Hi-Fi and Tunnel have no background to leave out.",
         false},
        {"some-solid",
         "spectrum",
         {"tunnel", "neon-alley"},
         "Neon Alley and Tunnel stay solid.",
         true},
        {"five-solid",
         "spectrum",
         {"hifi", "neon-alley", "kaleidoscope", "kinetic", "tunnel"},
         "Hi-Fi, Neon Alley, Kaleidoscope, Kinetic and Tunnel stay solid.",
         true}};

    auto everyScene = Case {"every-visual", "spectrum", {}, {}, true};

    for (auto* scene: getScenes())
        everyScene.others.emplace_back(scene->id);

    cases.push_back(everyScene);

    for (auto width: {960.f, 480.f})
        for (auto& [picture, scene, others, note, canUse]: cases)
        {
            auto studio = Studio {};
            TestPerformance {.scene = scene,
                             .numFrames = 2 * secondFrames,
                             .changes = makeChanges(others)}
                .write(studio.take);
            auto plugin = RecordingPlugin {studio.folder};

            // As the last export was.
            plugin.movies.setFormat(clearMovie);
            auto editor = RecordingEditor {plugin, width, width * 0.625f};
            editor.openRecordings();
            openReadPage(editor, editor.getRow(0).getMovieControls());
            auto& page = editor.exportPage;
            editor.drawFrame();
            editor.save("export-" + picture + getSize(width));
            std::cout << "  " << page.getTransparencyNote() << std::endl;
            check(note.empty() || page.getTransparencyNote() == note);
            check(editor.isInside(page));
            check(page.getTransparencyBox().isChecked() == canUse);

            editor.click(page.getTransparencyBox());
            check(!page.getTransparencyBox().isChecked());
            check(page.getFormat() == smallMovie);
        }
};

auto tOffered = test("ExportPage/offersOnlyWhatCanBeWritten") = []
{
    if (!isMovieTest() || getMovieFormat() == smallMovie)
        return;

    auto studio = Studio {};
    TestPerformance {.scene = "spectrum", .numFrames = secondFrames / 10}.write(
        studio.take);
    auto plugin = RecordingPlugin {studio.folder};
    auto page = ExportPage {plugin.movies};
    page.open(studio.take);

    for (auto rate = 0; rate < page.getRateBox().getNumItems(); ++rate)
        for (auto size = 0; size < page.getSizeBox().getNumItems(); ++size)
        {
            page.getRateBox().setSelectedIndex(rate, true);
            page.getSizeBox().setSelectedIndex(size, true);
            auto format = page.getFormat();
            exportMovie(plugin.movies, studio.take, format);
            check(plugin.recording.getProblem().empty());
            checkIsMovie(getOnlyMovie(studio), format.framesPerSecond / 10, format);
        }

    // One that is not offered is, for a movie that has it.
    exportMovie(plugin.movies, studio.take, slowMovie);
    page.open(studio.take);
    check(page.getFormat() == slowMovie);
    check(page.getSizeBox().getText() == "480x270");
    check(page.getSizeBox().getNumItems() == 7);
    check(page.getRateBox().getNumItems() == 2);
};

auto tBusyPage = test("ExportPage/waitsForAnotherMovie") = []
{
    if (!isMovieTest())
        return;

    auto studio = Studio {20};
    auto plugin = RecordingPlugin {studio.folder};
    auto editor = RecordingEditor {plugin, 480.f, 300.f};
    editor.openRecordings();
    editor.openExportPage(editor.getRow(0).getMovieControls());

    // By another editor. The recording's clock takes some of the room.
    plugin.movies.start(studio.take, smallerMovie);
    plugin.recording.start();
    editor.drawFrame();
    editor.save("export-busy-480x300");
    auto& page = editor.exportPage;
    check(!page.getExportButton().isVisible());
    check(page.getStatus().starts_with("A movie is being made."));
    check(editor.indicator.isVisible());
    check(editor.isInside(page));
    check(page.getBounds().y
          >= editor.indicator.getBounds().y + editor.indicator.getHeight());

    plugin.movies.cancel();
    editor.drawFrame();
    check(page.getExportButton().isVisible());
    check(page.getStatus().empty());
    plugin.recording.stop();
};

auto tCardPage = test("ExportPage/returnsToTheCard") = []
{
    if (!isMovieTest())
        return;

    auto folder = TestFolder {};
    auto plugin = RecordingPlugin {folder};
    auto music = Music {};
    auto editor = RecordingEditor {plugin, 480.f, 300.f};
    editor.clickRecord();
    editor.play(1.0, &music);
    editor.clickRecord();
    editor.drawFrame();

    editor.openExportPage(editor.card.getMovieControls());
    editor.save("export-from-card-480x300");
    check(!editor.card.isVisible());
    editor.press(eacp::Graphics::KeyCode::Escape);
    editor.drawFrame();
    check(editor.card.isVisible());
    check(!editor.recordings.isOpen());

    editor.startExport(editor.card.getMovieControls());
    editor.drawFrame();
    check(editor.card.isVisible());
    check(editor.card.getTitle().starts_with("Making movie, "));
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

#pragma once

#include "../Common/MovieSize.h"
#include "../Common/OpenEditor.h"
#include "../Common/TestClock.h"
#include "../Common/TestFolder.h"

#include <Visualizer/ControlPanel.h>
#include <Visualizer/ExportPage.h>
#include <Visualizer/RecordingCard.h>
#include <Visualizer/RecordingIndicator.h>
#include <Visualizer/RecordingsList.h>

#include <eacp/Core/Threads/EventLoop.h>
#include <eacp/Core/Threads/ThreadPool.h>
#include <eacp/Core/Utils/Time.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <functional>
#include <stdexcept>
#include <string>
#include <vector>

namespace ShaderVST
{

inline void waitFor(double seconds)
{
    eacp::Threads::runEventLoopFor(
        eacp::Time::MS {static_cast<int>(seconds * 1000.0)});
}

// Never records or makes movies in the user's own folders. Its recordings take as long
// as was played, however long that took.
struct RecordingPlugin : VisualizerPlugin
{
    explicit RecordingPlugin(const TestFolder& folder)
    {
        audioTap.clock = TestClock::now;
        recording.setFolder(folder.folder.path());
        movies.setFolder(folder / "Movies");
        movies.setFormat(getMovieFormat());
        prepare(*this);
    }

    using VisualizerPlugin::prepare;
    static void prepare(VisualizerPlugin& plugin) { ShaderVST::prepare(plugin); }
};

inline std::vector<ListedPerformance> list(const TestFolder& folder)
{
    return listPerformances(folder.folder.path());
}

// Whether the folder holds this many recordings, all of them complete.
inline bool areComplete(const TestFolder& folder, std::size_t number)
{
    auto listed = list(folder);
    return listed.size() == number
           && std::ranges::all_of(listed,
                                  [](const ListedPerformance& entry)
                                  { return entry.info.isComplete; });
}

struct RecordingEditor : OpenEditor
{
    RecordingEditor(VisualizerPlugin& pluginToUse, float width, float height)
        : OpenEditor(pluginToUse, width, height)
        , plugin(pluginToUse)
        , panel(*find<ControlPanel>(getRoot()))
        , indicator(*find<RecordingIndicator>(getRoot()))
        , card(*find<RecordingCard>(getRoot()))
        , recordings(*find<RecordingsList>(getRoot()))
        , exportPage(*find<ExportPage>(getRoot()))
    {
        drawFrame();
        drawFrame();
    }

    // In real time, also for the editor: where frames take long, it gets fewer of them,
    // but no less time.
    void play(double seconds)
    {
        constexpr auto frameTime = 1000.0 / framesPerSecond;
        auto clock = eacp::Time::Stopwatch {};
        auto lastFrame = -frameTime;

        for (auto frame = 1; lastFrame < seconds * 1000.0; ++frame)
        {
            auto now = clock.elapsedMilliseconds();
            auto passed = (now - lastFrame) / 1000.0;
            TestClock::advance(passed);
            drawFrame(passed);
            lastFrame = now;
            waitFor(std::max(frame * frameTime - clock.elapsedMilliseconds(), 1.0)
                    / 1000.0);
        }
    }

    // Exactly this much music, for the editor and the recording. Where frames take long,
    // only some are drawn, but always the last.
    void play(double seconds, Music* music)
    {
        constexpr auto frameTime = 1000.0 / framesPerSecond;
        auto numFrames = std::lround(seconds * framesPerSecond);
        auto stopwatch = eacp::Time::Stopwatch {};

        for (auto frame = 1; frame <= numFrames; ++frame)
        {
            music->play(plugin);
            TestClock::advance(1.0 / framesPerSecond);
            host.advanceAnimations(1.0 / framesPerSecond);

            if (stopwatch.elapsedMilliseconds() <= frame * frameTime
                || frame == numFrames)
                draw();

            waitFor(
                std::max(frame * frameTime - stopwatch.elapsedMilliseconds(), 1.0)
                / 1000.0);
        }
    }

    // Where frames take long, the editor gets the time that has really passed: it reads
    // the folder again only every other second. The event loop gets as much time as the
    // drawing, or a movie would hardly go on.
    bool drawUntil(const std::function<bool()>& isDone)
    {
        constexpr auto longestWait = 10000.0;
        constexpr auto shortestStep = 1.0 / framesPerSecond;
        auto clock = eacp::Time::Stopwatch {};
        auto lastFrame = 0.0;

        while (!isDone())
        {
            auto now = clock.elapsedMilliseconds();

            if (now > longestWait)
                return false;

            drawFrame(std::max((now - lastFrame) / 1000.0, shortestStep));
            lastFrame = now;
            waitFor(std::max(clock.elapsedMilliseconds() - now, 2.0) / 1000.0);
        }

        drawFrame();
        return true;
    }

    void clickRecord() { click(panel.getRecordButton()); }

    void openRecordings()
    {
        click(panel.getRecordingsButton());
        nano::check(recordings.isOpen());

        // A busy disk may take any time.
        drawFrame();
        eacp::Threads::ThreadPool::shared().waitUntilIdle();
        nano::check(drawUntil([this] { return recordings.hasRead(); }));

        // The panel leaves.
        play(0.3);
        nano::check(!panel.isVisible());
    }

    // Until its buttons take clicks.
    void openExportPage(const MovieControls& controls)
    {
        click(controls.getExportButton());
        nano::check(exportPage.isOpen());
        letPass(0.5);
    }

    void choose(eacp::UI::ComboBox& box, const std::string& text)
    {
        auto index = 0;

        while (index < box.getNumItems() && box.getItemText(index) != text)
            ++index;

        nano::check(index < box.getNumItems());
        click(box);
        drawFrame();
        auto popup = box.getPopupBounds();
        auto row = popup.h / static_cast<float>(box.getNumItems());
        auto place = eacp::UI::Point {
            popup.center().x, popup.y + (static_cast<float>(index) + 0.5f) * row};
        click(place, place);
        drawFrame();
        nano::check(box.getText() == text);
    }

    void clickExport()
    {
        click(exportPage.getExportButton());
        nano::check(!exportPage.isOpen());
    }

    // With what the page starts with.
    void startExport(const MovieControls& controls)
    {
        openExportPage(controls);
        clickExport();
    }

    RecordingRow& getRow(std::size_t index)
    {
        auto& rows = recordings.getRows();
        auto isThere = index < rows.size();
        nano::check(isThere);

        if (!isThere)
            throw std::runtime_error("The list has only "
                                     + std::to_string(rows.size()) + " rows.");

        return *rows[index];
    }

    std::vector<std::string> getNames() const
    {
        auto names = std::vector<std::string> {};

        for (auto& row: recordings.getRows())
            names.push_back(row->getEntry().info.getName());

        return names;
    }

    bool isInside(const eacp::UI::Component& component)
    {
        auto area = component.getBounds();
        auto all = getRoot().getLocalBounds();
        return area.x >= 0.f && area.y >= 0.f && area.x + area.w <= all.w
               && area.y + area.h <= all.h;
    }

    VisualizerPlugin& plugin;
    ControlPanel& panel;
    RecordingIndicator& indicator;
    RecordingCard& card;
    RecordingsList& recordings;
    ExportPage& exportPage;
};

} // namespace ShaderVST

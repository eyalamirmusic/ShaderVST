#pragma once

#include "../Common/OpenEditor.h"
#include "../Common/TestClock.h"
#include "../Common/TestFolder.h"

#include <Visualizer/ControlPanel.h>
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
    // it takes longer in real time.
    void play(double seconds, Music* music)
    {
        constexpr auto frameTime = 1000.0 / framesPerSecond;
        auto numFrames = std::lround(seconds * framesPerSecond);
        auto stopwatch = eacp::Time::Stopwatch {};

        for (auto frame = 1; frame <= numFrames; ++frame)
        {
            music->play(plugin);
            TestClock::advance(1.0 / framesPerSecond);
            drawFrame();
            waitFor(
                std::max(frame * frameTime - stopwatch.elapsedMilliseconds(), 1.0)
                / 1000.0);
        }
    }

    bool drawUntil(const std::function<bool()>& isDone)
    {
        constexpr auto longestWait = 10000.0;
        auto clock = eacp::Time::Stopwatch {};

        while (!isDone())
        {
            if (clock.elapsedMilliseconds() > longestWait)
                return false;

            drawFrame();
            waitFor(0.002);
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
};

} // namespace ShaderVST

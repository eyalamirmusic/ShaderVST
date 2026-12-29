#include "PerformanceHelpers.h"

#include <Visualizer/VisualizerPlugin.h>

#include <eacp/Core/Utils/Time.h>

#include <NanoTest/NanoTest.h>

#include <atomic>
#include <limits>
#include <thread>

using namespace nano;
using namespace ShaderVST;

namespace
{
constexpr auto blockSize = 512;
constexpr auto sampleRate = 44100.0;

struct Host
{
    explicit Host(int numChannels)
        : audio(numChannels, blockSize)
    {
        auto layout = plugin.getBusLayout();
        layout.inputs[0].numChannels = numChannels;
        layout.outputs[0].numChannels = numChannels;
        plugin.audioTap.clock = TestClock::now;
        plugin.prepare(
            {.sampleRate = sampleRate, .maxBlockSize = blockSize, .layout = layout});
        context.prepare(layout);

        auto* channels = audio.getChannelPointers();
        context.inputs[0].referTo(channels, numChannels, blockSize, 0);
        context.outputs[0].referTo(channels, numChannels, blockSize, 0);
    }

    // Samples count up from 1, and are negative on the right.
    void play(int numBlocks)
    {
        for (auto block = 0; block < numBlocks; ++block)
        {
            for (auto n = 0; n < blockSize; ++n)
            {
                ++numPlayed;

                for (auto channel = 0; channel < audio.getNumChannels(); ++channel)
                    audio[channel][n] =
                        static_cast<float>(channel == 0 ? numPlayed : -numPlayed);
            }

            plugin.process(context);
            TestClock::advance(blockSize / sampleRate);
        }
    }

    VisualizerPlugin plugin;
    MakeASound::Buffer audio;
    MakeASound::ProcessContext context;
    int numPlayed = 0;
};

void prepareAt(VisualizerPlugin& plugin, double newRate)
{
    plugin.prepare({.sampleRate = newRate,
                    .maxBlockSize = blockSize,
                    .layout = plugin.getBusLayout()});
}

std::vector<float> getValues(const RecordedParams& params)
{
    auto values = std::vector<float> {};

    for (auto index = 0; index < params.getNumControls(); ++index)
        values.push_back(params.getValue(index));

    return values;
}

void moveEverything(VisualizerPlugin& plugin, int seed)
{
    for (auto index = 0; index < plugin.parameters().size(); ++index)
        plugin.parameters()[index].setNormalized(
            0.1f + 0.8f * static_cast<float>((index + seed) % 7) / 6.f);
}
} // namespace

auto tRoundTrip = test("Plugin/bringsBackEveryParameter") = []
{
    auto folder = TestFolder {};
    auto host = Host {2};
    auto& plugin = host.plugin;
    check(plugin.recordedParams.getNumControls() == plugin.parameters().size());

    moveEverything(plugin, 0);
    auto before = getValues(plugin.recordedParams);
    auto sceneName = plugin.params.getScene().name;
    plugin.startPerformance(folder.folder.path());
    host.play(20);
    eacp::Time::sleep(eacp::Time::MS {150});

    moveEverything(plugin, 3);
    auto after = getValues(plugin.recordedParams);
    check(after != before);
    eacp::Time::sleep(eacp::Time::MS {150});

    auto info = *plugin.performance.stop();
    check(info.format == RecordedAudioFormat {44100.0, 2});
    check(info.getName().starts_with(sceneName));

    auto reader = PerformanceReader {info.path};
    auto params = VisualizerParams {};
    auto recorded = RecordedParams {params};

    recorded.apply(reader.getControls(0));
    check(getValues(recorded) == before);
    recorded.apply(reader.getControls(info.numFrames));
    check(getValues(recorded) == after);
    check(params.getScene().id == plugin.params.getScene().id);
};

auto tTap = test("Plugin/recordsWhatWasHeardJustBefore") = []
{
    for (auto numChannels: {1, 2})
    {
        auto folder = TestFolder {};
        auto host = Host {numChannels};
        host.play(20);
        host.plugin.startPerformance(folder.folder.path());
        host.play(20);

        auto reader = PerformanceReader {host.plugin.performance.stop()->path};
        check(reader.getInfo().format.numChannels == numChannels);
        check(reader.getNumPreRollFrames() == 20 * blockSize);

        // One count goes on across the start.
        auto audio = readAudio(reader, -20 * blockSize, 40 * blockSize);

        for (auto n = 0; n < 40 * blockSize; ++n)
        {
            auto index = static_cast<std::size_t>(n);
            check(audio.front()[index] == static_cast<float>(n + 1));
            check(numChannels == 1
                  || audio.back()[index] == -static_cast<float>(n + 1));
        }
    }
};

auto tOldAudio = test("Plugin/leavesOutWhatWasHeardLongBefore") = []
{
    auto getPreRoll = [](Host& host)
    {
        auto folder = TestFolder {};
        host.plugin.startPerformance(folder.folder.path());
        host.play(1);
        auto reader = PerformanceReader {host.plugin.performance.stop()->path};
        auto numFrames = static_cast<int>(reader.getNumPreRollFrames());
        auto audio = readAudio(reader, -numFrames, numFrames + 1);

        // It leads up to the recording.
        check(audio.front().front()
              == static_cast<float>(host.numPlayed - blockSize - numFrames + 1));
        return numFrames;
    };

    auto pause = [] { TestClock::advance(0.4); };

    // The host has stopped.
    auto host = Host {2};
    host.play(20);
    pause();
    check(getPreRoll(host) == 0);

    // And had stopped before what it plays now.
    pause();
    host.play(20);
    pause();
    host.play(5);
    check(getPreRoll(host) == 5 * blockSize);

    // More than is held, with nobody to take it: what came last was dropped.
    auto unheard = Host {2};
    unheard.play(200);
    check(getPreRoll(unheard) == 0);

    // At another rate.
    auto changed = Host {2};
    changed.play(20);
    prepareAt(changed.plugin, 96000.0);
    check(getPreRoll(changed) == 0);
};

auto tHandOver = test("Plugin/startsAndStopsWhileTheHostPlays") = []
{
    auto folder = TestFolder {};
    auto host = Host {2};
    auto isPlaying = std::atomic {true};
    auto audioThread = std::thread {[&]
                                    {
                                        while (isPlaying)
                                        {
                                            host.play(1);
                                            eacp::Time::sleep(eacp::Time::MS {1});
                                        }
                                    }};

    auto& performance = host.plugin.performance;

    for (auto count = 0; count < 10; ++count)
    {
        host.plugin.startPerformance(folder.folder.path());
        eacp::Time::sleep(eacp::Time::MS {30});
        check(!performance.isInterrupted());

        if (count % 2 == 0)
            performance.discard();
        else
            check(performance.stop()->isComplete);
    }

    isPlaying = false;
    audioThread.join();
    check(folder.count() == 5);
};

auto tUnknown = test("RecordedParams/ignoreWhatTheyDoNotKnow") = []
{
    auto params = VisualizerParams {};
    auto recorded = RecordedParams {params};
    auto defaults = getValues(recorded);
    auto& knob = params.look.getParams().front();
    knob.setValue(knob.maxValue());

    auto nothing = std::numeric_limits<float>::quiet_NaN();
    auto huge = std::numeric_limits<float>::max();

    recorded.apply({{"scene", 5.f, "a scene of the future"},
                    {"palette", nothing, ""},
                    {"look.unknown", 1.f, ""},
                    {"", huge, "text"},
                    {knob.id(), nothing, ""}});
    check(getValues(recorded) == defaults);

    recorded.apply({{knob.id(), huge, ""}, {"scene", huge, ""}});
    check(knob.getValue() == knob.maxValue());

    recorded.apply({});
    check(getValues(recorded) == defaults);
};

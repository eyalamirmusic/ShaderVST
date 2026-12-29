#pragma once

#include "../Common/CanDraw.h"
#include "../Common/TestFolder.h"

#include <ShaderVST/Performance/PerformanceWriter.h>
#include <Visualizer/MovieRender.h>

#include <eacp/Core/Threads/EventLoop.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <iostream>
#include <optional>
#include <stdexcept>

namespace ShaderVST
{

struct TestChange
{
    std::int64_t frame = 0;
    std::string id;

    // As a session saves it, or a number.
    std::string text {};
    float value = 0.f;
};

// A chord with a beat.
inline float playMusic(double seconds)
{
    constexpr auto twoPi = 6.283185307179586;
    auto beat = std::exp(-8.0 * std::fmod(seconds + 10.0, 0.25));
    auto sample = 0.5 * beat * std::sin(twoPi * 55.0 * seconds);

    for (auto partial = 1; partial <= 14; ++partial)
        sample +=
            0.1 / partial * std::sin(twoPi * 220.0 * partial * partial * seconds);

    return static_cast<float>(sample);
}

struct TestPerformance
{
    void write(const eacp::FilePath& path) const
    {
        auto params = VisualizerParams {};
        auto recorded = RecordedParams {params};
        params.scene.fromStateText(scene);

        auto start = PerformanceFile::Start {.format = format};

        for (auto index = 0; index < recorded.getNumControls(); ++index)
        {
            auto value = recorded.getValue(index);
            start.controls.push_back(
                {recorded.getId(index), value, recorded.getText(index, value)});
        }

        auto writer = PerformanceWriter {path, start};

        for (auto& change: changes)
            for (auto index = 0; index < recorded.getNumControls(); ++index)
                if (recorded.getId(index) == change.id)
                    writer.addChange({change.frame,
                                      static_cast<std::uint32_t>(index),
                                      change.value,
                                      change.text});

        if (numPreRollFrames > 0)
            writer.addPreRoll(getPointers(makeAudio(-numPreRollFrames, 0)).data(),
                              numPreRollFrames);

        writer.addAudio(getPointers(makeAudio(0, numFrames)).data(), numFrames);
        writer.finish();
    }

    using Audio = std::vector<std::vector<float>>;

    Audio makeAudio(int from, int to) const
    {
        auto channel = std::vector<float> {};

        for (auto n = from; n < to; ++n)
            channel.push_back(sound(n / format.sampleRate));

        return Audio(static_cast<std::size_t>(format.numChannels), channel);
    }

    static std::vector<const float*> getPointers(const Audio& audio)
    {
        static auto kept = Audio {};
        kept = audio;
        auto pointers = std::vector<const float*> {};

        for (auto& channel: kept)
            pointers.push_back(channel.data());

        return pointers;
    }

    std::string scene = "tunnel";
    RecordedAudioFormat format {};
    int numFrames = 48000;
    int numPreRollFrames = 24000;
    std::vector<TestChange> changes {};
    std::function<float(double)> sound = playMusic;
};

inline constexpr auto smallMovie = MovieFormat {.width = 480, .height = 270};

using Pictures = std::vector<eacp::Graphics::Image>;

// All of them, the pre-roll's too. Between frames, wait() may do anything.
inline Pictures drawPictures(
    const eacp::FilePath& path,
    const MovieFormat& format = smallMovie,
    const std::function<void()>& wait = [] {})
{
    auto reader = PerformanceReader {path};
    auto picture = PerformancePicture {reader, format};
    auto pictures = Pictures {};

    while (picture.getNextFrame() < picture.getNumFrames())
    {
        if (!eacp::Threads::runEventLoopUntil(
                [&] { return picture.prepareNextFrame(); }, eacp::Time::MS {60000}))
            throw std::runtime_error("The scene did not load");

        pictures.push_back(picture.drawNextFrame());
        wait();
    }

    return pictures;
}

inline bool isSame(const eacp::Graphics::Image& a, const eacp::Graphics::Image& b)
{
    if (a.width() != b.width() || a.height() != b.height())
        return false;

    auto size = static_cast<std::size_t>(a.width()) * a.height() * 4;
    return size > 0
           && std::equal(
               a.pixels().data(), a.pixels().data() + size, b.pixels().data());
}

// The first that differs, counted from the performance's start.
inline std::optional<std::int64_t>
    findDifference(const eacp::FilePath& path, const Pictures& a, const Pictures& b)
{
    auto reader = PerformanceReader {path};
    auto numBefore = PerformancePicture {reader, smallMovie}.getNumPreRollFrames();

    for (auto n = std::size_t {0}; n < std::min(a.size(), b.size()); ++n)
        if (!isSame(a[n], b[n]))
            return static_cast<std::int64_t>(n) - numBefore;

    return {};
}

// What onFinished got, or "running" if that took too long.
inline std::string renderMovie(const MovieOptions& options)
{
    auto result = std::string {"running"};
    auto render =
        MovieRender {options, [&](const std::string& error) { result = error; }};
    eacp::Threads::runEventLoopUntil([&] { return !render.isRunning(); },
                                     eacp::Time::MS {120000});
    return result;
}

} // namespace ShaderVST

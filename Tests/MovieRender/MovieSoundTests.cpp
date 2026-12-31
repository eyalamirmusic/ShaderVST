#include "MovieSound.h"
#include "TestPerformance.h"

#include <eacp/Video/Demux/Mp4Demuxer.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>

using namespace nano;
using namespace ShaderVST;

namespace
{
constexpr auto clickSeconds = 0.75;

float playClick(double seconds)
{
    auto since = seconds - clickSeconds;
    return since >= 0.0 && since < 0.002 ? 0.9f : 0.f;
}

float playNothing(double)
{
    return 0.f;
}

double findLoudest(const MovieSound& sound)
{
    auto loudest = std::ranges::max_element(
        sound.samples, {}, [](float sample) { return std::abs(sample); });
    return sound.startSeconds
           + static_cast<double>(loudest - sound.samples.begin()) / sound.sampleRate;
}

void checkClick(double sampleRate, int numChannels)
{
    auto folder = TestFolder {};
    auto performance = TestPerformance {.scene = "oscilloscope",
                                        .format = {sampleRate, numChannels},
                                        .numFrames = static_cast<int>(sampleRate),
                                        .sound = playClick};
    auto path = folder / "Click.shadervst";
    performance.write(path);
    performance.sound = playNothing;
    performance.write(folder / "Silence.shadervst");

    auto shown = findDifference(
        path, drawPictures(path), drawPictures(folder / "Silence.shadervst"));
    check(shown == std::int64_t {45});

    auto movie = folder / "Click.mp4";
    check(renderMovie({.performance = path, .movie = movie, .format = smallMovie})
          == "");

    auto sound = readMovieSound(movie);
    auto seconds = findLoudest(sound);
    auto length = static_cast<double>(sound.samples.size()) / sound.sampleRate;
    std::cout << "  " << sampleRate << " Hz: click at " << seconds << " s of "
              << length << " s" << std::endl;
    check(sound.numChannels == numChannels);
    check(std::abs(seconds - clickSeconds) < 0.004);
    check(std::abs(length - 1.0) < 1.0 / 60.0);

    auto demuxer = eacp::Video::Mp4Demuxer {};
    check(demuxer.open(movie));
    check(std::abs(
              demuxer.toSeconds(static_cast<std::int64_t>(demuxer.track().duration))
              - 1.0)
          < 0.001);
}
} // namespace

auto tClick = test("MovieRender/showsAndPlaysAClickTogether") = []
{
    if (!canDraw())
        return;

    checkClick(48000.0, 2);
    checkClick(96000.0, 2);
    checkClick(44100.0, 1);
};

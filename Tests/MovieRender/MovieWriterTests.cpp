#include "TestPerformance.h"

#include <Visualizer/MovieWriter.h>
#include <Visualizer/SoundPackets.h>

#include <eacp/Video/Demux/Mp4Demuxer.h>

#include <NanoTest/NanoTest.h>

#include <set>

using namespace nano;
using namespace ShaderVST;

namespace
{
constexpr auto blockSize = MovieWriter::soundBlockSize;
constexpr auto framesPerSecond = 60;

struct TestMovie
{
    std::int64_t getNumSoundFrames() const
    {
        return std::int64_t {numBlocks} * blockSize + numExtraFrames;
    }

    std::int64_t getNumPictures() const
    {
        return getNumSoundFrames() * framesPerSecond / sampleRate;
    }

    // The way an encoder drops blocks: what follows keeps its time.
    void write(const eacp::FilePath& path, const std::set<int>& dropped) const
    {
        auto encoder = eacp::Video::makeEncoder();
        auto spec = eacp::Video::EncoderSpec {
            .video = {.width = 128,
                      .height = 128,
                      .bitrate = 500000,
                      .fps = framesPerSecond},
            .audio = eacp::Video::AudioSpec {.sampleRate = sampleRate,
                                             .numChannels = numChannels,
                                             .bitrate = 128000 * numChannels}};
        check(encoder->begin(path, spec));

        auto image = eacp::Graphics::Image {128, 128};
        auto picture = std::int64_t {0};

        for (auto block = 0; block < numBlocks; ++block)
        {
            auto start = std::int64_t {block} * blockSize;
            auto isLast = block == numBlocks - 1;
            auto numFrames = blockSize + (isLast ? numExtraFrames : 0);
            auto end = start + numFrames;

            for (; picture < end * framesPerSecond / sampleRate; ++picture)
            {
                encoder->waitUntilReady(eacp::Time::MS {10000});
                encoder->appendImage(
                    image, static_cast<double>(picture) / framesPerSecond + 1.0e-7);
            }

            if (dropped.contains(block))
                continue;

            auto samples = std::vector<float> {};

            for (auto n = start; n < end; ++n)
                samples.push_back(playMusic(static_cast<double>(n) / sampleRate));

            auto pointers = std::vector<const float*>(
                static_cast<std::size_t>(numChannels), samples.data());
            encoder->appendAudio({pointers.data(), numChannels, numFrames},
                                 static_cast<double>(start) / sampleRate + 1.0e-7);
        }

        auto finished = encoder->finish();
        check(eacp::Threads::runEventLoopUntil([&] { return finished.isReady(); },
                                               eacp::Time::MS {60000}));
    }

    bool isComplete(const std::set<int>& dropped) const
    {
        auto folder = TestFolder {};
        auto path = folder / "Movie.mp4";
        write(path, dropped);

        auto demuxer = eacp::Video::Mp4Demuxer {};
        check(demuxer.open(path));
        check(demuxer.samples().size() == getNumPictures());

        std::cout << "  " << sampleRate << " Hz, " << dropped.size()
                  << " blocks dropped: " << countSoundPackets(path)
                  << " packets for " << getNumSoundFrames() << " frames, "
                  << demuxer.audioTrack().seconds() << " s" << std::endl;

        return MovieWriter::isComplete(path, getNumPictures(), getNumSoundFrames());
    }

    int sampleRate = 48000;
    int numChannels = 2;
    int numBlocks = 12;
    int numExtraFrames = 0;
};

void checkLosses(const TestMovie& movie)
{
    check(movie.isComplete({}));

    for (auto block: {0, movie.numBlocks / 2, movie.numBlocks - 1})
        check(!movie.isComplete({block}));

    check(!movie.isComplete({2, 7}));
}
} // namespace

auto tLostSound = test("MovieWriter/noticesEveryLostBlockOfSound") = []
{
    checkLosses({});
    checkLosses({.numExtraFrames = 1});
    checkLosses({.numExtraFrames = 1023});
    checkLosses({.sampleRate = 44100, .numChannels = 1, .numExtraFrames = 700});
};

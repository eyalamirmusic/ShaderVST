#include "../Common/MovieFrames.h"
#include "MovieSound.h"
#include "TestPerformance.h"

#include <Visualizer/SoundPackets.h>

#include <eacp/Core/Utils/File.h>
#include <eacp/Video/Demux/Mp4Demuxer.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <array>
#include <cmath>

using namespace nano;
using namespace ShaderVST;
using eacp::Graphics::Image;

namespace
{
constexpr auto clearMovie =
    MovieFormat {.width = 480, .height = 270, .transparentBackground = true};

bool canWriteTransparent()
{
    if (canDraw() && MovieRender::canBeTransparent())
        return true;

    std::cout << "  skipped: no movies with alpha here" << std::endl;
    return false;
}

struct Studio
{
    explicit Studio(const TestPerformance& performance)
    {
        performance.write(options.performance);
    }

    MovieFrames render(const MovieFormat& format)
    {
        options.movie = folder / ("Movie" + std::string {format.getExtension()});
        options.format = format;
        check(renderMovie(options) == "");
        return decode(options.movie);
    }

    std::uint64_t getMovieSize() const { return eacp::File {options.movie}.size(); }

    TestFolder folder;
    MovieOptions options {.performance = folder / "Take.shadervst"};
};

struct AlphaRange
{
    float lowest = 1.f;
    float highest = 0.f;
};

AlphaRange findAlphaRange(const Image& image)
{
    auto range = AlphaRange {};

    for (auto y = 0; y < image.height(); ++y)
        for (auto x = 0; x < image.width(); ++x)
        {
            auto alpha = image.at(x, y).a;
            range.lowest = std::min(range.lowest, alpha);
            range.highest = std::max(range.highest, alpha);
        }

    return range;
}

// At the top left, top right, bottom left and bottom right.
std::array<float, 4> getCornerAlphas(const Image& image)
{
    auto right = image.width() - 1;
    auto bottom = image.height() - 1;
    return {image.at(0, 0).a,
            image.at(right, 0).a,
            image.at(0, bottom).a,
            image.at(right, bottom).a};
}

// The top right may get a glow from the highest notes.
bool hasClearCorners(const Image& image)
{
    auto [topLeft, topRight, bottomLeft, bottomRight] = getCornerAlphas(image);
    return topLeft == 0.f && topRight < 0.05f && bottomLeft == 0.f
           && bottomRight == 0.f;
}

struct Difference
{
    double colour = 0.0;
    double alpha = 0.0;
};

// The mean of all pixels and channels, in steps of 255. A movie's colours are
// premultiplied and a picture's are straight.
Difference compare(const Image& movie, const Image& picture)
{
    auto sum = Difference {};

    for (auto y = 0; y < movie.height(); ++y)
        for (auto x = 0; x < movie.width(); ++x)
        {
            auto actual = movie.at(x, y);
            auto wanted = picture.at(x, y);
            sum.alpha += std::abs(actual.a - wanted.a);
            sum.colour += (std::abs(actual.r - wanted.r * wanted.a)
                           + std::abs(actual.g - wanted.g * wanted.a)
                           + std::abs(actual.b - wanted.b * wanted.a))
                          / 3.f;
        }

    auto scale = 255.0 / movie.width() / movie.height();
    return {sum.colour * scale, sum.alpha * scale};
}

void print(const char* what, const Difference& difference, std::uint64_t fileSize)
{
    std::cout << "  " << what << ": colour off by " << difference.colour
              << ", alpha by " << difference.alpha << " of 255, " << fileSize
              << " bytes" << std::endl;
}

double getLength(const MovieSound& sound)
{
    return static_cast<double>(sound.samples.size()) / sound.sampleRate;
}

// Where it starts tells sound that was lost from what AAC adds before it, which a
// reader should leave out.
void print(const MovieSound& sound, std::int64_t numPackets)
{
    auto isHeard = [](float sample) { return std::abs(sample) > 0.02f; };
    auto first = std::ranges::find_if(sound.samples, isHeard);

    std::cout << "  sound of " << getLength(sound) << " s: " << sound.samples.size()
              << " samples at " << sound.sampleRate << " Hz from " << numPackets
              << " packets, heard from sample " << first - sound.samples.begin()
              << std::endl;
}
} // namespace

auto tClear = test("TransparentMovie/showsOnlyTheVisual") = []
{
    if (!canWriteTransparent())
        return;

    auto studio = Studio {{.scene = "spectrum"}};
    auto usual = studio.render(smallMovie);
    auto opaque = drawPictures(studio.options.performance, smallMovie).back();
    auto usualDifference = compare(usual.last, opaque);
    print("H.264", usualDifference, studio.getMovieSize());

    auto movie = studio.render(clearMovie);
    auto picture = drawPictures(studio.options.performance, clearMovie).back();
    auto difference = compare(movie.last, picture);
    print("HEVC with alpha", difference, studio.getMovieSize());

    auto alpha = findAlphaRange(movie.last);
    std::cout << "  alpha " << alpha.lowest << " to " << alpha.highest
              << ", at the top right " << getCornerAlphas(movie.last)[1]
              << ", drawn as " << getCornerAlphas(picture)[1] << std::endl;

    if (auto folder = eacp::getEnv("SHADERVST_EDITOR_PICTURES"))
    {
        movie.last.save(*folder + "/clear-movie.png");
        picture.save(*folder + "/clear-picture.png");
    }

    check(movie.count == 60);
    check(movie.width == 480 && movie.height == 270);
    check(hasClearCorners(movie.last));
    check(alpha.highest > 0.95f);
    check(difference.colour < 3.0);
    check(difference.alpha < 3.0);

    auto demuxer = eacp::Video::Mp4Demuxer {};
    check(demuxer.open(studio.options.movie));
    check(demuxer.track().codec == eacp::Video::Mp4Codec::Hevc);
    check(std::abs(
              demuxer.toSeconds(static_cast<std::int64_t>(demuxer.track().duration))
              - 1.0)
          < 0.001);

    auto sound = readMovieSound(studio.options.movie);
    print(sound, countSoundPackets(studio.options.movie));
    check(sound.numChannels == 2);
    check(std::abs(getLength(sound) - 1.0) < 1.0 / 60.0);
    check(std::ranges::any_of(sound.samples,
                              [](float sample) { return sample > 0.1f; }));
};

auto tFileSize = test("TransparentMovie/isAboutAsLargeAsTheUsualOne") = []
{
    if (!canWriteTransparent())
        return;

    if (getMovieFormat() == smallMovie)
        return;

    auto studio = Studio {{.scene = "spectrum", .numFrames = 2 * 48000}};
    studio.render({});
    auto usualSize = studio.getMovieSize();
    auto movie = studio.render({.transparentBackground = true});
    auto size = studio.getMovieSize();
    std::cout << "  1920x1080, 60 fps, 2 s: H.264 " << usualSize
              << " bytes, HEVC with alpha " << size << " bytes" << std::endl;
    check(movie.count == 120);
    check(movie.width == 1920 && movie.height == 1080);
    check(size < 2 * usualSize);
};

auto tSolid = test("TransparentMovie/keepsASolidVisualSolid") = []
{
    if (!canWriteTransparent())
        return;

    auto movie = Studio {{.scene = "tunnel"}}.render(clearMovie);
    check(movie.count == 60);
    check(findAlphaRange(movie.last).lowest == 1.f);
};

auto tSwitch = test("TransparentMovie/followsTheVisuals") = []
{
    if (!canWriteTransparent())
        return;

    auto change = TestChange {.frame = 24000, .id = "scene"};
    change.text = "spectrum";
    auto toClear = Studio {{.scene = "tunnel", .changes = {change}}};
    check(hasClearCorners(toClear.render(clearMovie).last));

    change.text = "tunnel";
    auto toSolid = Studio {{.scene = "spectrum", .changes = {change}}};
    check(findAlphaRange(toSolid.render(clearMovie).last).lowest == 1.f);
};

auto tExtension = test("TransparentMovie/needsItsOwnTypeOfFile") = []
{
    if (!canWriteTransparent())
        return;

    auto studio = Studio {{.scene = "spectrum", .numFrames = 4800}};
    studio.options.format = clearMovie;
    studio.options.movie = studio.folder / "Movie.mp4";
    check(renderMovie(studio.options).ends_with("must be a .mov file."));
    check(studio.folder.count() == 1);
};

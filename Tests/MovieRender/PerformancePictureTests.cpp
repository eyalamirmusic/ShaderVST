#include "../Common/ModelledScenes.h"
#include "TestPerformance.h"

#include <NanoTest/NanoTest.h>

#include <random>

using namespace nano;
using namespace ShaderVST;

namespace
{
// How far a frame may be from itself drawn again. The difference is per channel,
// of 255.
struct Tolerance
{
    int pixels = 0;
    int difference = 0;
};

// Neon Alley's last bit is not always repeatable, and the cause is unknown.
constexpr auto neonAlleyMaxPixels = 8;
constexpr auto neonAlleyMaxDifference = 1;

bool isWithin(const eacp::Graphics::Image& a,
              const eacp::Graphics::Image& b,
              const Tolerance& tolerance,
              std::int64_t frame)
{
    if (isSame(a, b))
        return true;

    if (a.width() != b.width() || a.height() != b.height())
    {
        std::cout << "Frame " << frame << " differs in size\n";
        return false;
    }

    auto numPixels = static_cast<std::size_t>(a.width()) * a.height();
    auto numDiffering = 0;
    auto largest = 0;

    for (auto pixel = std::size_t {0}; pixel < numPixels; ++pixel)
    {
        auto difference = 0;

        for (auto n = pixel * 4; n < pixel * 4 + 4; ++n)
            difference = std::max(
                difference, std::abs(int {a.pixels()[n]} - int {b.pixels()[n]}));

        numDiffering += difference > 0 ? 1 : 0;
        largest = std::max(largest, difference);
    }

    if (numPixels > 0 && numDiffering <= tolerance.pixels
        && largest <= tolerance.difference)
        return true;

    std::cout << "Frame " << frame << ": " << numDiffering
              << " pixels differ, the largest difference is " << largest << "/255\n";
    return false;
}

bool areRepeated(const eacp::FilePath& path,
                 const Pictures& a,
                 const Pictures& b,
                 const Tolerance& tolerance)
{
    auto reader = PerformanceReader {path};
    auto numBefore = PerformancePicture {reader, smallMovie}.getNumPreRollFrames();
    auto repeated = true;

    for (auto n = std::size_t {0}; n < std::min(a.size(), b.size()); ++n)
    {
        auto frame = static_cast<std::int64_t>(n) - numBefore;
        repeated = isWithin(a[n], b[n], tolerance, frame) && repeated;
    }

    return repeated;
}

void checkIsRepeatable(const TestPerformance& performance,
                       const Tolerance& tolerance = {})
{
    if (!canDraw())
        return;

    auto folder = TestFolder {};
    auto path = folder / "Take.shadervst";
    performance.write(path);

    auto random = std::minstd_rand {1};
    auto waitAWhile = [&]
    {
        auto milliseconds = static_cast<std::int64_t>(random() % 12);
        eacp::Threads::runEventLoopFor(eacp::Time::MS {milliseconds});
    };

    auto first = drawPictures(path);
    auto second = drawPictures(path, smallMovie, waitAWhile);
    check(first.size() == second.size() && first.size() > 60);
    check(areRepeated(path, first, second, tolerance));
    check(!isSame(first[first.size() - 2], first.back()));
}

constexpr auto audioPerFrame = 800;

struct ChangeFinder
{
    // From when on the change shows.
    std::optional<std::int64_t> find(const TestChange& change)
    {
        auto changed = draw({change});
        return findDifference(path, steady, changed);
    }

    Pictures draw(const std::vector<TestChange>& changes)
    {
        performance.changes = changes;
        performance.write(path);
        return drawPictures(path);
    }

    TestFolder folder;
    eacp::FilePath path = folder / "Take.shadervst";
    TestPerformance performance {.scene = "spectrum",
                                 .numFrames = 40 * audioPerFrame};
    Pictures steady = draw({});
};
} // namespace

auto tTunnel = test("PerformancePicture/isTheSameEveryTime") = []
{ checkIsRepeatable({.changes = {{24000, "scene", "terrain"}}}); };

auto tHiFi = test("PerformancePicture/isTheSameEveryTimeWithAModel") = []
{
    if (!leavesOut("hifi"))
        checkIsRepeatable({.changes = {{16000, "scene", "hifi"}}});
};

auto tNeonAlley =
    test("PerformancePicture/isTheSameEveryTimeWithAnotherQuality") = []
{
    if (!leavesOut("neon-alley"))
        checkIsRepeatable({.scene = "neon-alley",
                           .changes = {{16000, "neon-alley.quality", "High"}}},
                          {neonAlleyMaxPixels, neonAlleyMaxDifference});
};

auto tChange = test("PerformancePicture/showsAChangeInItsFrame") = []
{
    if (!canDraw())
        return;

    auto exposure = TestChange {
        .frame = 30 * audioPerFrame, .id = "look.exposure", .value = 2.f};
    auto finder = ChangeFinder {};
    check(finder.find(exposure) == 30);

    exposure.frame = 30 * audioPerFrame - 1;
    check(finder.find(exposure) == 29);

    check(finder.find({20 * audioPerFrame, "scene", "radial"}) == 20);
    check(finder.find({20 * audioPerFrame, "palette", "sunset"}) == 20);
};

auto tLength = test("PerformancePicture/coversEverySound") = []
{
    auto folder = TestFolder {};
    auto path = folder / "Take.shadervst";

    auto getNumFrames = [&](int numAudioFrames, double sampleRate)
    {
        TestPerformance {.format = {sampleRate, 2}, .numFrames = numAudioFrames}
            .write(path);
        auto reader = PerformanceReader {path};
        return PerformancePicture {reader, smallMovie}.getNumFrames();
    };

    check(getNumFrames(48000, 48000.0) == 60);
    check(getNumFrames(48001, 48000.0) == 61);
    check(getNumFrames(44100, 44100.0) == 60);
    check(getNumFrames(1, 192000.0) == 1);
};

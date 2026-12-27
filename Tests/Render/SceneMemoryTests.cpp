#include "../Common/ModelledScenes.h"

#include <Snapshot/SyntheticMusic.h>

#include <ShaderVST/Render/Renderer.h>
#include <ShaderVST/Scenes/Registry.h>

#include <eacp/Core/Threads/EventLoop.h>
#include <eacp/Graphics/Image/Image.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <string>
#include <vector>

using namespace nano;
using namespace ShaderVST;
using namespace eacp::GPU;

namespace
{
constexpr auto sampleRate = 48000.0;
constexpr auto framesPerSecond = 60;
constexpr auto pictureWidth = 320;
constexpr auto pictureHeight = 180;

bool canDraw()
{
    auto& device = Device::shared();
    return device.isValid() && device.supportsReadback();
}

struct SceneCount
{
    int numAlive = 0;
    int numMade = 0;
    bool ready = true;
};

std::array<SceneCount, 4> counts;
auto& firstCount = counts[0];
auto& secondCount = counts[1];
auto& thirdCount = counts[2];
auto& fourthCount = counts[3];

// Counts its instances, and is ready when told to be.
template <std::size_t Index>
struct CountedScene final : Scene
{
    CountedScene()
    {
        ++counts[Index].numAlive;
        ++counts[Index].numMade;
    }

    ~CountedScene() override { --counts[Index].numAlive; }

    void prepare(Device&, const Analyzer&, const SceneTarget&) override {}
    bool isReady() const override { return counts[Index].ready; }
};

template <std::size_t Index>
const SceneInfo counted = {.id = "counted",
                           .name = "Counted",
                           .category = "Test",
                           .controls = {},
                           .create = makeScene<CountedScene<Index>>,
                           .target = {.multisampled = false}};

// With every counted scene closed.
void resetCounts()
{
    counts = {};
}

// One renderer that goes from scene to scene, as the editor's does.
class SceneSwitcher final : private GPUView
{
public:
    SceneSwitcher()
    {
        setSampleCount(1);
        setBounds({0.f,
                   0.f,
                   static_cast<float>(pictureWidth),
                   static_cast<float>(pictureHeight)});
    }

    // Draws a frame in which no time passes.
    void show(const SceneInfo& sceneToShow)
    {
        scene = &sceneToShow;
        delta = 0.f;
        renderToImage(1.f);
    }

    bool waitUntilReady()
    {
        // Scenes load on this thread's timers.
        return eacp::Threads::runEventLoopUntil(
            [this] { return renderer->isSceneReady(); }, eacp::Time::MS {60000});
    }

    eacp::Graphics::Image playMusic(double seconds)
    {
        auto image = eacp::Graphics::Image {};
        delta = 1.f / framesPerSecond;

        for (auto frame = 0; frame < std::lround(seconds * framesPerSecond); ++frame)
        {
            music.render(block[0], block[1]);
            renderer->addSamples(block[0], block[1], sampleRate);
            image = renderToImage(1.f);
        }

        return image;
    }

private:
    void render(Frame& frame) override
    {
        if (!renderer)
            renderer.emplace(sampleCount());

        renderer->render(frame, {.scene = *scene, .look = look, .delta = delta});
    }

    static std::vector<float> getLookWithoutGrain()
    {
        auto state = ControlState {Look::getControls()};
        state.set("grain", 0.f);
        return {state.getValues().begin(), state.getValues().end()};
    }

    const SceneInfo* scene = nullptr;
    float delta = 0.f;
    std::vector<float> look = getLookWithoutGrain();
    SyntheticMusic music {sampleRate};
    MakeASound::Buffer block {2, static_cast<int>(sampleRate) / framesPerSecond};
    std::optional<Renderer> renderer;
};

float getBrightest(const eacp::Graphics::Image& image)
{
    auto brightest = 0.f;

    for (auto y = 0; y < image.height(); ++y)
        for (auto x = 0; x < image.width(); ++x)
        {
            auto pixel = image.at(x, y);
            brightest = std::max({brightest, pixel.r, pixel.g, pixel.b});
        }

    return brightest;
}

float getMeanDifference(const eacp::Graphics::Image& expected,
                        const eacp::Graphics::Image& actual)
{
    auto sum = 0.f;

    for (auto y = 0; y < expected.height(); ++y)
        for (auto x = 0; x < expected.width(); ++x)
        {
            auto a = expected.at(x, y);
            auto b = actual.at(x, y);
            sum += std::abs(a.r - b.r) + std::abs(a.g - b.g) + std::abs(a.b - b.b);
        }

    return sum / static_cast<float>(expected.width() * expected.height() * 3);
}
} // namespace

auto tKeepsTwo = test("SceneMemory/keepsTheShownSceneAndTheOneBefore") = []
{
    if (!canDraw())
        return;

    resetCounts();

    {
        auto switcher = SceneSwitcher {};
        switcher.show(counted<0>);
        switcher.show(counted<1>);
        check(firstCount.numAlive == 1 && secondCount.numAlive == 1);

        switcher.show(counted<2>);
        check(firstCount.numAlive == 0);
        check(secondCount.numAlive == 1 && thirdCount.numAlive == 1);

        switcher.show(counted<3>);
        check(secondCount.numAlive == 0);
        check(thirdCount.numAlive == 1 && fourthCount.numAlive == 1);

        switcher.show(counted<2>);
        switcher.show(counted<3>);
        check(thirdCount.numMade == 1 && fourthCount.numMade == 1);

        switcher.show(counted<0>);
        check(firstCount.numAlive == 1 && firstCount.numMade == 2);
        check(thirdCount.numAlive == 0 && fourthCount.numAlive == 1);
    }

    check(firstCount.numAlive == 0 && fourthCount.numAlive == 0);
};

auto tWaits = test("SceneMemory/aLoadingSceneIsReleasedOnlyOnceReady") = []
{
    if (!canDraw())
        return;

    resetCounts();
    firstCount.ready = false;

    auto switcher = SceneSwitcher {};
    switcher.show(counted<0>);
    switcher.show(counted<1>);
    switcher.show(counted<2>);
    switcher.show(counted<3>);
    check(firstCount.numAlive == 1);
    check(secondCount.numAlive == 0);

    firstCount.ready = true;
    switcher.show(counted<3>);
    check(firstCount.numAlive == 0);
    check(thirdCount.numAlive == 1 && fourthCount.numAlive == 1);
};

auto tReturns = test("SceneMemory/aSceneShownAgainWhileLoadingIsKept") = []
{
    if (!canDraw())
        return;

    resetCounts();
    firstCount.ready = false;

    auto switcher = SceneSwitcher {};
    switcher.show(counted<0>);
    switcher.show(counted<1>);
    switcher.show(counted<2>);
    switcher.show(counted<0>);
    firstCount.ready = true;
    switcher.show(counted<0>);
    check(firstCount.numAlive == 1 && firstCount.numMade == 1);
};

auto tReopens = test("SceneMemory/aReleasedSceneDrawsTheSameWhenReopened") = []
{
    if (!canDraw())
        return;

    constexpr auto seconds = 0.7;
    constexpr auto mostDifference = 1.f / 255.f;
    resetCounts();

    for (auto* scene: getScenes())
    {
        auto id = std::string {scene->id};

        if (isModelled(id) && leavesOut(id))
            continue;

        auto untouched = SceneSwitcher {};
        untouched.show(*scene);
        check(untouched.waitUntilReady(), id);
        auto expected = untouched.playMusic(seconds);

        auto switcher = SceneSwitcher {};
        switcher.show(*scene);
        check(switcher.waitUntilReady(), id);
        switcher.show(counted<0>);
        switcher.show(counted<1>);
        switcher.show(*scene);
        check(switcher.waitUntilReady(), id);
        auto reopened = switcher.playMusic(seconds);

        auto difference = getMeanDifference(expected, reopened);
        check(getBrightest(reopened) > 0.2f, id);
        check(difference <= mostDifference,
              id + " reopened is off by " + std::to_string(difference));
    }
};

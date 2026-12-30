#include <Snapshot/HeadlessRenderer.h>

#include <ShaderVST/Scenes/Registry.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

using namespace nano;
using namespace ShaderVST;
using namespace eacp::GPU;

namespace
{
constexpr auto pictureWidth = 320;
constexpr auto pictureHeight = 180;
constexpr auto secondsOfMusic = 0.7;
constexpr auto oneStep = 1.f / 255.f;

bool canDraw()
{
    auto& device = Device::shared();
    return device.isValid() && device.supportsReadback();
}

eacp::Graphics::Color patch = {};

// One colour all over, as it is in the scene's target.
struct PatchScene final : Scene
{
    void prepare(Device&, const Analyzer&, const SceneTarget&) override {}

    void
        render(Frame& frame, const Texture& target, const SceneFrame& scene) override
    {
        wasTransparent = scene.transparentBackground;
        auto pass = frame.beginPass(target, {.clearColor = patch});
    }

    static inline bool wasTransparent = false;
};

SceneInfo getPatchScene(Transparency transparency)
{
    return {.id = "patch",
            .name = "Patch",
            .category = "Test",
            .controls = {},
            .create = makeScene<PatchScene>,
            .target = {.multisampled = false},
            .transparency = transparency};
}

// Keeps the view's own pixels, before renderToImage() divides the colour by the alpha.
class PremultipliedView final : public GPUView
{
public:
    explicit PremultipliedView(const SceneInfo& sceneToUse)
        : scene(sceneToUse)
    {
        look.set("grain", 1.f);
        setSampleCount(1);
        setBounds({0.f, 0.f, pictureWidth, pictureHeight});
    }

    std::vector<std::uint8_t> play(int numFrames)
    {
        for (auto index = 0; index < numFrames; ++index)
            renderToImage(1.f);

        auto pixels = std::vector<std::uint8_t>(std::size_t {pictureWidth}
                                                * pictureHeight * 4);
        check(isCopied);
        picture.read(pixels.data());
        return pixels;
    }

private:
    static constexpr auto framesPerSecond = 60;
    static constexpr auto sampleRate = 48000.0;

    static Texture makePicture()
    {
        auto descriptor = TextureDescriptor {};
        descriptor.width = pictureWidth;
        descriptor.height = pictureHeight;
        descriptor.format = TextureFormat::BGRA8Unorm;
        descriptor.renderTarget = true;
        return Device::shared().makeTexture(descriptor);
    }

    void render(Frame& frame) override
    {
        music.render(block[0], block[1]);
        renderer.addSamples(block[0], block[1], sampleRate);
        renderer.render(frame,
                        {.scene = scene,
                         .look = look.getValues(),
                         .delta = 1.f / framesPerSecond,
                         .transparentBackground = true});
        isCopied = frame.copyDrawable(picture);
    }

    const SceneInfo& scene;
    ControlState look {Look::getControls()};
    SyntheticMusic music {sampleRate};
    MakeASound::Buffer block {2, static_cast<int>(sampleRate) / framesPerSecond};
    Texture picture = makePicture();
    Renderer renderer {1};
    bool isCopied = false;
};

eacp::Graphics::Color drawPatch(Transparency transparency,
                                const eacp::Graphics::Color& colour,
                                float grain = 0.f)
{
    patch = colour;
    auto scene = getPatchScene(transparency);
    auto renderer = HeadlessRenderer {scene, 64, 64};
    renderer.transparentBackground = true;
    renderer.look.set("grain", grain);
    return renderer.playSilence(secondsOfMusic).at(32, 32);
}

const SceneInfo& requireScene(std::string_view id)
{
    auto* scene = findScene(id);
    check(scene != nullptr);
    return *scene;
}

float getBrightest(const eacp::Graphics::Color& colour)
{
    return std::max({colour.r, colour.g, colour.b});
}

bool isEmpty(const eacp::Graphics::Color& colour)
{
    return colour.a == 0.f;
}

template <typename Predicate>
int countPixels(const eacp::Graphics::Image& image, const Predicate& isCounted)
{
    auto count = 0;

    for (auto y = 0; y < pictureHeight; ++y)
    {
        for (auto x = 0; x < pictureWidth; ++x)
        {
            auto pixel = image.at(x, y);
            count += isCounted(pixel) ? 1 : 0;
        }
    }

    return count;
}
} // namespace

auto tEmptyBackground = test("Transparency/leavesTheBackgroundEmpty") = []
{
    if (!canDraw())
        return;

    for (auto* scene: getScenes())
    {
        if (!scene->canBeTransparent())
            continue;

        auto id = std::string {scene->id};
        auto renderer = HeadlessRenderer {*scene, pictureWidth, pictureHeight};
        renderer.transparentBackground = true;
        renderer.look.set("grain", 1.f);
        auto image = renderer.playMusic(secondsOfMusic);

        // Terrain's ground fills the bottom of the picture.
        auto lowestEmptyRow = id == "terrain" ? 0 : pictureHeight - 1;

        // Ink flows into the corners.
        if (id == "ink")
            check(countPixels(image, isEmpty) > pictureWidth * pictureHeight / 4);
        else
            for (auto y: {0, lowestEmptyRow})
                for (auto x: {0, pictureWidth - 1})
                    check(image.at(x, y).a == 0.f, id + " fills a corner");

        auto mostAlpha = 0.f;

        for (auto y = 0; y < pictureHeight; ++y)
            for (auto x = 0; x < pictureWidth; ++x)
                mostAlpha = std::max(mostAlpha, image.at(x, y).a);

        check(mostAlpha > 0.5f,
              id + " has alpha up to " + std::to_string(mostAlpha));
    }
};

auto tPremultiplied = test("Transparency/neverHasMoreColourThanAlpha") = []
{
    if (!canDraw())
        return;

    for (auto* scene: getScenes())
    {
        if (!scene->canBeTransparent())
            continue;

        auto pixels = PremultipliedView {*scene}.play(40);
        auto numTooBright = 0;

        for (auto pixel = std::size_t {0}; pixel < pixels.size(); pixel += 4)
            numTooBright +=
                std::max({pixels[pixel], pixels[pixel + 1], pixels[pixel + 2]})
                > pixels[pixel + 3];

        check(std::ranges::any_of(pixels, [](auto value) { return value > 0; }));
        check(numTooBright == 0, std::string {scene->id});
    }
};

auto tOpaque = test("Transparency/changesNothingForASceneThatFillsThePicture") = []
{
    if (!canDraw())
        return;

    patch = {0.3f, 0.1f, 0.02f, 0.f};
    auto scene = getPatchScene(Transparency::None);
    auto renderer = HeadlessRenderer {scene, 64, 64};
    auto image = renderer.playSilence(secondsOfMusic);
    renderer.transparentBackground = true;

    check(renderer.drawAgain() == image);
    check(!PatchScene::wasTransparent);
    check(image.at(32, 32).a == 1.f);
};

auto tTurnedOff = test("Transparency/isOffAgainOnceTurnedOff") = []
{
    if (!canDraw())
        return;

    patch = {0.3f, 0.1f, 0.02f, 0.f};
    auto scene = getPatchScene(Transparency::Coverage);
    auto renderer = HeadlessRenderer {scene, 64, 64};
    auto image = renderer.playSilence(secondsOfMusic);
    check(image.at(32, 32).a == 1.f);

    renderer.transparentBackground = true;
    check(renderer.drawAgain().at(32, 32).a < 1.f);
    check(PatchScene::wasTransparent);

    renderer.transparentBackground = false;
    check(renderer.drawAgain() == image);
};

auto tLight = test("Transparency/lightIsAsOpaqueAsItIsBright") = []
{
    if (!canDraw())
        return;

    // Whatever alpha the scene has written.
    for (auto written: {0.f, 1.f, 20.f})
    {
        auto pixel = drawPatch(Transparency::Light, {0.2f, 0.1f, 0.f, written});
        check(pixel.a > 0.2f && pixel.a < 0.9f);
        check(pixel.r > 1.f - 2.f * oneStep);
        check(pixel.g < pixel.r);
    }

    check(drawPatch(Transparency::Light, {0.f, 0.f, 0.f, 1.f}, 1.f).a == 0.f);
};

auto tCoverage = test("Transparency/aDarkSurfaceStillCovers") = []
{
    if (!canDraw())
        return;

    auto solid = drawPatch(Transparency::Coverage, {0.f, 0.f, 0.f, 1.f});
    check(solid.a == 1.f && solid.g < 2.f * oneStep);

    auto half = drawPatch(Transparency::Coverage, {0.f, 0.f, 0.f, 0.5f});
    check(std::abs(half.a - 0.5f) < 2.f * oneStep);

    auto glowing = drawPatch(Transparency::Coverage, {0.f, 0.5f, 0.f, 0.f});
    check(glowing.a > 0.5f && glowing.g > 1.f - 2.f * oneStep);
};

auto tSceneTurnedOff = test("Transparency/aSceneGetsItsBackgroundBack") = []
{
    if (!canDraw())
        return;

    for (auto* id: {"radial", "oscilloscope", "ink"})
    {
        auto renderer =
            HeadlessRenderer {requireScene(id), pictureWidth, pictureHeight};
        renderer.playMusic(secondsOfMusic);
        auto image = renderer.drawAgain();
        check(countPixels(image, isEmpty) == 0, id);

        renderer.transparentBackground = true;
        check(countPixels(renderer.drawAgain(), isEmpty) > 0, id);

        renderer.transparentBackground = false;
        check(renderer.drawAgain() == image, id);
    }
};

auto tDarkSurfaces = test("Transparency/theDarkPartsOfASceneStillCover") = []
{
    if (!canDraw())
        return;

    for (auto* id: {"radial", "ink"})
    {
        auto renderer =
            HeadlessRenderer {requireScene(id), pictureWidth, pictureHeight};
        renderer.transparentBackground = true;
        auto image = renderer.playMusic(secondsOfMusic);

        check(countPixels(image,
                          [](auto& pixel)
                          { return pixel.a > 0.5f && getBrightest(pixel) < 0.8f; })
                  > 0,
              id);
    }
};

auto tQuietRadial = test("Transparency/radialKeepsNoHaloOrStars") = []
{
    if (!canDraw())
        return;

    auto renderer =
        HeadlessRenderer {requireScene("radial"), pictureWidth, pictureHeight};
    renderer.transparentBackground = true;
    renderer.applySetting("stars=2");
    renderer.applySetting("ripples=0");
    renderer.look.set("bloom", 0.f);
    auto image = renderer.playSilence(secondsOfMusic);

    auto numCovered = 0;

    for (auto y = 0; y < pictureHeight; ++y)
        for (auto x = 0; x < pictureWidth / 4; ++x)
            numCovered += image.at(x, y).a > 0.f;

    check(numCovered == 0);
};

auto tQuietTube = test("Transparency/oscilloscopeKeepsNoGlass") = []
{
    if (!canDraw())
        return;

    auto renderer =
        HeadlessRenderer {requireScene("oscilloscope"), pictureWidth, pictureHeight};
    renderer.transparentBackground = true;
    renderer.look.set("bloom", 0.f);
    renderer.applySetting("mode=Waveform");
    auto image = renderer.playSilence(secondsOfMusic);

    auto numCovered = 0;

    for (auto y = 0; y < pictureHeight / 4; ++y)
        for (auto x = 0; x < pictureWidth; ++x)
            numCovered += image.at(x, y).a > 0.f;

    check(numCovered == 0);
    check(image.at(pictureWidth / 2, pictureHeight / 2).a > 0.5f);
};

auto tPaper = test("Transparency/faintInkHasNoneOfThePaperInIt") = []
{
    if (!canDraw())
        return;

    auto renderer =
        HeadlessRenderer {requireScene("ink"), pictureWidth, pictureHeight};
    renderer.transparentBackground = true;
    renderer.applySetting("background=Paper");
    renderer.applySetting("relief=0");
    auto image = renderer.playMusic(secondsOfMusic);

    auto isFaint = [](auto& pixel) { return pixel.a > 0.1f && pixel.a < 0.5f; };
    auto numFaint = countPixels(image, isFaint);
    auto numPale = countPixels(
        image,
        [&](auto& pixel)
        { return isFaint(pixel) && std::min({pixel.r, pixel.g, pixel.b}) > 0.25f; });

    check(countPixels(image, isEmpty) > pictureWidth * pictureHeight / 2);
    check(numFaint > 0);
    check(numPale == 0, std::to_string(numPale) + " of " + std::to_string(numFaint));
};

auto tFadeIn = test("Transparency/theFadeInAlsoFadesTheAlpha") = []
{
    if (!canDraw())
        return;

    for (auto transparency: {Transparency::Light, Transparency::Coverage})
    {
        patch = {0.3f, 0.3f, 0.3f, 1.f};
        auto scene = getPatchScene(transparency);
        auto renderer = HeadlessRenderer {scene, 64, 64};
        renderer.transparentBackground = true;

        auto first = renderer.playSilence(1.0 / 60.0).at(32, 32).a;
        auto later = renderer.playSilence(0.1).at(32, 32).a;
        auto full = renderer.playSilence(secondsOfMusic).at(32, 32).a;
        check(first < 0.2f && first < later && later < full);
    }
};

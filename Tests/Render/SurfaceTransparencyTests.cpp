#include <Snapshot/HeadlessRenderer.h>

#include <ShaderVST/Scenes/Registry.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <string>

using namespace nano;
using namespace ShaderVST;
using namespace eacp::GPU;

// The scenes that have both surfaces, which stay, and a backdrop around them.
namespace
{
constexpr auto pictureWidth = 320;
constexpr auto pictureHeight = 180;
constexpr auto secondsOfMusic = 0.7;

bool canDraw()
{
    auto& device = Device::shared();
    return device.isValid() && device.supportsReadback();
}

const SceneInfo& getScene(std::string_view id)
{
    return *findScene(id);
}

template <typename Image>
float getRowAlpha(const Image& image, int y)
{
    auto sum = 0.f;

    for (auto x = 0; x < pictureWidth; ++x)
        sum += image.at(x, y).a;

    return sum / static_cast<float>(pictureWidth);
}

// The least alpha around the middle of the picture, where the body is.
template <typename Image>
float getMiddleAlpha(const Image& image)
{
    constexpr auto reach = 12;
    auto least = 1.f;

    for (auto y = pictureHeight / 2 - reach; y < pictureHeight / 2 + reach; ++y)
        for (auto x = pictureWidth / 2 - reach; x < pictureWidth / 2 + reach; ++x)
            least = std::min(least, image.at(x, y).a);

    return least;
}
} // namespace

auto tTerrain = test("SurfaceTransparency/terrainLosesOnlyItsSky") = []
{
    if (!canDraw())
        return;

    for (auto fog: {0.f, 0.35f, 1.f})
    {
        auto renderer =
            HeadlessRenderer {getScene("terrain"), pictureWidth, pictureHeight};
        renderer.transparentBackground = true;
        renderer.controls.set("fog", fog);
        auto image = renderer.playMusic(secondsOfMusic);
        auto name = "fog " + std::to_string(fog);

        check(getRowAlpha(image, 0) == 0.f, name + " leaves some sky");
        check(getRowAlpha(image, pictureHeight - 1) > 0.95f,
              name + " leaves holes in the ground");
    }
};

auto tLiquid = test("SurfaceTransparency/onlyGlassLetsTheBackgroundThrough") = []
{
    if (!canDraw())
        return;

    constexpr auto glass = 1;

    for (auto material: {0, glass, 2, 3})
    {
        auto renderer =
            HeadlessRenderer {getScene("liquid"), pictureWidth, pictureHeight};
        renderer.transparentBackground = true;
        renderer.controls.set("material", static_cast<float>(material));
        auto image = renderer.playMusic(secondsOfMusic);
        auto name = "material " + std::to_string(material);

        // A drop can cross the top of the picture, but not its sides.
        for (auto x: {0, pictureWidth - 1})
            for (auto y = 0; y < pictureHeight; ++y)
                check(image.at(x, y).a == 0.f, name + " leaves some backdrop");

        check(getRowAlpha(image, pictureHeight - 1) == 0.f,
              name + " leaves some of the pool");

        auto alpha = getMiddleAlpha(image);
        check(material == glass ? alpha < 0.9f : alpha > 0.99f,
              name + " has alpha " + std::to_string(alpha));
    }
};

auto tToggled = test("SurfaceTransparency/theBackgroundComesBack") = []
{
    if (!canDraw())
        return;

    for (auto* id: {"liquid", "terrain"})
    {
        auto renderer = HeadlessRenderer {getScene(id), pictureWidth, pictureHeight};
        renderer.playMusic(secondsOfMusic);
        auto image = renderer.drawAgain();

        renderer.transparentBackground = true;
        check(renderer.drawAgain().at(0, 0).a == 0.f, id);

        renderer.transparentBackground = false;
        check(renderer.drawAgain() == image, id);
    }
};

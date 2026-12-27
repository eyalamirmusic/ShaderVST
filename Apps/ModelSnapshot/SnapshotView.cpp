#include "SnapshotView.h"

#include "AgxDisplay.h"

#include <cmath>
#include <numbers>
#include <utility>

namespace ShaderVST
{
using namespace EACPModels;
namespace GPU = eacp::GPU;

namespace
{
constexpr auto ballColumns = 24;
constexpr auto ballRows = 12;
constexpr auto wireDrawable = 16.f;

StageLook makeLook(SnapshotScene scene, StageQuality quality)
{
    if (scene == SnapshotScene::NeonAlley)
        return makeNeonAlleyLook(quality);

    return scene == SnapshotScene::HiFi ? makeHiFiLook(quality)
                                        : makeKineticLook(quality);
}

GPU::Texture makeLightTexture(int width, int height)
{
    auto descriptor = GPU::TextureDescriptor {};
    descriptor.width = width;
    descriptor.height = height;
    descriptor.format = GPU::TextureFormat::RGBA16Float;
    descriptor.renderTarget = true;
    return GPU::Device::shared().makeTexture(descriptor);
}

std::string twoDigits(int number)
{
    return (number < 10 ? "0" : "") + std::to_string(number);
}

float toRadians(float degrees)
{
    return degrees * std::numbers::pi_v<float> / 180.f;
}
} // namespace

SnapshotView::SnapshotView(Model model,
                           SnapshotScene sceneToUse,
                           StageQuality quality)
    : scene(sceneToUse)
    , stage(std::move(model), makeLook(sceneToUse, quality))
{
    setSampleCount(1);
    setBounds({0.f, 0.f, wireDrawable, wireDrawable});

    auto pipeline = GPU::RenderPipelineDescriptor {};
    pipeline.colorFormat = GPU::PixelFormat::RGBA16Float;
    pipeline.depth = false;
    auto linear = GPU::OverrideValues {};
    Blocks::setToneCurve(linear, Blocks::ToneCurve::None);
    composite.prepare(pipeline, linear);

    if (scene == SnapshotScene::Kinetic)
        for (auto column = 0; column < ballColumns; ++column)
            for (auto row = 0; row < ballRows; ++row)
                balls.add(stage.findNode("Ball_" + twoDigits(column) + "_"
                                         + twoDigits(row)));
}

ModelStage& SnapshotView::getStage()
{
    return stage;
}

void SnapshotView::setPictureSize(int width, int height)
{
    light.emplace(makeLightTexture(width, height));
    picture.emplace(makeLightTexture(width, height));
}

void SnapshotView::setPose(float amount)
{
    if (scene == SnapshotScene::HiFi)
        poseHiFi(amount);
    else if (scene == SnapshotScene::Kinetic)
        poseKinetic(amount);
    else
        poseNeonAlley(amount);
}

void SnapshotView::poseNeonAlley(float amount)
{
    constexpr auto numSigns = 16;
    constexpr auto signsPerLight = 2;
    constexpr auto resting = 0.1f;
    auto strength = resting + (1.f - resting) * amount;

    for (auto sign = 0; sign < numSigns; ++sign)
    {
        stage.setEmissiveScale(stage.findMaterial("Neon_" + twoDigits(sign)),
                               strength);

        if (sign % signsPerLight == 0)
            stage.setLightScale(
                stage.findLight("NeonLight_" + std::to_string(sign / signsPerLight)),
                strength);
    }

    stage.setRotation(stage.findNode("Fan"), {0.f, 1.f, 0.f}, amount);
}

void SnapshotView::poseHiFi(float amount)
{
    constexpr auto wooferTravel = 0.004f;
    constexpr auto tweeterTravel = 0.0008f;
    constexpr auto needleSweep = -84.f;
    constexpr auto alongZ = Vec3 {0.f, 0.f, 1.f};

    for (const auto* side: {"_L", "_R"})
    {
        auto named = [&](const char* part) { return std::string {part} + side; };
        stage.setTranslation(stage.findNode(named("Woofer")),
                             alongZ * (wooferTravel * amount));
        stage.setTranslation(stage.findNode(named("Tweeter")),
                             alongZ * (tweeterTravel * amount));
        stage.setRotation(stage.findNode(named("Needle")),
                          alongZ,
                          toRadians(needleSweep * amount));
    }
}

void SnapshotView::poseKinetic(float amount)
{
    constexpr auto travel = 2.f;

    for (auto i = 0; i < balls.size(); ++i)
    {
        auto column = static_cast<float>(i / ballRows);
        auto row = static_cast<float>(i % ballRows);
        auto wave = 0.5f + 0.5f * std::sin(column * 0.55f + row * 0.45f);
        stage.setTranslation(balls[i], {0.f, travel * amount * wave, 0.f});
    }
}

eacp::Graphics::Image SnapshotView::develop() const
{
    return developWithAgx(*picture);
}

void SnapshotView::render(GPU::Frame& frame)
{
    stage.render(frame, *light);

    auto bloomSettings = Blocks::BloomSettings {};
    bloomSettings.enabled = true;
    bloomSettings.intensity = 0.25f;
    bloomSettings.threshold = 1.5f;
    bloom.render(frame, *light, bloomSettings);
    bloom.setComposite(composite.bloom, bloomSettings.intensity);
    composite.sceneImage = *light;

    {
        auto pass = frame.beginPass(*picture);
        composite.draw(pass);
    }

    auto shown = frame.beginPass();
}

} // namespace ShaderVST

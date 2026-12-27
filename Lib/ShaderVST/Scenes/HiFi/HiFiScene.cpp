#include "HiFiMotion.h"
#include "HiFiPicture.h"
#include "HiFiStage.h"

#include <ShaderVST/Models/StageAssets.h>
#include <ShaderVST/Models/StageLoading.h>
#include <ShaderVST/Render/Scene.h>

#include <eacp/Core/Utils/Logging.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <future>
#include <numbers>
#include <optional>
#include <utility>

namespace ShaderVST
{
namespace
{
using namespace HiFi;
using EACPModels::Vec3;

constexpr std::string_view shots[] = {"Hero", "Valves", "Meters", "Slow Tour"};
constexpr std::string_view qualities[] = {"Low", "High"};

constexpr auto camera = Control::choice("camera", "Camera", shots);
constexpr auto coneTravel = Control::percent("coneTravel", "Cone Travel", 0.7f);
constexpr auto valveGlow = Control::percent("valveGlow", "Valve Glow", 1.f, 2.5f);
constexpr auto valveTint = Control::percent("valveTint", "Valve Tint", 0.f);
constexpr auto needleResponse =
    Control::slider("needleResponse", "Needle Response", 80.f, 1200.f, 300.f)
        .withUnit(" ms")
        .withSkew(2.f)
        .withDecimals(0);
constexpr auto roomLight = Control::percent("roomLight", "Room Light", 1.f, 2.f);
constexpr auto cameraDrift =
    Control::percent("cameraDrift", "Camera Drift", 0.5f, 2.f);
constexpr auto quality = Control::choice("quality", "Quality", qualities);

constexpr Control controls[] = {camera,
                                coneTravel,
                                valveGlow,
                                valveTint,
                                needleResponse,
                                roomLight,
                                cameraDrift,
                                quality};

struct Import
{
    EACPModels::ImportResult result;
    StageLook look;
};

Import importSet()
{
    auto result = importStageModel("HiFi.glb");

    if (result.model)
        adjustForScreen(*result.model);

    return {std::move(result), makeHiFiLook(StageQuality::Low)};
}

float getLuminance(const Vec3& colour)
{
    return dot(colour, {0.2126f, 0.7152f, 0.0722f});
}

Vec3 getPaletteLight(const Palette& palette, float position, float luminance)
{
    auto colour = palette.getColour(position);
    auto light = Vec3 {colour.red, colour.green, colour.blue};

    // So dark blues are not turned up until they drown everything.
    return light * (luminance / std::max(getLuminance(light), 0.25f));
}

// 1 for the louder channel. The bass is measured for both channels together, so this
// divides it between the woofers.
float getChannelShare(float channelLevel, const Loudness& loudness)
{
    auto louder = std::max(loudness.left, loudness.right);
    return louder > 0.f ? channelLevel / louder : 0.f;
}

class HiFiScene final : public Scene
{
public:
    void prepare(eacp::GPU::Device& device,
                 const Analyzer&,
                 const SceneTarget& target) override
    {
        import = std::async(std::launch::async, importSet);
        picture.emplace(device, target);
        loading.start([this] { return loadNextPart(); });
    }

    bool isReady() const override { return !loading.isRunning(); }

    void render(eacp::GPU::Frame& frame,
                const eacp::GPU::Texture& target,
                const SceneFrame& sceneFrame) override
    {
        loading.releaseTimer();
        auto isNewSize = picture->resize(sceneFrame.width, sceneFrame.height);

        if (isNewSize || sceneFrame.delta > 0.f
            || &sceneFrame.palette != shownPalette)
            drawPicture(frame, sceneFrame);

        shownPalette = &sceneFrame.palette;
        picture->show(frame, target);
    }

private:
    void drawPicture(eacp::GPU::Frame& frame, const SceneFrame& sceneFrame)
    {
        if (!isReady() || !set || !set->isValid())
        {
            auto dark =
                frame.beginPass(picture->getTexture(), {.label = "HiFi loading"});
            return;
        }

        play(sceneFrame);
        light(sceneFrame);
        set->stage.setView(path->follow(sceneFrame.controls.getChoice<Shot>(camera),
                                        sceneFrame.controls.getFloat(cameraDrift),
                                        kick,
                                        sceneFrame.getAspect(),
                                        sceneFrame.delta));
        set->stage.render(frame, picture->getTexture());
    }

    bool loadNextPart()
    {
        if (!import.valid())
            return set && set->stage.advance();

        if (import.wait_for(std::chrono::seconds {0}) == std::future_status::ready)
            takeImport();

        return import.valid() || set;
    }

    void takeImport()
    {
        auto [result, look] = import.get();

        if (!result.model)
        {
            eacp::LOG("Hi-Fi: ", result.error);
            return;
        }

        set.emplace(std::move(*result.model), std::move(look));
        path.emplace(set->stage);
    }

    void play(const SceneFrame& frame)
    {
        const auto& loudness = frame.loudness;
        auto delta = frame.delta;
        auto response = frame.controls.getFloat(needleResponse) / 1000.f;
        auto travel = frame.controls.getFloat(coneTravel);

        kick = kicks.follow(loudness.low, delta);

        auto moveCone = [&](WooferCone& cone, float channelLevel)
        {
            auto share = getChannelShare(channelLevel, loudness);
            return travel * cone.follow(loudness.low * share, kick * share, delta);
        };

        set->moveWoofers(moveCone(leftCone, loudness.left),
                         moveCone(rightCone, loudness.right));
        set->moveTweeters(dome.follow(loudness.high, delta));
        set->turnNeedles(leftNeedle.follow(loudness.left, response, delta),
                         rightNeedle.follow(loudness.right, response, delta));
    }

    void light(const SceneFrame& frame)
    {
        // Times the stored strength, at rest and added at the loudest.
        constexpr auto restingGlow = 0.16f;
        constexpr auto playingGlow = 0.8f;
        constexpr auto restingLight = 0.6f;
        constexpr auto playingLight = 2.6f;
        constexpr auto meterGlow = 0.85f;
        constexpr auto naturalGlow = Vec3 {1.f, 0.52f, 0.24f};
        constexpr auto storedLight = Vec3 {1.f, 0.36f, 0.09f};

        const auto& values = frame.controls;
        auto glow = values.getFloat(valveGlow);
        auto tinted = values.getFloat(valveTint);
        const auto& heat = valves.follow(frame.bandLevels, frame.delta);

        auto tintAt = [&](float position, const Vec3& natural)
        {
            return lerp(
                natural,
                getPaletteLight(frame.palette, position, getLuminance(natural)),
                tinted);
        };

        for (auto i = 0; i < numValves; ++i)
        {
            auto position = static_cast<float>(i % 4) / 3.f;
            auto strength =
                restingGlow + playingGlow * heat[static_cast<std::size_t>(i)];
            set->heatValve(i, glow * strength, tintAt(position, naturalGlow));
        }

        auto colour = tintAt(0.5f, storedLight);
        set->setValveLight(glow * (restingLight + playingLight * valves.getMean()),
                           {colour.x / storedLight.x,
                            colour.y / storedLight.y,
                            colour.z / storedLight.z});

        breath =
            std::fmod(breath + frame.delta * 1.3f, 2.f * std::numbers::pi_v<float>);
        sag.follow(frame.loudness.low, 0.08f, 0.4f, frame.delta);
        set->lightMeters(meterGlow
                         * (1.f + 0.03f * std::sin(breath) - 0.07f * sag.value));

        set->setQuality(values.getChoice<StageQuality>(quality));
        set->lightRoom({.amount = values.getFloat(roomLight),
                        .rimColour = getPaletteLight(frame.palette, 0.45f, 0.3f)},
                       frame.delta);
    }

    std::future<Import> import;
    std::optional<Picture> picture;
    std::optional<HiFiStage> set;
    std::optional<CameraPath> path;
    StageLoading loading;

    KickFollower kicks;
    WooferCone leftCone;
    WooferCone rightCone;
    TweeterDome dome;
    VuNeedle leftNeedle;
    VuNeedle rightNeedle;
    ValveHeat valves;
    Follower sag;

    float kick = 0.f;
    float breath = 0.f;
    const Palette* shownPalette = nullptr;
};
} // namespace

const SceneInfo& getHiFiScene()
{
    static constexpr auto info =
        SceneInfo {.id = "hifi",
                   .name = "Hi-Fi",
                   .category = "Photoreal",
                   .controls = controls,
                   .create = makeScene<HiFiScene>,
                   .target = {.multisampled = false, .mostPixels = 2.6e6f}};
    return info;
}

} // namespace ShaderVST

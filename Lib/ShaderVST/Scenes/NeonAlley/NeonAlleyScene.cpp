#include "AlleyCamera.h"
#include "AlleyModel.h"
#include "AlleyPicture.h"
#include "NeonSigns.h"
#include "RainShaders.h"

#include <ShaderVST/Models/StageAssets.h>
#include <ShaderVST/Models/StageLoading.h>
#include <ShaderVST/Render/Scene.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <functional>
#include <future>
#include <numbers>
#include <optional>
#include <utility>

namespace ShaderVST
{
namespace
{
using namespace NeonAlley;
using EACPModels::Vec3;
using EACPModels::Vec4;

constexpr std::string_view shots[] = {"Hero", "Low", "End", "Slow dolly"};
constexpr std::string_view qualities[] = {"Low", "High"};

constexpr auto camera = Control::choice("camera", "Camera", shots);
constexpr auto signResponse =
    Control::percent("signResponse", "Sign response", 1.f, 2.f);
constexpr auto restingGlow = Control::percent("restingGlow", "Resting glow", 0.3f);
constexpr auto flicker = Control::percent("flicker", "Flicker", 0.6f);
constexpr auto fogAmount = Control::percent("fog", "Fog", 0.3f);
constexpr auto rainAmount = Control::percent("rain", "Rain", 0.4f);
constexpr auto paletteMix = Control::percent("paletteMix", "Palette mix", 0.f);
constexpr auto quality = Control::choice("quality", "Quality", qualities);

constexpr Control controls[] = {camera,
                                signResponse,
                                restingGlow,
                                flicker,
                                fogAmount,
                                rainAmount,
                                paletteMix,
                                quality};

struct Import
{
    std::optional<Alley> alley;
    StageLook look;
    StageQuality quality = StageQuality::Low;
};

// Reading the file takes longest, and the quality is only known once a frame is
// drawn, so it is looked up after that.
Import importAlley(const std::atomic<StageQuality>& wantedQuality)
{
    auto result = importStageModel("NeonAlley.glb");
    auto wanted = wantedQuality.load();

    if (!result.model)
    {
        eacp::LOG("Neon Alley: ", result.error);
        return {.alley = {}, .look = {}, .quality = wanted};
    }

    auto tracesRays = wanted == StageQuality::High && canTraceStageRays();
    return {makeAlley(std::move(*result.model),
                      tracesRays ? Puddles::Reflective : Puddles::Mirrored),
            makeNeonAlleyLook(wanted),
            wanted};
}

float getLuminance(const Vec3& colour)
{
    return dot(colour, {0.2126f, 0.7152f, 0.0722f});
}

Vec3 toVec3(const Colour& colour)
{
    return {colour.red, colour.green, colour.blue};
}

Vec4 pack(const Vec3& value, float last = 0.f)
{
    return {value.x, value.y, value.z, last};
}

// Everything of one import, with its parts found.
struct AlleySet
{
    AlleySet(Alley alley, StageLook look)
        : signColours(alley.signColours)
        , stage(std::move(alley.model), std::move(look), ModelStage::Start::InSteps)
        , fan(stage.findNode("Fan"))
        , mirroredFan(stage.findNode(std::string {"Fan"} + NeonAlley::mirrored))
        , streetLamp(stage.findMaterial("StreetLamp"))
        , lamp(stage.findLight("Lamp"))
    {
        for (auto i = 0; i < numSigns; ++i)
        {
            auto at = static_cast<std::size_t>(i);
            tubes[at] = stage.findMaterial(numbered("Neon_", i));
            halos[at] = stage.findMaterial(numbered("NeonGlow_", i));
            reflections[at] =
                stage.findNode(numbered("Sign_", i) + NeonAlley::mirrored);
        }

        for (auto i = 0; i < numLights; ++i)
            lights[static_cast<std::size_t>(i)] =
                stage.findLight("NeonLight_" + std::to_string(i));

        for (auto i = 0; i < numWindows; ++i)
            windows[static_cast<std::size_t>(i)] =
                stage.findMaterial("Window_" + std::to_string(i));
    }

    std::array<Vec3, numSigns> signColours;

    ModelStage stage;
    std::array<StageMaterial, numSigns> tubes;
    std::array<StageMaterial, numSigns> halos;
    std::array<StageNode, numSigns> reflections;
    std::array<StageLight, numLights> lights;
    std::array<StageMaterial, numWindows> windows;
    StageNode fan;
    StageNode mirroredFan;
    StageMaterial streetLamp;
    StageLight lamp;

    // Loading captures them before the signs are lit as the controls say.
    bool reflectionsAreOld = true;
};

class NeonAlleyScene final : public Scene
{
public:
    void prepare(eacp::GPU::Device& device,
                 const Analyzer&,
                 const SceneTarget& target) override
    {
        picture.emplace(device, target);
        auto pipeline = target.getPipeline(eacp::GPU::BlendMode::Additive);
        fallingRain.setVertices(screenQuad);
        fallingRain.prepare(pipeline);
        rainRings.setVertices(screenQuad);
        rainRings.prepare(pipeline);
        startImport();
    }

    bool isReady() const override { return set != nullptr || !loading.isRunning(); }
    bool canRelease() const override { return !loading.isRunning(); }

    void render(eacp::GPU::Frame& frame,
                const eacp::GPU::Texture& target,
                const SceneFrame& sceneFrame) override
    {
        auto isNewSize = picture->resize(sceneFrame.width, sceneFrame.height);
        auto isNewPalette = &sceneFrame.palette != shownPalette;
        shownPalette = &sceneFrame.palette;

        // Drawing the same moment again would move the antialiasing's samples.
        if (!set || sceneFrame.delta > 0.f || isNewSize || isNewPalette)
        {
            followImport(sceneFrame);

            if (set && set->stage.isValid())
                drawAlley(frame, sceneFrame);
        }

        auto pass = frame.beginPass(target, {.label = "Neon Alley"});

        if (!set || !set->stage.isValid())
            return;

        picture->draw(pass);
        drawRain(pass, sceneFrame);
    }

private:
    void drawAlley(eacp::GPU::Frame& frame, const SceneFrame& sceneFrame)
    {
        signs.follow(sceneFrame);
        lightSigns(sceneFrame);
        lightWindows(sceneFrame.delta);
        turnFan(sceneFrame);
        shimmer(sceneFrame);
        thickenFog(sceneFrame);
        pose = moveCamera(sceneFrame);

        if (std::exchange(set->reflectionsAreOld, false))
            set->stage.refreshReflections();

        set->stage.render(frame, picture->getTexture());
    }

    void startImport()
    {
        import =
            std::async(std::launch::async, importAlley, std::cref(wantedQuality));
        loading.start([this] { return loadNextPart(); });
    }

    bool loadNextPart()
    {
        if (import.valid())
        {
            if (import.wait_for(std::chrono::seconds {0})
                == std::future_status::ready)
                takeImport();

            return import.valid() || nextSet != nullptr;
        }

        if (nextSet->stage.advance())
            return true;

        set = std::move(nextSet);
        return false;
    }

    void takeImport()
    {
        auto imported = import.get();
        importedQuality = imported.quality;

        if (imported.alley)
            nextSet = EA::makeOwned<AlleySet>(std::move(*imported.alley),
                                              std::move(imported.look));
    }

    // The last alley stays until another quality's is ready.
    void followImport(const SceneFrame& frame)
    {
        auto wanted = frame.controls.getChoice<StageQuality>(quality);
        wantedQuality = wanted;

        loading.releaseTimer();

        if (!loading.isRunning() && wanted != importedQuality)
            startImport();
    }

    Vec3 getSignColour(int sign, const SceneFrame& frame) const
    {
        const auto& own = set->signColours[static_cast<std::size_t>(sign)];
        auto position = static_cast<float>(sign) / static_cast<float>(numSigns - 1);
        auto colour = toVec3(frame.palette.getColour(position));
        auto light = std::max(getLuminance(own), 0.12f);
        auto shared = colour * (light / std::max(getLuminance(colour), 0.12f));
        return lerp(own, shared, frame.controls.getFloat(paletteMix));
    }

    void lightSigns(const SceneFrame& frame)
    {
        constexpr auto tubeStrength = 15.f;
        constexpr auto lightStrength = 2.2f;
        constexpr auto fullRestingGlow = 0.5f;
        constexpr auto mostLight = 2.f;

        const auto& values = frame.controls;
        auto settings = SignSettings {.response = values.getFloat(signResponse),
                                      .restingGlow = values.getFloat(restingGlow)
                                                     * fullRestingGlow,
                                      .flicker = values.getFloat(flicker)};

        for (auto sign = 0; sign < numSigns; ++sign)
        {
            auto at = static_cast<std::size_t>(sign);
            strengths[at] = signs.getStrength(sign, settings);
            tints[at] = getSignColour(sign, frame);
            auto glow = strengths[at] * tubeStrength;
            set->stage.setEmissiveScale(set->tubes[at], glow, tints[at]);
            set->stage.setEmissiveScale(set->halos[at], glow, tints[at]);
        }

        for (auto light = 0; light < numLights; ++light)
        {
            auto at = static_cast<std::size_t>(light);
            auto first = at * 2;
            auto strength = (strengths[first] + strengths[first + 1]) * 0.5f;
            auto mixed = tints[first] * strengths[first]
                         + tints[first + 1] * strengths[first + 1];
            auto total = std::max(strengths[first] + strengths[first + 1], 1.0e-4f);
            set->stage.setLightScale(set->lights[at],
                                     std::min(strength, mostLight) * lightStrength,
                                     mixed * (1.f / total));
        }
    }

    void lightWindows(float delta)
    {
        constexpr auto fullTurn = 2.f * std::numbers::pi_v<float>;
        constexpr auto slowest = 0.11f;

        // Whole numbers of turns for every window in one period.
        constexpr auto period = 10.f * fullTurn / slowest;
        windowTime = std::fmod(windowTime + delta, period);

        for (auto i = 0; i < numWindows; ++i)
        {
            auto number = static_cast<float>(i);
            auto speed = slowest * (1.f + 0.2f * number);
            auto swell = std::sin(windowTime * speed + number * 2.1f);
            set->stage.setEmissiveScale(set->windows[static_cast<std::size_t>(i)],
                                        0.4f + 0.22f * swell);
        }

        set->stage.setEmissiveScale(set->streetLamp, 0.12f);
        set->stage.setLightScale(set->lamp, 0.16f);
    }

    void turnFan(const SceneFrame& frame)
    {
        constexpr auto idleSpeed = 1.2f;
        constexpr auto loudSpeed = 20.f;
        constexpr auto inertiaSeconds = 0.6f;

        auto wanted = idleSpeed + loudSpeed * frame.loudness.all;
        fanSpeed +=
            (wanted - fanSpeed) * (1.f - std::exp(-frame.delta / inertiaSeconds));
        fanAngle = std::fmod(fanAngle + fanSpeed * frame.delta,
                             2.f * std::numbers::pi_v<float>);
        set->stage.setRotation(set->fan, {0.f, 1.f, 0.f}, fanAngle);
        set->stage.setRotation(set->mirroredFan, {0.f, 1.f, 0.f}, fanAngle);
    }

    // The rain keeps the water moving, and with it what the water shows.
    void shimmer(const SceneFrame& frame)
    {
        constexpr auto fullTurn = 2.f * std::numbers::pi_v<float>;
        constexpr auto widest = 0.02f;

        waterTime = std::fmod(waterTime + frame.delta, fullTurn * 10.f);
        auto reach = widest * frame.controls.getFloat(rainAmount);

        for (auto sign = 0; sign < numSigns; ++sign)
        {
            auto phase = static_cast<float>(sign) * 1.9f;
            set->stage.setTranslation(
                set->reflections[static_cast<std::size_t>(sign)],
                {reach * std::sin(waterTime * 5.3f + phase),
                 reach * std::sin(waterTime * 3.7f + phase * 1.3f),
                 0.f});
        }
    }

    // It takes the light of the far signs.
    void thickenFog(const SceneFrame& frame)
    {
        constexpr auto thickest = 0.16f;
        constexpr auto nightAir = Vec3 {0.010f, 0.024f, 0.036f};
        constexpr auto scattered = 0.16f;
        constexpr auto firstFarSign = 6;

        auto light = Vec3 {};

        for (auto sign = firstFarSign; sign < numSigns; ++sign)
        {
            auto at = static_cast<std::size_t>(sign);
            light = light + tints[at] * strengths[at];
        }

        light = light * (1.f / static_cast<float>(numSigns - firstFarSign));

        auto amount = frame.controls.getFloat(fogAmount);
        auto& options = set->stage.getLook().options;
        options.fog.haze.density = thickest * amount * amount + 0.02f * amount;
        options.fog.haze.colour = nightAir + light * scattered;
    }

    CameraPose moveCamera(const SceneFrame& frame)
    {
        constexpr auto dollyPeriod = 80.f;

        auto shot = frame.controls.getChoice<Shot>(camera);

        if (shot == Shot::Dolly)
            dollySeconds = std::fmod(dollySeconds + frame.delta, dollyPeriod);

        auto next = getPose(shot, dollySeconds, frame.getAspect());
        point(set->stage, next);

        if (shot != shownShot)
            set->stage.forgetHistory();

        shownShot = shot;
        return next;
    }

    void setView(AlleyView& view, const SceneFrame& frame) const
    {
        constexpr auto signsPerPart = 4;

        auto height = 1.f / std::tan(pose.fieldOfView * 0.5f);
        view.eye = pack(pose.eye);
        view.right = pack(pose.getRight());
        view.up = pack(pose.getUp());
        view.forward = pack(pose.getForward());
        view.lens = Vec4 {height / frame.getAspect(),
                          height,
                          2.f / static_cast<float>(frame.width),
                          2.f / static_cast<float>(frame.height)};

        auto getLight = [&](int part)
        {
            constexpr auto moonlight = Vec3 {0.03f, 0.045f, 0.06f};
            auto light = Vec3 {};

            for (auto i = 0; i < signsPerPart; ++i)
            {
                auto at = static_cast<std::size_t>(part * signsPerPart + i);
                light = light + tints[at] * strengths[at];
            }

            return pack(light * (1.f / signsPerPart) + moonlight);
        };

        view.light0 = getLight(0);
        view.light1 = getLight(1);
        view.light2 = getLight(2);
        view.light3 = getLight(3);
    }

    void drawRain(eacp::GPU::RenderPass& pass, const SceneFrame& sceneFrame)
    {
        constexpr auto mostDrops = 2600.f;
        constexpr auto mostRings = 420.f;
        constexpr auto fallsPerSecond = 1.3f;
        constexpr auto ringsPerSecond = 1.9f;

        // Beyond these, a float's steps show in the motion.
        constexpr auto longestFall = 1000.f;
        constexpr auto longestAge = 512.f;

        fallen = std::fmod(fallen + sceneFrame.delta * fallsPerSecond, longestFall);
        ringAge = std::fmod(ringAge + sceneFrame.delta * ringsPerSecond, longestAge);

        auto amount = sceneFrame.controls.getFloat(rainAmount);

        if (amount <= 0.f)
            return;

        setView(fallingRain.view, sceneFrame);
        fallingRain.fall = fallen;
        fallingRain.strength = 0.55f;
        setView(rainRings.view, sceneFrame);
        rainRings.age = ringAge;
        rainRings.strength = 0.6f;

        pass.drawInstanced(rainRings,
                           static_cast<int>(std::ceil(mostRings * amount)));
        pass.drawInstanced(fallingRain,
                           static_cast<int>(std::ceil(mostDrops * amount)));
    }

    MakeASound::OwningPointer<AlleySet> set;
    MakeASound::OwningPointer<AlleySet> nextSet;
    StageLoading loading;
    NeonSigns signs;
    FallingRain fallingRain;
    RainRings rainRings;

    std::array<float, numSigns> strengths {};
    std::array<Vec3, numSigns> tints {};

    float windowTime = 0.f;
    float waterTime = 0.f;
    float fanSpeed = 0.f;
    float fanAngle = 0.f;
    float dollySeconds = 0.f;
    float fallen = 0.f;
    float ringAge = 0.f;
    Shot shownShot = Shot::Hero;
    CameraPose pose;
    std::optional<AlleyPicture> picture;
    const Palette* shownPalette = nullptr;

    std::atomic<StageQuality> wantedQuality {StageQuality::Low};
    StageQuality importedQuality = StageQuality::Low;

    // Last, so that it has ended before anything else goes.
    std::future<Import> import;
};
} // namespace

const SceneInfo& getNeonAlleyScene()
{
    static constexpr auto info =
        SceneInfo {.id = "neon-alley",
                   .name = "Neon Alley",
                   .category = "Photoreal",
                   .controls = controls,
                   .create = makeScene<NeonAlleyScene>,
                   .target = {.multisampled = false, .mostPixels = 2.6e6f}};
    return info;
}

} // namespace ShaderVST

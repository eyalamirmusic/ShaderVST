#include "KineticHall.h"

#include <ShaderVST/Models/StageAssets.h>
#include <ShaderVST/Models/StageLoading.h>
#include <ShaderVST/Render/Scene.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <future>
#include <optional>
#include <utility>

namespace ShaderVST
{
namespace
{
using namespace Kinetic;
using EACPModels::Vec3;

constexpr std::string_view shots[] = {"Hero", "Low", "Side", "Slow Orbit"};
constexpr std::string_view qualities[] = {"Low", "High"};

constexpr auto camera = Control::choice("camera", "Camera", shots);
constexpr auto travel = Control::percent("travel", "Travel", 0.8f);
constexpr auto waveDelay =
    Control::slider("waveDelay", "Wave Delay", 0.f, 300.f, 90.f)
        .withUnit(" ms")
        .withDecimals(0);
constexpr auto spring = Control::percent("spring", "Spring", 0.35f);
constexpr auto idleMotion = Control::percent("idleMotion", "Idle Motion", 0.5f);
constexpr auto sun = Control::percent("sun", "Sun", 1.f, 2.f);
constexpr auto floorWash = Control::percent("floorWash", "Floor Wash", 1.f, 2.5f);
constexpr auto metalTint = Control::percent("metalTint", "Metal Tint", 0.25f);
constexpr auto quality = Control::choice("quality", "Quality", qualities);

constexpr Control controls[] = {camera,
                                travel,
                                waveDelay,
                                spring,
                                idleMotion,
                                sun,
                                floorWash,
                                metalTint,
                                quality};

struct Import
{
    EACPModels::ImportResult result;
    StageLook look;
};

Import importHall()
{
    auto import =
        Import {importStageModel("Kinetic.glb"), makeKineticLook(StageQuality::Low)};

    if (import.result.model)
        KineticHall::adapt(*import.result.model);

    return import;
}

Vec3 toVec3(const Colour& colour)
{
    return {colour.red, colour.green, colour.blue};
}

float getLuminance(const Vec3& colour)
{
    return dot(colour, {0.2126f, 0.7152f, 0.0722f});
}

// As bright as the hall's own lamps, but dark blues are not turned up until they
// drown everything.
Vec3 getWashColour(const Palette& palette, float position)
{
    auto colour = toVec3(palette.getColour(position));
    return colour * (0.8f / std::max(getLuminance(colour), 0.3f));
}

Colour getMetal(const Palette& palette, float position, float tint)
{
    auto colour = toVec3(palette.getColour(position));
    auto strongest = std::max({colour.x, colour.y, colour.z, 0.01f});
    auto metal = lerp(Vec3 {1.f, 1.f, 1.f}, colour * (1.15f / strongest), tint);
    return {metal.x, metal.y, metal.z};
}

float follow(float value, float target, float seconds, float delta)
{
    return value + (target - value) * (1.f - std::exp(-delta / seconds));
}

// Loud music fills every band, so the relief comes from how the bands differ.
ColumnLevels getRelief(const SceneFrame& frame)
{
    auto levels = ColumnLevels {};
    auto sum = 0.f;

    for (auto i = 0; i < numColumns; ++i)
    {
        auto position = static_cast<float>(i) / (numColumns - 1.f);
        auto level = std::clamp(frame.getBandLevel(position), 0.f, 1.f);
        levels[static_cast<std::size_t>(i)] = level;
        sum += level;
    }

    auto mean = sum / static_cast<float>(numColumns);

    for (auto& level: levels)
        level = std::clamp(0.62f * mean * mean + (level - mean) * 1.9f, 0.f, 1.1f);

    return levels;
}

class KineticScene final : public Scene
{
public:
    void prepare(eacp::GPU::Device& deviceToUse,
                 const Analyzer&,
                 const SceneTarget&) override
    {
        device = &deviceToUse;
        import = std::async(std::launch::async, importHall);
        loading.start([this] { return loadNextPart(); });
    }

    bool isReady() const override { return !loading.isRunning(); }

    void render(eacp::GPU::Frame& frame,
                const eacp::GPU::Texture& target,
                const SceneFrame& sceneFrame) override
    {
        loading.releaseTimer();

        if (!isReady() || !hall || !hall->isValid())
        {
            auto dark = frame.beginPass(target, {.label = "Kinetic loading"});
            return;
        }

        const auto& values = sceneFrame.controls;
        hall->setQuality(values.getChoice<StageQuality>(quality));
        move(sceneFrame);
        light(sceneFrame);
        hall->camera.follow(values.getChoice<Shot>(camera),
                            sceneFrame.getAspect(),
                            sceneFrame.delta);
        hall->render(frame, target, motion.getHeights(), getOverlay(sceneFrame));
    }

private:
    bool loadNextPart()
    {
        if (!import.valid())
            return hall && hall->advance();

        if (import.wait_for(std::chrono::seconds {0}) == std::future_status::ready)
            takeImport();

        return import.valid() || hall;
    }

    void takeImport()
    {
        auto [result, look] = import.get();

        if (result.model)
            hall.emplace(std::move(*result.model), std::move(look), *device);
    }

    void move(const SceneFrame& frame)
    {
        constexpr auto longestTravel = 2.f;

        const auto& values = frame.controls;

        if (auto kick = kicks.find(frame.loudness.low, frame.delta); kick > 0.f)
            motion.startRipple(kick);

        motion.advance(getRelief(frame),
                       {.travel = values.getFloat(travel) * longestTravel,
                        .rowDelay = values.getFloat(waveDelay) / 1000.f,
                        .springiness = values.getFloat(spring),
                        .idle = values.getFloat(idleMotion)},
                       frame.delta);
    }

    void light(const SceneFrame& frame)
    {
        const auto& values = frame.controls;
        const auto& loudness = frame.loudness;
        bass = follow(
            bass, loudness.low, loudness.low > bass ? 0.06f : 0.45f, frame.delta);
        daylight = follow(daylight, loudness.all, 3.f, frame.delta);

        auto chosen =
            HallLight {.sun = values.getFloat(sun),
                       .wash = values.getFloat(floorWash),
                       .washColours = {getWashColour(frame.palette, 0.1f),
                                       getWashColour(frame.palette, 0.5f),
                                       getWashColour(frame.palette, 0.9f)}};
        refreshReflections(chosen, frame.delta);

        chosen.wash *= 0.35f + 1.1f * bass;
        chosen.skylight = 0.4f + 0.45f * daylight;
        hall->setLight(chosen);
    }

    // Once a knob or the palette has come to rest: it costs a few frames' time.
    void refreshReflections(const HallLight& chosen, float delta)
    {
        constexpr auto settlingSeconds = 0.3f;

        if (chosen != shownLight)
        {
            shownLight = chosen;
            unsettledSeconds = settlingSeconds;
        }

        if (unsettledSeconds <= 0.f)
            return;

        unsettledSeconds -= delta;
        if (unsettledSeconds <= 0.f)
            hall->refreshReflections();
    }

    OverlaySettings getOverlay(const SceneFrame& frame) const
    {
        auto settings = OverlaySettings {};
        auto tint = frame.controls.getFloat(metalTint);

        for (auto i = 0; i < numColumns; ++i)
            settings.metal[static_cast<std::size_t>(i)] = getMetal(
                frame.palette, static_cast<float>(i) / (numColumns - 1.f), tint);

        settings.wireLight = 0.75f + 0.6f * daylight;
        settings.sunLight = frame.controls.getFloat(sun);
        settings.height = frame.height;
        return settings;
    }

    eacp::GPU::Device* device = nullptr;
    std::future<Import> import;
    std::optional<KineticHall> hall;
    StageLoading loading;

    GridMotion motion;
    KickFinder kicks;

    HallLight shownLight;
    float unsettledSeconds = 0.f;
    float bass = 0.f;
    float daylight = 0.f;
};
} // namespace

const SceneInfo& getKineticScene()
{
    static constexpr auto info =
        SceneInfo {.id = "kinetic",
                   .name = "Kinetic",
                   .category = "Photoreal",
                   .controls = controls,
                   .create = makeScene<KineticScene>,
                   .target = {.multisampled = false, .mostPixels = 2.6e6f}};
    return info;
}

} // namespace ShaderVST

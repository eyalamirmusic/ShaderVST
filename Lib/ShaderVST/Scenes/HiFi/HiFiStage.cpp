#include "HiFiStage.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <string>
#include <utility>

namespace ShaderVST::HiFi
{
using EACPModels::Vec3;

namespace
{
constexpr auto fullTurn = 2.f * std::numbers::pi_v<float>;

constexpr auto wooferTravel = 0.006f;
constexpr auto tweeterTravel = 0.0015f;
constexpr auto needleSweep = -84.f * fullTurn / 360.f;
constexpr auto alongZ = Vec3 {0.f, 0.f, 1.f};

constexpr auto tourStopSeconds = 13.f;
constexpr auto tourGlideSeconds = 7.f;
constexpr auto cutGlideSeconds = 1.6f;

float advancePhase(float phase, float turnsPerSecond, float delta)
{
    return std::fmod(phase + turnsPerSecond * delta * fullTurn, fullTurn);
}

float easeInOut(float progress)
{
    return progress * progress * progress
           * (progress * (progress * 6.f - 15.f) + 10.f);
}
} // namespace

void adjustForScreen(EACPModels::Model& model)
{
    // A pixel or two wide in the close shot, instead of a dotted hairline.
    constexpr auto needleWidth = 2.2f;

    // The room's light washes a white card out before its own lamp turns it amber.
    constexpr auto agedPaper = Vec3 {0.7f, 0.42f, 0.17f};

    for (auto& node: model.nodes)
        if (node.name.starts_with("Needle_"))
            node.local.scale.x *= needleWidth;

    for (auto& material: model.materials)
        if (material.name.starts_with("MeterGlow_"))
        {
            auto& colour = material.baseColourFactor;
            colour = {colour.x * agedPaper.x,
                      colour.y * agedPaper.y,
                      colour.z * agedPaper.z,
                      colour.w};
        }
}

CameraPath::CameraPath(ModelStage& stage)
    : hero(stage.findCamera("Hero"))
    , valves(stage.findCamera("CloseValves"))
    , meters(stage.findCamera("CloseMeters"))
{
}

StageCamera CameraPath::getTourStop(float delta)
{
    auto stops = std::array {hero, valves, meters};
    auto wholeTour = tourStopSeconds * static_cast<float>(stops.size());
    tourSeconds = std::fmod(tourSeconds + delta, wholeTour);
    auto stop = static_cast<std::size_t>(tourSeconds / tourStopSeconds);
    return stops[std::min(stop, stops.size() - 1)];
}

void CameraPath::glideTo(StageCamera camera, float seconds, float delta)
{
    if (!to.isValid())
        from = to = camera;

    if (progress >= 1.f && camera.index != to.index)
    {
        from = to;
        to = camera;
        progress = 0.f;
        glideSeconds = seconds;
    }

    progress = std::min(progress + delta / glideSeconds, 1.f);
}

StageView
    CameraPath::follow(Shot shot, float drift, float kick, float aspect, float delta)
{
    constexpr auto yawTurnsPerSecond = 0.031f;
    constexpr auto pitchTurnsPerSecond = 0.019f;
    constexpr auto widestYaw = 0.16f;
    constexpr auto widestPitch = 0.045f;
    constexpr auto flinchRadiansPerSecond = 24.f;
    constexpr auto flinchDamping = 0.55f;

    // Below this the amplifier no longer fits from the camera's own distance.
    constexpr auto narrowestAspect = 1.12f;

    if (shot == Shot::Tour)
        glideTo(getTourStop(delta), tourGlideSeconds, delta);
    else
        glideTo(shot == Shot::Hero     ? hero
                : shot == Shot::Valves ? valves
                                       : meters,
                cutGlideSeconds,
                delta);

    yawPhase = advancePhase(yawPhase, yawTurnsPerSecond, delta);
    pitchPhase = advancePhase(pitchPhase, pitchTurnsPerSecond, delta);
    flinch.follow(kick, flinchRadiansPerSecond, flinchDamping, delta);

    return {.from = from,
            .to = to,
            .blend = easeInOut(progress),
            .orbitYaw = std::sin(yawPhase) * widestYaw * drift,
            .orbitPitch =
                std::sin(pitchPhase) * widestPitch * drift + flinch.value * 0.0035f,
            .distance = std::max(1.f, narrowestAspect / aspect)
                        * (1.f - flinch.value * 0.012f)};
}

HiFiStage::HiFiStage(EACPModels::Model model, StageLook look)
    : stage(std::move(model), std::move(look), ModelStage::Start::InSteps)
    , woofers(findPair("Woofer"))
    , tweeters(findPair("Tweeter"))
    , needles(findPair("Needle"))
    , dials {stage.findMaterial("MeterGlow_L"), stage.findMaterial("MeterGlow_R")}
    , powerLamp(stage.findMaterial("PowerLamp"))
    , key(stage.findLight("Key"))
    , fill(stage.findLight("Fill"))
    , rim(stage.findLight("Rim"))
    , valveGlow(stage.findLight("ValveGlow"))
    , environmentIntensity(stage.getLook().options.environmentIntensity)
{
    for (auto i = 0; i < numValves; ++i)
        filaments[static_cast<std::size_t>(i)] =
            stage.findMaterial("Filament_" + std::to_string(i));
}

bool HiFiStage::isValid() const
{
    return stage.isValid();
}

HiFiStage::Pair HiFiStage::findPair(const std::string& name)
{
    return {stage.findNode(name + "_L"), stage.findNode(name + "_R")};
}

void HiFiStage::movePair(const Pair& pair, float left, float right)
{
    stage.setTranslation(pair.left, alongZ * left);
    stage.setTranslation(pair.right, alongZ * right);
}

void HiFiStage::moveWoofers(float left, float right)
{
    movePair(woofers, left * wooferTravel, right * wooferTravel);
}

void HiFiStage::moveTweeters(float amount)
{
    movePair(tweeters, amount * tweeterTravel, amount * tweeterTravel);
}

void HiFiStage::turnNeedles(float left, float right)
{
    stage.setRotation(needles.left, alongZ, left * needleSweep);
    stage.setRotation(needles.right, alongZ, right * needleSweep);
}

void HiFiStage::heatValve(int valve, float strength, const Vec3& tint)
{
    stage.setEmissiveScale(
        filaments[static_cast<std::size_t>(valve)], strength, tint);
}

void HiFiStage::setValveLight(float strength, const Vec3& tint)
{
    stage.setLightScale(valveGlow, strength, tint);
}

void HiFiStage::lightMeters(float strength)
{
    // Our tone curve bleaches amber sooner than the preview's did.
    constexpr auto amber = Vec3 {1.f, 0.46f, 0.1f};
    constexpr auto lampShare = 0.6f;

    for (auto dial: dials)
        stage.setEmissiveScale(dial, strength, amber);

    stage.setEmissiveScale(powerLamp, strength * lampShare);
}

void HiFiStage::lightRoom(const RoomLight& light, float delta)
{
    constexpr auto settledSeconds = 0.25f;
    constexpr auto storedRimColour = Vec3 {0.55f, 0.72f, 1.f};

    if (light != room)
    {
        room = light;
        secondsSinceRoomChanged = 0.f;
        reflectionsAreOld = true;

        stage.setLightScale(key, room.amount);
        stage.setLightScale(fill, room.amount);
        stage.setLightScale(rim,
                            0.35f + 0.65f * room.amount,
                            {room.rimColour.x / storedRimColour.x,
                             room.rimColour.y / storedRimColour.y,
                             room.rimColour.z / storedRimColour.z});
        stage.getLook().options.environmentIntensity =
            environmentIntensity * (0.12f + 0.88f * room.amount);
    }

    secondsSinceRoomChanged += delta;

    if (reflectionsAreOld && secondsSinceRoomChanged > settledSeconds)
    {
        stage.refreshReflections();
        reflectionsAreOld = false;
    }
}

void HiFiStage::setQuality(StageQuality newQuality)
{
    if (quality == newQuality)
        return;

    quality = newQuality;

    auto& options = stage.getLook().options;
    auto roomIntensity = options.environmentIntensity;
    options = makeHiFiLook(quality).options;
    options.environmentIntensity = roomIntensity;
    stage.forgetHistory();
}

} // namespace ShaderVST::HiFi

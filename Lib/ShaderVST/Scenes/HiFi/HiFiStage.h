#pragma once

#include "HiFiMotion.h"

#include <ShaderVST/Models/ModelStage.h>

#include <array>

namespace ShaderVST::HiFi
{

// In the order of the camera control's choices.
enum class Shot
{
    Hero,
    Valves,
    Meters,
    Tour
};

struct RoomLight
{
    bool operator==(const RoomLight&) const = default;

    // Times the light of the lamps and of the room around them.
    float amount = 1.f;

    // Of the light from behind.
    EACPModels::Vec3 rimColour;
};

// Before the stage is made, on any thread: what a film camera forgives in HiFi.glb
// and a screen's pixels and tone curve do not.
void adjustForScreen(EACPModels::Model& model);

// Glides between the model's cameras, and drifts and flinches around them.
class CameraPath
{
public:
    explicit CameraPath(ModelStage& stage);

    StageView follow(Shot shot, float drift, float kick, float aspect, float delta);

private:
    StageCamera getTourStop(float delta);
    void glideTo(StageCamera camera, float seconds, float delta);

    StageCamera hero;
    StageCamera valves;
    StageCamera meters;

    StageCamera from;
    StageCamera to;
    float progress = 1.f;
    float glideSeconds = 1.f;
    float tourSeconds = 0.f;
    float yawPhase = 0.f;
    float pitchPhase = 0.f;
    Spring flinch;
};

// The moving parts of HiFi.glb, by what they do.
class HiFiStage
{
public:
    // Draws once ModelStage::advance() has done its steps.
    explicit HiFiStage(EACPModels::Model model, StageLook look);

    bool isValid() const;

    // From -1 to 1, the largest safe travel.
    void moveWoofers(float left, float right);
    void moveTweeters(float amount);

    // From 0 to 1.
    void turnNeedles(float left, float right);

    // Times the stored strengths.
    void heatValve(int valve, float strength, const EACPModels::Vec3& tint);
    void setValveLight(float strength, const EACPModels::Vec3& tint);
    void lightMeters(float strength);

    void lightRoom(const RoomLight& light, float delta);
    void setQuality(StageQuality quality);

    ModelStage stage;

private:
    struct Pair
    {
        StageNode left;
        StageNode right;
    };

    Pair findPair(const std::string& name);
    void movePair(const Pair& pair, float left, float right);

    Pair woofers;
    Pair tweeters;
    Pair needles;
    std::array<StageMaterial, numValves> filaments;
    std::array<StageMaterial, 2> dials;
    StageMaterial powerLamp;
    StageLight key;
    StageLight fill;
    StageLight rim;
    StageLight valveGlow;

    RoomLight room;
    float secondsSinceRoomChanged = 0.f;
    bool reflectionsAreOld = false;
    StageQuality quality = StageQuality::Low;
    float environmentIntensity = 1.f;
};

} // namespace ShaderVST::HiFi

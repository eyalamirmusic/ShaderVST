#pragma once

#include <ShaderVST/Models/ModelStage.h>

namespace ShaderVST::Kinetic
{

// In the order of the camera control's choices.
enum class Shot
{
    Hero,
    Low,
    Side,
    Orbit
};

struct CameraPose
{
    EACPModels::Vec3 getForward() const;
    EACPModels::Mat4 getView() const;
    EACPModels::Mat4 getViewProjection(float aspect) const;

    EACPModels::Vec3 eye;
    EACPModels::Vec3 target;

    // Half the picture's height at a distance of 1.
    float halfHeight = 0.45f;
};

// Glides between the hall's cameras, and circles the grid. It looks through cameras
// of its own, so the overlay can know exactly what the stage draws.
class HallCamera
{
public:
    // Before the model becomes a stage. Any thread.
    static void addTo(EACPModels::Model& model);

    HallCamera(const EACPModels::Model& model);
    void attachTo(ModelStage& stage);

    void follow(Shot shot, float aspect, float delta);
    void lookThrough(ModelStage& stage) const;
    const CameraPose& getPose() const;

private:
    CameraPose getShot(Shot shot) const;

    CameraPose hero;
    CameraPose low;
    CameraPose side;
    StageCamera narrow;
    StageCamera wide;
    StageNode narrowNode;
    StageNode wideNode;

    std::optional<Shot> current;
    CameraPose glideStart;
    CameraPose unfitted;
    CameraPose pose;
    float glide = 1.f;
    float orbitPhase = 0.f;
    float swayPhase = 0.f;
};

} // namespace ShaderVST::Kinetic

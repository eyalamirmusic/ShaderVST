#pragma once

#include "AlleyModel.h"

namespace ShaderVST::NeonAlley
{

enum class Shot
{
    Hero,
    Low,
    End,
    Dolly
};

// Angles in radians: yaw turns left from -Z, pitch up.
struct CameraPose
{
    EACPModels::Vec3 getForward() const noexcept;
    EACPModels::Vec3 getRight() const noexcept;
    EACPModels::Vec3 getUp() const noexcept;

    EACPModels::Vec3 eye;
    float yaw = 0.f;
    float pitch = 0.f;

    // Vertical.
    float fieldOfView = 0.77f;
};

// The seconds are those of the dolly's ride. A narrow window sees more of the height,
// so that the signs on both walls stay in it.
CameraPose getPose(Shot shot, float dollySeconds, float aspect) noexcept;

void point(ModelStage& stage, const CameraPose& pose);

} // namespace ShaderVST::NeonAlley

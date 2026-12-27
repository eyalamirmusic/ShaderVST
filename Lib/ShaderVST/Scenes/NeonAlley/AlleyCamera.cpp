#include "AlleyCamera.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace ShaderVST::NeonAlley
{
using namespace EACPModels;

namespace
{
constexpr auto pi = std::numbers::pi_v<float>;

CameraPose getDollyPose(float seconds)
{
    constexpr auto period = 80.f;
    constexpr auto nearEnd = 3.4f;
    constexpr auto farEnd = -9.5f;

    auto turn = seconds / period * 2.f * pi;
    auto along = 0.5f - 0.5f * std::cos(turn);
    return {.eye = {0.22f * std::sin(turn * 3.f),
                    1.15f + 0.35f * std::cos(turn * 2.f),
                    std::lerp(nearEnd, farEnd, along)},
            .yaw = 0.05f * std::sin(turn * 2.f),
            .pitch = 0.05f + 0.03f * std::sin(turn * 3.f),
            .fieldOfView = 0.8f};
}

CameraPose getWidePose(Shot shot, float dollySeconds)
{
    switch (shot)
    {
        case Shot::Hero:
            return {.eye = {0.12f, 1.6f, 3.2f},
                    .yaw = 0.0079f,
                    .pitch = 0.023f,
                    .fieldOfView = 0.7696f};
        case Shot::Low:
            return {.eye = {-0.25f, 0.26f, 1.9f},
                    .yaw = -0.032f,
                    .pitch = 0.1356f,
                    .fieldOfView = 0.7984f};
        case Shot::End:
            return {.eye = {-0.15f, 1.6f, -22.8f},
                    .yaw = pi + 0.0135f,
                    .pitch = 0.037f,
                    .fieldOfView = 0.651f};
        case Shot::Dolly:
            break;
    }

    return getDollyPose(dollySeconds);
}

float fitFieldOfView(float fieldOfView, float aspect)
{
    constexpr auto narrowestHalfWidth = 0.42f;
    constexpr auto widestHalfWidth = 0.95f;

    auto halfHeight = std::tan(fieldOfView * 0.5f);
    halfHeight = std::clamp(
        halfHeight, narrowestHalfWidth / aspect, widestHalfWidth / aspect);
    return std::clamp(2.f * std::atan(halfHeight), narrowestView, widestView);
}
} // namespace

Vec3 CameraPose::getForward() const noexcept
{
    return {-std::sin(yaw) * std::cos(pitch),
            std::sin(pitch),
            -std::cos(yaw) * std::cos(pitch)};
}

Vec3 CameraPose::getRight() const noexcept
{
    return {std::cos(yaw), 0.f, -std::sin(yaw)};
}

Vec3 CameraPose::getUp() const noexcept
{
    return cross(getRight(), getForward());
}

CameraPose getPose(Shot shot, float dollySeconds, float aspect) noexcept
{
    auto pose = getWidePose(shot, dollySeconds);
    pose.fieldOfView = fitFieldOfView(pose.fieldOfView, aspect);
    return pose;
}

void point(ModelStage& stage, const CameraPose& pose)
{
    // Yaw about Y after pitch about X, as one turn.
    auto halfCos = std::cos(pose.yaw * 0.5f) * std::cos(pose.pitch * 0.5f);
    auto axis = Vec3 {std::cos(pose.yaw * 0.5f) * std::sin(pose.pitch * 0.5f),
                      std::sin(pose.yaw * 0.5f) * std::cos(pose.pitch * 0.5f),
                      -std::sin(pose.yaw * 0.5f) * std::sin(pose.pitch * 0.5f)};
    auto halfSin = length(axis);
    auto angle = 2.f * std::atan2(halfSin, halfCos);

    if (halfSin > 1.0e-6f)
        axis = axis * (1.f / halfSin);
    else
        axis = {0.f, 1.f, 0.f};

    auto narrow = stage.findCamera(narrowCamera);
    auto wide = stage.findCamera(wideCamera);

    for (const auto* name: {narrowCamera, wideCamera})
    {
        auto node = stage.findNode(name);
        stage.setTranslation(node, pose.eye);
        stage.setRotation(node, axis, angle);
    }

    stage.setView({.from = narrow,
                   .to = wide,
                   .blend = (pose.fieldOfView - narrowestView)
                            / (widestView - narrowestView)});
}

} // namespace ShaderVST::NeonAlley

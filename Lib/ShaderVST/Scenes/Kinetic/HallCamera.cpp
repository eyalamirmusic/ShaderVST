#include "HallCamera.h"

#include <EACPModels/Scene/SceneBuilding.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <string>
#include <variant>

namespace ShaderVST::Kinetic
{
using namespace EACPModels;

namespace
{
constexpr auto fullTurn = 2.f * std::numbers::pi_v<float>;
constexpr auto up = Vec3 {0.f, 1.f, 0.f};
constexpr auto gridCentre = Vec3 {0.f, 2.4f, 0.f};

constexpr auto narrowName = "Kinetic narrow";
constexpr auto wideName = "Kinetic wide";
constexpr auto narrowFov = 0.2f;
constexpr auto wideFov = 2.4f;
constexpr auto nearPlane = 0.05f;
constexpr auto farPlane = 60.f;

void addCamera(Model& model, const std::string& name, float fov)
{
    auto camera = Camera {};
    camera.name = name;
    camera.projection = Perspective {.verticalFov = fov,
                                     .aspectRatio = {},
                                     .nearPlane = nearPlane,
                                     .farPlane = farPlane};

    auto node = Node {};
    node.name = name;
    node.cameraIndex = model.cameras.size();
    model.cameras.add(camera);

    auto index = model.nodes.size();
    model.nodes.add(node);

    for (auto& scene: model.scenes)
        scene.roots.add(index);
}

CameraPose readPose(const Model& model, const std::string& name)
{
    auto pose = CameraPose {.eye = {0.f, 4.f, 11.f}, .target = gridCentre};
    auto index = findNode(model, name);

    if (index < 0 || model.nodes[index].cameraIndex < 0)
        return pose;

    const auto& node = model.nodes[index];
    auto forward = node.local.rotation * Vec3 {0.f, 0.f, -1.f};
    pose.eye = node.local.translation;
    pose.target = pose.eye + forward * dot(gridCentre - pose.eye, forward);

    const auto& lens = model.cameras[node.cameraIndex].projection;
    if (const auto* perspective = std::get_if<Perspective>(&lens))
        pose.halfHeight = std::tan(perspective->verticalFov * 0.5f);

    return pose;
}

CameraPose blendPoses(const CameraPose& a, const CameraPose& b, float amount)
{
    return {lerp(a.eye, b.eye, amount),
            lerp(a.target, b.target, amount),
            std::lerp(a.halfHeight, b.halfHeight, amount)};
}

// Taller in a narrow picture, to keep the grid's width in it, and flatter in a wide
// one, whose sides would stretch.
float fitToAspect(float halfHeight, float aspect)
{
    constexpr auto leastHalfWidth = 0.6f;
    constexpr auto mostHalfWidth = 1.12f;
    constexpr auto mostHalfHeight = 1.05f;

    return std::clamp(halfHeight,
                      std::min(leastHalfWidth / aspect, mostHalfHeight),
                      std::max(mostHalfWidth / aspect, leastHalfWidth / aspect));
}

float getFov(const CameraPose& pose)
{
    return 2.f * std::atan(pose.halfHeight);
}
} // namespace

Vec3 CameraPose::getForward() const
{
    return normalize(target - eye);
}

Mat4 CameraPose::getView() const
{
    return Mat4::lookAt(eye, target, up);
}

Mat4 CameraPose::getViewProjection(float aspect) const
{
    return Mat4::perspective(aspect, getFov(*this), nearPlane, farPlane) * getView();
}

void HallCamera::addTo(Model& model)
{
    addCamera(model, narrowName, narrowFov);
    addCamera(model, wideName, wideFov);
}

HallCamera::HallCamera(const Model& model)
    : hero(readPose(model, "Hero"))
    , low(readPose(model, "Low"))
    , side(readPose(model, "Side"))
{
}

void HallCamera::attachTo(ModelStage& stage)
{
    narrow = stage.findCamera(narrowName);
    wide = stage.findCamera(wideName);
    narrowNode = stage.findNode(narrowName);
    wideNode = stage.findNode(wideName);
}

CameraPose HallCamera::getShot(Shot shot) const
{
    if (shot == Shot::Low)
        return low;

    if (shot == Shot::Side)
        return side;

    if (shot == Shot::Hero)
        return hero;

    // An ellipse that clears the walls and the grid.
    return {{std::sin(orbitPhase) * 7.7f,
             4.2f + 0.7f * std::sin(orbitPhase * 2.f + 0.6f),
             1.6f + std::cos(orbitPhase) * 8.1f},
            {0.f, 2.35f, 0.2f},
            0.48f};
}

const CameraPose& HallCamera::getPose() const
{
    return pose;
}

void HallCamera::follow(Shot shot, float aspect, float delta)
{
    constexpr auto glideSeconds = 3.f;
    constexpr auto orbitSeconds = 100.f;

    orbitPhase = std::fmod(orbitPhase + delta * fullTurn / orbitSeconds, fullTurn);
    swayPhase = std::fmod(swayPhase + delta * 0.21f, fullTurn);

    if (!current)
        unfitted = getShot(shot);
    else if (*current != shot)
    {
        glideStart = unfitted;
        glide = 0.f;
    }

    current = shot;
    glide = std::min(glide + delta / glideSeconds, 1.f);

    auto eased = glide * glide * glide * (glide * (glide * 6.f - 15.f) + 10.f);
    unfitted =
        eased < 1.f ? blendPoses(glideStart, getShot(shot), eased) : getShot(shot);

    pose = unfitted;
    pose.eye = pose.eye
               + Vec3 {std::sin(swayPhase) * 0.10f,
                       std::sin(swayPhase * 2.f + 1.f) * 0.04f,
                       0.f};
    pose.halfHeight = fitToAspect(pose.halfHeight, aspect);
}

void HallCamera::lookThrough(ModelStage& stage) const
{
    auto turn = Quat::fromMat4(pose.getView().inverted());
    auto sine = length(turn.xyz());
    auto angle = 2.f * std::atan2(sine, turn.w);
    auto axis = sine > 0.f ? turn.xyz() * (1.f / sine) : up;

    for (auto node: {narrowNode, wideNode})
    {
        stage.setTranslation(node, pose.eye);
        stage.setRotation(node, axis, angle);
    }

    stage.setView({.from = narrow,
                   .to = wide,
                   .blend = (getFov(pose) - narrowFov) / (wideFov - narrowFov)});
}

} // namespace ShaderVST::Kinetic

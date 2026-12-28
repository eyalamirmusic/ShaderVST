#include "StageLook.h"

#include <EACPModels/Lighting/Directions.h>
#include <EACPModelsRender/DeviceQuality.h>

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <numbers>

namespace ShaderVST
{
using namespace EACPModels;

namespace
{
constexpr auto environmentHeight = 256;

// Angles in degrees: longitude from +Z (the viewer) towards +X, latitude up.
struct SoftPanel
{
    float longitude = 0.f;
    float latitude = 0.f;
    float halfWidth = 0.f;
    float halfHeight = 0.f;
    Vec3 radiance;
};

float smoothStep(float low, float high, float value)
{
    auto t = std::clamp((value - low) / (high - low), 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

float softEdge(float halfSize, float distance)
{
    return 1.f - smoothStep(halfSize * 0.7f, halfSize * 1.2f, distance);
}

HdrImage makePanelRoom(const Vec3& ambient, std::initializer_list<SoftPanel> panels)
{
    constexpr auto toDegrees = 180.f / std::numbers::pi_v<float>;
    auto room = HdrImage::filled(environmentHeight * 2, environmentHeight, ambient);

    for (auto y = 0; y < room.height; ++y)
        for (auto x = 0; x < room.width; ++x)
        {
            auto uv = Vec2 {
                (static_cast<float>(x) + 0.5f) / static_cast<float>(room.width),
                (static_cast<float>(y) + 0.5f) / static_cast<float>(room.height)};
            auto direction = equirectDirection(uv);
            auto longitude = std::atan2(direction.x, direction.z) * toDegrees;
            auto latitude =
                std::asin(std::clamp(direction.y, -1.f, 1.f)) * toDegrees;
            auto radiance = ambient * (1.f + 0.5f * direction.y);

            for (const auto& panel: panels)
            {
                auto across = std::remainder(longitude - panel.longitude, 360.f);
                auto cover = softEdge(panel.halfWidth, std::abs(across))
                             * softEdge(panel.halfHeight,
                                        std::abs(latitude - panel.latitude));
                radiance = radiance + panel.radiance * cover;
            }

            room.set(x, y, radiance);
        }

    return room;
}

Bounds makeBounds(const Vec3& low, const Vec3& high)
{
    auto bounds = Bounds {};
    bounds.include(low);
    bounds.include(high);
    return bounds;
}

Render::ShadowSettings makeShadows(StageQuality quality)
{
    auto shadows = Render::ShadowSettings {};
    shadows.enabled = true;
    shadows.spotMapSize = quality == StageQuality::High ? 2048 : 1024;
    shadows.directionalMapSize = 2048;
    shadows.cascadeCount = 2;
    return shadows;
}

Render::RenderOptions makeBaseOptions(StageQuality quality)
{
    auto options = Render::RenderOptions {};
    options.sampleCount = 1;
    options.showSky = true;
    options.multiscatterSpecular = true;
    options.shadows = makeShadows(quality);
    return options;
}

void traceRays(Render::RenderOptions& options, float occlusionRadius, float reach)
{
    options.rayTracingTier =
        Blocks::makeRayTracingTier(Blocks::RayTracingProfile::Full);
    options.rayTracingTier.softLightingScale = 0.5f;
    options.rayTracingTier.overlayScale = 0.5f;
    options.rayTracingTier.fewerPassesOnCoarserGrids = true;
    options.rtAoRadius = occlusionRadius;
    options.rtGlobalIlluminationReach = reach;
    Render::setRayTracedLighting(options, true, true);
}
} // namespace

bool canTraceStageRays()
{
    auto& device = eacp::GPU::Device::shared();
    return device.isValid() && device.supportsRayQueries();
}

StageLook makeHiFiLook(StageQuality quality, bool canTraceRays)
{
    auto look = StageLook {};
    look.environment =
        makePanelRoom({0.012f, 0.011f, 0.012f},
                      {{-45.f, 38.f, 24.f, 16.f, {1.9f, 1.35f, 0.85f}},
                       {50.f, 24.f, 14.f, 22.f, {0.42f, 0.62f, 1.f}},
                       {0.f, 74.f, 60.f, 9.f, {0.55f, 0.48f, 0.42f}},
                       {10.f, 2.f, 55.f, 24.f, {0.13f, 0.1f, 0.075f}}});
    look.options = makeBaseOptions(quality);
    look.options.environmentIntensity = 0.4f;
    // The meters' glass stands 6 mm off their dials, which 1024 cannot tell apart.
    look.options.shadows.spotMapSize = 2048;
    look.options.temporalAntialiasing.enabled = true;
    look.options.temporalAntialiasing.sharpness = 0.25f;
    look.focus = {0.f, 0.1f, 0.1f};
    look.reflectionProbe = Render::ReflectionProbeSettings {
        .position = {0.f, 0.3f, 0.45f},
        .roomBounds = makeBounds({-1.7f, 0.f, -0.36f}, {1.7f, 1.4f, 2.f}),
        .size = 256,
        .nearPlane = 0.02f,
        .farPlane = 20.f,
        .radianceClamp = 4.f};

    if (quality == StageQuality::High && canTraceRays)
    {
        traceRays(look.options, 0.12f, 3.f);
        look.options.reflectionProbe = false;
    }

    return look;
}

StageLook makeKineticLook(StageQuality quality)
{
    auto look = StageLook {};
    look.environment = makePanelRoom({0.55f, 0.68f, 0.85f}, {});
    look.options = makeBaseOptions(quality);
    look.options.sampleCount = 4;
    look.options.lumaWeightedResolve = false;
    look.options.environmentIntensity = 0.12f;
    look.options.exposure = 1.4f;
    look.focus = {0.f, 2.4f, 0.f};
    look.reflectionProbe = Render::ReflectionProbeSettings {
        .position = {0.f, 4.6f, 5.f},
        .roomBounds = makeBounds({-8.5f, 0.f, -7.f}, {8.5f, 8.f, 13.f}),
        .size = quality == StageQuality::High ? 512 : 256,
        .farPlane = 40.f,
        .radianceClamp = 8.f};
    return look;
}

StageLook makeNeonAlleyLook(StageQuality quality, bool canTraceRays)
{
    auto look = StageLook {};
    look.environment = makePanelRoom(
        {0.012f, 0.02f, 0.034f}, {{180.f, 30.f, 60.f, 20.f, {0.01f, 0.03f, 0.05f}}});
    look.options = makeBaseOptions(quality);
    look.options.temporalAntialiasing.enabled = true;
    look.options.temporalAntialiasing.sharpness = 0.2f;
    look.options.specularAntialiasing = SpecularAntialiasing {};
    look.options.fog.enabled = true;
    look.options.fog.haze.colour = {0.012f, 0.03f, 0.042f};
    look.options.fog.haze.start = 1.5f;
    look.options.fog.haze.density = 0.05f;
    // Nearly even, as the mirrored alley lies below the ground.
    look.options.fog.haze.heightFalloff = 0.01f;
    look.focus = {0.f, 2.f, -8.f};
    look.reflectionProbe = Render::ReflectionProbeSettings {
        .position = {0.f, 0.9f, -3.5f},
        .roomBounds = makeBounds({-1.9f, 0.f, -25.f}, {1.9f, 9.f, 7.f}),
        .size = 256,
        .farPlane = 60.f,
        .radianceClamp = 1.5f};

    if (quality == StageQuality::High && canTraceRays)
        traceRays(look.options, 0.5f, 8.f);

    return look;
}

} // namespace ShaderVST

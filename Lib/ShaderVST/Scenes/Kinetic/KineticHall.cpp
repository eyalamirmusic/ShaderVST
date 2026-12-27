#include "KineticHall.h"

#include <EACPModels/Scene/SceneBuilding.h>

#include <algorithm>
#include <string>
#include <utility>

namespace ShaderVST::Kinetic
{
using namespace EACPModels;

namespace
{
constexpr auto storedWash = Vec3 {1.f, 0.78f, 0.55f};

struct WashStrip
{
    const char* material;
    std::array<const char*, 3> nodes;
};

constexpr WashStrip strips[] = {
    {"FloorWash_L", {"FloorWash_L", nullptr, nullptr}},
    {"FloorWash_Back", {"FloorWash_Back", nullptr, nullptr}},
    {"FloorWash_R", {"FloorWash_R", "FloorWash_R2", "FloorWash_Passage"}},
};

std::string twoDigits(int number)
{
    return (number < 10 ? "0" : "") + std::to_string(number);
}

std::string getBallName(int column, int row)
{
    return "Ball_" + twoDigits(column) + "_" + twoDigits(row);
}

int findMaterialNamed(const Model& model, std::string_view name)
{
    for (auto i = 0; i < model.materials.size(); ++i)
        if (model.materials[i].name == name)
            return i;

    return -1;
}

void dropWires(Model& model)
{
    auto wire = findMaterialNamed(model, "Wire");

    if (wire < 0)
        return;

    for (auto& mesh: model.meshes)
    {
        auto kept = Vector<Primitive> {};

        for (auto& primitive: mesh.primitives)
            if (primitive.materialIndex != wire)
                kept.add(std::move(primitive));

        mesh.primitives = std::move(kept);
    }
}

void giveStripsTheirOwnMaterials(Model& model)
{
    auto shared = findMaterialNamed(model, "FloorWash");

    if (shared < 0)
        return;

    for (const auto& strip: strips)
    {
        auto own = model.materials[shared];
        own.name = strip.material;
        auto index = model.materials.size();
        model.materials.add(std::move(own));

        for (const auto* name: strip.nodes)
        {
            auto node = name != nullptr ? findNode(model, name) : -1;

            if (node < 0 || model.nodes[node].meshIndex < 0)
                continue;

            auto& mesh = model.meshes[model.nodes[node].meshIndex];
            for (auto& primitive: mesh.primitives)
                primitive.materialIndex = index;
        }
    }
}

Vec3 getTintOf(const Vec3& colour)
{
    return {
        colour.x / storedWash.x, colour.y / storedWash.y, colour.z / storedWash.z};
}
} // namespace

void KineticHall::adapt(Model& model)
{
    dropWires(model);
    giveStripsTheirOwnMaterials(model);
    HallCamera::addTo(model);
}

KineticHall::KineticHall(Model adapted, StageLook look, eacp::GPU::Device& device)
    : camera(adapted)
    , device(device)
    , stage(std::move(adapted), std::move(look), ModelStage::Start::InSteps)
    , overlay(device)
{
    camera.attachTo(stage);

    for (auto column = 0; column < numColumns; ++column)
        for (auto row = 0; row < numRows; ++row)
            balls[getBallIndex(column, row)] =
                stage.findNode(getBallName(column, row));

    for (auto i = std::size_t {0}; i < washStrips.size(); ++i)
        washStrips[i] = stage.findMaterial(strips[i].material);

    skylight = stage.findMaterial("Skylight");
    sun = stage.findLight("Sun");
    areaSkylight = stage.findLight("Area_Skylight");
    areaWashes = {stage.findLight("Area_Wash_L"),
                  stage.findLight("Area_Wash_Back"),
                  stage.findLight("Area_Wash_R")};
    washSpots = {stage.findLight("Wash_L"), stage.findLight("Wash_R")};

    // For the reflections that loading captures.
    hideBalls();
}

bool KineticHall::advance()
{
    return stage.advance();
}

bool KineticHall::isValid() const
{
    return stage.isValid();
}

void KineticHall::setQuality(StageQuality newQuality)
{
    if (newQuality == quality)
        return;

    quality = newQuality;
    stage.setLook(makeKineticLook(quality));
    reflectionsAreOld = true;
}

void KineticHall::setLight(const HallLight& newLight)
{
    light = newLight;
}

void KineticHall::refreshReflections()
{
    reflectionsAreOld = true;
}

void KineticHall::moveBalls(const BallHeights& heights)
{
    for (auto i = std::size_t {0}; i < balls.size(); ++i)
        stage.setTranslation(balls[i], {0.f, heights[i], 0.f});
}

// Spheres that stood still in a reflection would give it away.
void KineticHall::hideBalls()
{
    constexpr auto outOfSight = 40.f;
    auto hidden = BallHeights {};
    hidden.fill(outOfSight);
    moveBalls(hidden);
}

void KineticHall::applyLight(const HallLight& newLight)
{
    stage.setLightScale(sun, newLight.sun);
    stage.setEmissiveScale(skylight, newLight.skylight);
    stage.setLightScale(areaSkylight, newLight.skylight);

    for (auto i = std::size_t {0}; i < washStrips.size(); ++i)
    {
        auto tint = getTintOf(newLight.washColours[i]);
        stage.setEmissiveScale(washStrips[i], newLight.wash, tint);
        stage.setLightScale(areaWashes[i], newLight.wash, tint);
    }

    stage.setLightScale(
        washSpots[0], newLight.wash, getTintOf(newLight.washColours[0]));
    stage.setLightScale(
        washSpots[1], newLight.wash, getTintOf(newLight.washColours[2]));
}

void KineticHall::resizePicture(int width, int height)
{
    if (picture && picture->width() == width && picture->height() == height)
        return;

    auto descriptor = eacp::GPU::TextureDescriptor {};
    descriptor.width = width;
    descriptor.height = height;
    descriptor.format = eacp::GPU::TextureFormat::RGBA16Float;
    descriptor.renderTarget = true;
    picture.emplace(device.makeTexture(descriptor));
}

void KineticHall::render(eacp::GPU::Frame& frame,
                         const eacp::GPU::Texture& target,
                         const BallHeights& heights,
                         OverlaySettings settings)
{
    resizePicture(target.width(), target.height());
    camera.lookThrough(stage);
    applyLight(light);

    if (reflectionsAreOld)
    {
        hideBalls();
        stage.refreshReflections();
        stage.render(frame, *picture);
        reflectionsAreOld = false;
    }

    moveBalls(heights);
    stage.render(frame, *picture);

    settings.reflectsNeighbours = !stage.isTracingRays();
    overlay.draw(frame, *picture, target, heights, camera.getPose(), settings);
}

} // namespace ShaderVST::Kinetic

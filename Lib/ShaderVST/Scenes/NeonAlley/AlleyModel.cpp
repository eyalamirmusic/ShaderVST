#include "AlleyModel.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>

namespace ShaderVST::NeonAlley
{
using namespace EACPModels;

namespace
{
constexpr auto white = Vec3 {1.f, 1.f, 1.f};

// Of the light that comes from the mirrored alley, in the deepest water.
constexpr auto mirrorStrength = 0.86f;

// The ground's roughness where water ends and where it is only damp.
constexpr auto waterRoughness = 0.05f;
constexpr auto dampRoughness = 0.2f;

Material* findMaterial(Model& model, const std::string& name)
{
    for (auto& material: model.materials)
        if (material.name == name)
            return &material;

    return nullptr;
}

Node* findNode(Model& model, const std::string& name)
{
    for (auto& node: model.nodes)
        if (node.name == name)
            return &node;

    return nullptr;
}

ImageData* findImage(Model& model, const TextureSlot& slot)
{
    if (slot.textureIndex < 0)
        return nullptr;

    auto image = model.textures[slot.textureIndex].imageIndex;
    return image < 0 ? nullptr : &model.images[image];
}

Vec3 normalizedToBrightest(const Vec3& colour)
{
    auto brightest = std::max({colour.x, colour.y, colour.z, 1.0e-4f});
    return colour * (1.f / brightest);
}

float smoothStep(float low, float high, float value)
{
    auto t = std::clamp((value - low) / (high - low), 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

void whitenSigns(Alley& alley)
{
    for (auto i = 0; i < numSigns; ++i)
    {
        if (auto* tube = findMaterial(alley.model, numbered("Neon_", i)))
        {
            alley.signColours[static_cast<std::size_t>(i)] =
                normalizedToBrightest(tube->emissiveFactor);
            tube->emissiveFactor = white;
            tube->emissiveStrength = 1.f;
        }

        if (auto* halo = findMaterial(alley.model, numbered("NeonGlow_", i)))
        {
            halo->emissiveFactor = white * haloShare;
            halo->emissiveStrength = 1.f;
        }
    }
}

void whitenLights(Alley& alley)
{
    for (auto i = 0; i < numLights; ++i)
    {
        auto* node = findNode(alley.model, "NeonLight_" + std::to_string(i));

        if (node == nullptr || node->lightIndex < 0)
            continue;

        alley.model.lights[node->lightIndex].colour = white;
    }
}

void addRoot(Model& model, Node node)
{
    auto index = model.nodes.size();
    model.nodes.add(std::move(node));

    for (auto& scene: model.scenes)
        scene.roots.add(index);
}

void addCamera(Model& model, const char* name, float verticalFov)
{
    auto camera = Camera {};
    camera.name = name;
    camera.projection = Perspective {.verticalFov = verticalFov,
                                     .aspectRatio = {},
                                     .nearPlane = 0.05f,
                                     .farPlane = 100.f};

    auto node = Node {};
    node.name = name;
    node.cameraIndex = model.cameras.size();
    model.cameras.add(camera);
    addRoot(model, std::move(node));
}

void clearWater(Model& model, Material& ground)
{
    auto* colours = findImage(model, ground.baseColourTexture);
    const auto* surface = findImage(model, ground.metallicRoughnessTexture);

    if (colours == nullptr || surface == nullptr || colours->rgba.empty()
        || surface->rgba.empty())
        return;

    for (auto y = 0; y < colours->height; ++y)
        for (auto x = 0; x < colours->width; ++x)
        {
            auto surfaceX = x * surface->width / colours->width;
            auto surfaceY = y * surface->height / colours->height;
            auto green =
                surface->rgba[(surfaceY * surface->width + surfaceX) * 4 + 1];
            auto roughness = static_cast<float>(green) / 255.f;
            auto water = 1.f - smoothStep(waterRoughness, dampRoughness, roughness);
            colours->rgba[(y * colours->width + x) * 4 + 3] =
                static_cast<std::uint8_t>(
                    std::lround(255.f * (1.f - mirrorStrength * water)));
        }

    ground.alphaMode = AlphaMode::Blend;
}

TRS turnedOver(TRS local)
{
    local.translation.y = -local.translation.y;
    local.rotation.x = -local.rotation.x;
    local.rotation.z = -local.rotation.z;
    local.scale.y = -local.scale.y;
    return local;
}

// The alley's nodes are all roots. What lies flat in the ground stays out.
void addMirroredAlley(Model& model)
{
    auto numNodes = model.nodes.size();

    for (auto i = 0; i < numNodes; ++i)
    {
        const auto& original = model.nodes[i];

        if (original.meshIndex < 0 || original.name == "Ground"
            || original.name == "DrainCovers")
            continue;

        auto node = Node {};
        node.name = original.name + mirrored;
        node.meshIndex = original.meshIndex;
        node.local = turnedOver(original.local);
        addRoot(model, std::move(node));
    }
}
} // namespace

std::string numbered(const std::string& name, int index)
{
    return name + (index < 10 ? "0" : "") + std::to_string(index);
}

Alley makeAlley(Model model, Puddles puddles)
{
    auto alley = Alley {.model = std::move(model), .signColours = {}};
    alley.signColours.fill(white);
    whitenSigns(alley);
    whitenLights(alley);

    if (auto* ground = findMaterial(alley.model, "Ground");
        ground != nullptr && puddles == Puddles::Mirrored)
    {
        clearWater(alley.model, *ground);
        addMirroredAlley(alley.model);
    }

    addCamera(alley.model, narrowCamera, narrowestView);
    addCamera(alley.model, wideCamera, widestView);
    return alley;
}

} // namespace ShaderVST::NeonAlley

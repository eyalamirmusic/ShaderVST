#include "StageVariants.h"

#include "RepeatedNodes.h"
#include "StageAssets.h"

#include <EACPModelsRender/MaterialMaps.h>
#include <EACPModelsRender/Shaders/PrecompiledVariants.h>

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace ShaderVST
{
using namespace EACPModels;
using Render::PbrFeatures;

namespace
{
void addOnce(Vector<PbrFeatures>& variants, const PbrFeatures& features)
{
    if (!variants.contains(features))
        variants.add(features);
}

bool hasTexture(const Model& model, const TextureSlot& slot)
{
    return slot.textureIndex >= 0 && slot.textureIndex < model.textures.size();
}

bool hasColour(const Vec3& colour)
{
    return std::max({colour.x, colour.y, colour.z}) > 0.f;
}

bool hasHeightMap(const Model& model, const Material& material)
{
    auto height = Render::indexOf(Render::MaterialMap::height);
    return material.height && material.height->scale > 0.f
           && Render::materialMapLayout(model, material).layers[height] >= 0;
}

Material getMaterial(const Model& model, const Primitive& primitive)
{
    auto index = primitive.materialIndex;
    auto isValid = index >= 0 && index < model.materials.size();
    return isValid ? model.materials[index] : Material {};
}

Vector<PbrFeatures> findDrawnFeatures(const Model& model)
{
    auto repeatedNodes = Vector<int> {};

    for (const auto& nodes: findRepeatedNodes(model))
        for (auto node: nodes)
            repeatedNodes.add(node);

    auto drawn = Vector<PbrFeatures> {};

    for (auto i = 0; i < model.nodes.size(); ++i)
    {
        const auto& node = model.nodes[i];

        if (node.meshIndex < 0)
            continue;

        auto isInstanced = !node.instances.empty() || repeatedNodes.contains(i);

        for (const auto& primitive: model.meshes[node.meshIndex].primitives)
        {
            auto features =
                getMaterialFeatures(model, getMaterial(model, primitive));
            features.instances = isInstanced;
            addOnce(drawn, features);
        }
    }

    return drawn;
}

// A look with a probe or ray tracing also draws without: the probe's own pictures,
// and the frames until either is ready.
Vector<PbrFeatures> findLightings(const StageLook& look)
{
    auto shadowed = PbrFeatures {.specularEnvironment = true};
    shadowed.shadows = look.options.shadows.enabled;
    shadowed.multiscatter = look.options.multiscatterSpecular;

    auto lightings = Vector<PbrFeatures> {shadowed};

    if (look.reflectionProbe && look.options.reflectionProbe)
        lightings.add(Render::withLocalLighting(shadowed));

    if (look.options.anyRayTracing())
        for (auto i = 0, untraced = lightings.size(); i < untraced; ++i)
            lightings.add(Render::withTracedLighting(lightings[i]));

    return lightings;
}

PbrFeatures lit(PbrFeatures features, const PbrFeatures& lighting)
{
    features.specularEnvironment = lighting.specularEnvironment;

    if (features.unlit)
        return features;

    features.shadows = lighting.shadows;
    features.multiscatter = lighting.multiscatter;
    features.localLighting = lighting.localLighting;
    features.tracedLighting = lighting.tracedLighting;
    return features;
}
} // namespace

Model requireStageModel(const std::string& fileName)
{
    auto result = importStageModel(fileName);

    if (!result.model)
        throw std::runtime_error {fileName + ": " + result.error};

    return std::move(*result.model);
}

PbrFeatures getMaterialFeatures(const Model& model, const Material& material)
{
    auto features = PbrFeatures {};
    features.baseColourTexture = hasTexture(model, material.baseColourTexture);
    features.metallicRoughnessTexture =
        hasTexture(model, material.metallicRoughnessTexture);
    features.normalTexture = hasTexture(model, material.normalTexture);
    features.occlusionTexture = hasTexture(model, material.occlusionTexture);
    features.emissiveTexture = hasTexture(model, material.emissiveTexture);
    features.unlit = material.unlit;

    if (features.unlit)
        return features;

    features.specularExtension = material.specular.has_value();
    features.clearcoat = material.clearcoat && material.clearcoat->factor > 0.f;
    features.transmission =
        material.transmission && material.transmission->factor > 0.f;
    features.volume = features.transmission && material.volume
                      && material.volume->thicknessFactor > 0.f;
    features.sheen = material.sheen && hasColour(material.sheen->colourFactor);
    features.anisotropy = material.anisotropy && material.anisotropy->strength > 0.f;
    features.iridescence =
        material.iridescence && material.iridescence->factor > 0.f;
    features.dispersion = features.volume && material.dispersion > 0.f;
    features.diffuseTransmission =
        material.diffuseTransmission && material.diffuseTransmission->factor > 0.f;
    features.flakes = material.flakes.has_value();
    features.parallax = hasHeightMap(model, material);
    return features;
}

Vector<eacp::GPU::OverrideValues> findStageVariants(const Model& model,
                                                    const StageLook& look)
{
    auto alreadyPrecompiled = Render::precompiledPbrVariants();
    auto lightings = findLightings(look);
    auto variants = Vector<PbrFeatures> {};

    for (const auto& drawn: findDrawnFeatures(model))
        for (const auto& lighting: lightings)
            if (auto features = lit(drawn, lighting);
                !alreadyPrecompiled.contains(features))
                addOnce(variants, features);

    return Render::overridesOf(variants);
}

} // namespace ShaderVST

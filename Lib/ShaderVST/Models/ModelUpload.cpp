#include "ModelUpload.h"

#include <EACPModels/Threads/Concurrently.h>
#include <EACPModelsRender/MaterialMaps.h>
#include <EACPModelsRender/Tracing/TracedScene.h>

#include <eacp/Core/Utils/Time.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <memory>
#include <utility>

namespace ShaderVST
{
using namespace EACPModels;
namespace GPU = eacp::GPU;

namespace
{
constexpr auto millisecondsPerStep = 8.0;

// As GpuModel::upload() tells them apart.
Vector<std::uint8_t> findColourTextures(const Model& model)
{
    auto colours = Vector<std::uint8_t> {};
    colours.resize(model.textures.size(), 0);

    for (const auto& material: model.materials)
        for (const auto* slot: {&material.baseColourTexture,
                                &material.metallicRoughnessTexture,
                                &material.normalTexture,
                                &material.occlusionTexture,
                                &material.emissiveTexture})
            if (slot->srgb && slot->textureIndex >= 0
                && slot->textureIndex < colours.size())
                colours[slot->textureIndex] = 1;

    return colours;
}

Vector<Blocks::PreparedImageTexture> prepareTextures(const GPU::Device& device,
                                                     const Model& model)
{
    auto colours = findColourTextures(model);
    auto textures = Vector<Blocks::PreparedImageTexture> {};
    textures.resize(model.textures.size());

    forEachConcurrently(model.textures.size(),
                        [&](int index)
                        {
                            auto image = model.textures[index].imageIndex;

                            if (image >= 0 && image < model.images.size())
                                textures[index] =
                                    Blocks::prepareImageTexture(device,
                                                                model.images[image],
                                                                colours[index] != 0);
                        });

    return textures;
}
} // namespace

ModelUpload::ModelUpload(Model& modelToUse)
    : model(modelToUse)
{
}

bool ModelUpload::advance()
{
    if (!std::exchange(started, true))
    {
        if (needsWholeUpload())
        {
            gpuModel = Render::GpuModel::upload(model);
            return false;
        }

        uploadOutline();
        startPreparing();
        return true;
    }

    if (isPreparing())
        return true;

    if (preparing.valid())
    {
        prepared = preparing.get();
        gpuModel.traceGeometry = std::move(prepared->traceGeometry);
    }

    auto spent = eacp::Time::Stopwatch {};

    while (prepared && uploadNextPart())
        if (spent.elapsedMilliseconds() > millisecondsPerStep)
            return true;

    return false;
}

Render::GpuModel ModelUpload::take()
{
    return std::move(gpuModel);
}

// Extensions' maps are stacked from several pictures, which only upload() does. The
// models here have none.
bool ModelUpload::needsWholeUpload() const
{
    return !GPU::Device::shared().isValid()
           || std::any_of(
               model.materials.begin(),
               model.materials.end(),
               [&](const Material& material)
               { return !Render::materialMapLayout(model, material).empty(); });
}

// All but the pictures and the meshes' contents.
void ModelUpload::uploadOutline()
{
    auto images = std::exchange(model.images, {});
    auto contents = Vector<Vector<Primitive>> {};

    for (auto& mesh: model.meshes)
        contents.add(std::exchange(mesh.primitives, {}));

    gpuModel = Render::GpuModel::upload(model);

    // It made an empty one for each, and uploadNextPart() adds the real ones.
    gpuModel.textures.clear();

    for (auto i = 0; i < model.meshes.size(); ++i)
        model.meshes[i].primitives = std::move(contents[i]);

    model.images = std::move(images);
}

void ModelUpload::startPreparing()
{
    auto outline = std::make_shared<Render::GpuModel>();
    outline->materials = gpuModel.materials;
    outline->instances = gpuModel.instances;

    auto prepare = [outline,
                    &source = std::as_const(model),
                    &device = std::as_const(GPU::Device::shared())]
    {
        return Prepared {prepareTextures(device, source),
                         Render::makeTraceGeometry(source, *outline)};
    };

    preparing = std::async(std::launch::async, prepare);
}

bool ModelUpload::isPreparing() const
{
    return preparing.valid()
           && preparing.wait_for(std::chrono::seconds {0})
                  != std::future_status::ready;
}

bool ModelUpload::uploadNextPart()
{
    if (gpuModel.textures.size() < prepared->textures.size())
    {
        auto& texture = prepared->textures[gpuModel.textures.size()];
        gpuModel.textures.add(
            Blocks::makeImageTexture(GPU::Device::shared(), texture));
        texture = {};
        return true;
    }

    if (nextMesh < model.meshes.size())
    {
        uploadMesh(nextMesh++);
        return true;
    }

    return false;
}

void ModelUpload::uploadMesh(int index)
{
    auto alone = Model {};
    alone.meshes.add(std::move(model.meshes[index]));

    if (auto uploaded = Render::GpuModel::upload(alone); !uploaded.meshes.empty())
        gpuModel.meshes[index] = std::move(uploaded.meshes[0]);

    model.meshes[index] = std::move(alone.meshes[0]);
}

} // namespace ShaderVST

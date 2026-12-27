#include "StageWarmUp.h"

#include <eacp/Core/Utils/Time.h>

#include <algorithm>
#include <utility>

namespace ShaderVST
{
using namespace EACPModels;
namespace GPU = eacp::GPU;

namespace
{
constexpr auto millisecondsPerStep = 8.0;
constexpr auto targetSize = 64;

GPU::Texture makeTarget()
{
    auto descriptor = GPU::TextureDescriptor {};
    descriptor.width = targetSize;
    descriptor.height = targetSize;
    descriptor.format = GPU::TextureFormat::RGBA16Float;
    descriptor.renderTarget = true;
    return GPU::Device::shared().makeTexture(descriptor);
}

// A frame that no view shows. It ends once the GPU has drawn it.
class HiddenFrame final : public GPU::GPUView
{
public:
    explicit HiddenFrame(const std::function<void(GPU::Frame&)>& workToUse)
        : work(workToUse)
    {
        setSampleCount(1);
        setBounds({0.f, 0.f, 1.f, 1.f});
        renderToImage(1.f);
    }

    void render(GPU::Frame& frame) override
    {
        if (frame.isValid())
            work(frame);

        auto shown = frame.beginPass();
    }

private:
    const std::function<void(GPU::Frame&)>& work;
};

// What the renderer picks a primitive's pipelines by.
struct PipelineLook
{
    bool operator==(const PipelineLook&) const = default;

    Render::PbrFeatures features;
    AlphaMode alphaMode = AlphaMode::Opaque;
    GPU::PrimitiveTopology topology = GPU::PrimitiveTopology::Triangles;
    bool doubleSided = false;
    bool skinned = false;
    bool morphed = false;
    bool mirrored = false;
    bool instanced = false;
};

PipelineLook findLook(const Render::GpuModel& model,
                      const Render::DrawInstance& instance,
                      const Render::GpuPrimitive& primitive)
{
    auto index = primitive.materialIndex;
    auto hasMaterial = index >= 0 && index < model.materials.size();
    auto material = hasMaterial ? model.materials[index] : Render::GpuMaterial {};

    return {.features = Render::pbrFeaturesFor(
                model, material, {}, GPU::PixelFormat::RGBA16Float),
            .alphaMode = material.alphaMode,
            .topology = primitive.topology,
            .doubleSided = material.doubleSided,
            .skinned = primitive.skinned,
            .morphed = primitive.hasMorphTargets(),
            .mirrored = instance.mirrored,
            .instanced = instance.isInstanced()};
}

Render::RenderOptions withoutTracing(Render::RenderOptions options)
{
    options.rtReflections = false;
    options.rtShadows = false;
    options.rtAo = false;
    options.rtGlobalIllumination = false;
    return options;
}
} // namespace

StageWarmUp::StageWarmUp(Render::GpuModel& gpuModelToUse,
                         Render::Renderer& rendererToUse,
                         const Render::RenderOptions& optionsToUse,
                         std::optional<Render::ReflectionProbeSettings> probeToUse,
                         Draw drawToUse)
    : gpuModel(gpuModelToUse)
    , renderer(rendererToUse)
    , options(optionsToUse)
    , probe(std::move(probeToUse))
    , drawStage(std::move(drawToUse))
    , samples(findSamples(gpuModel))
{
    if (!GPU::Device::shared().supportsReadback())
    {
        part = Part::Done;
        return;
    }

    target.emplace(makeTarget());
    instances = std::exchange(gpuModel.instances, {});
    renderer.clearReflectionProbe();
}

bool StageWarmUp::advance()
{
    auto spent = eacp::Time::Stopwatch {};

    while (part != Part::Done)
    {
        drawPart();

        if (spent.elapsedMilliseconds() > millisecondsPerStep)
            break;
    }

    return part != Part::Done;
}

Vector<StageWarmUp::Sample> StageWarmUp::findSamples(const Render::GpuModel& model)
{
    auto seen = Vector<PipelineLook> {};
    auto found = Vector<Sample> {};

    for (auto i = 0; i < model.instances.size(); ++i)
    {
        const auto& instance = model.instances[i];
        const auto& primitives = model.meshes[instance.meshIndex].primitives;

        for (auto j = 0; j < primitives.size(); ++j)
        {
            auto look = findLook(model, instance, primitives[j]);

            if (std::find(seen.begin(), seen.end(), look) != seen.end())
                continue;

            seen.add(look);
            found.add({i, j});
        }
    }

    return found;
}

void StageWarmUp::drawPart()
{
    auto shown = withoutTracing(options);

    switch (part)
    {
        case Part::Environment:
            inFrame([&](GPU::Frame& frame) { renderer.environment().bake(frame); });
            break;

        case Part::Sky:
            shown.shadows.enabled = false;
            shown.temporalAntialiasing.enabled = false;
            draw(shown);
            break;

        case Part::Antialiasing:
            shown.shadows.enabled = false;
            draw(shown);
            break;

        case Part::Shadows:
            draw(shown);
            break;

        case Part::Materials:
        case Part::ReflectiveMaterials:
            if (nextSample < samples.size())
            {
                drawSample(samples[nextSample++]);
                return;
            }

            nextSample = 0;
            break;

        case Part::Probe:
            if (!probe)
            {
                part = Part::WholeModel;
                return;
            }

            // Captured without the model, for the pipelines.
            renderer.setReflectionProbe(*probe);
            draw(shown);
            break;

        case Part::WholeModel:
            // With an id of its own, or the renderer would go on with the shadows and
            // reflections of the parts.
            gpuModel.instances = std::move(instances);
            gpuModel.uploadId = Render::GpuModel::upload({}).uploadId;
            shown.reflectionProbe = false;
            draw(shown);
            break;

        case Part::Everything:
            draw(options);
            break;

        case Part::Done:
            return;
    }

    goToNextPart();
}

void StageWarmUp::goToNextPart()
{
    part = static_cast<Part>(static_cast<int>(part) + 1);
}

void StageWarmUp::drawSample(const Sample& sample)
{
    auto& instance = instances[sample.instance];
    auto& shownPrimitives = gpuModel.meshes[instance.meshIndex].primitives;
    auto primitives = std::exchange(shownPrimitives, {});
    shownPrimitives.add(std::move(primitives[sample.primitive]));
    gpuModel.instances.add(std::move(instance));

    // Culled, what the camera misses would leave its pipelines to the first
    // reflections, which look everywhere.
    auto shown = withoutTracing(options);
    shown.frustumCulling = false;
    draw(shown);

    instance = std::move(gpuModel.instances[0]);
    gpuModel.instances.clear();
    primitives[sample.primitive] = std::move(shownPrimitives[0]);
    shownPrimitives = std::move(primitives);
}

void StageWarmUp::draw(const Render::RenderOptions& shownOptions)
{
    renderer.resetTemporalHistory();
    inFrame([&](GPU::Frame& frame) { drawStage(frame, *target, shownOptions); });
}

void StageWarmUp::inFrame(const std::function<void(GPU::Frame&)>& work)
{
    auto hidden = HiddenFrame {work};
}

} // namespace ShaderVST

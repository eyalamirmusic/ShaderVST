#include "PostProcess.h"

#include "LookControls.h"
#include "PostProcessShaders.h"

#include <algorithm>
#include <cmath>
#include <optional>

namespace ShaderVST
{
namespace
{
using namespace eacp::GPU;

constexpr auto maxBloomLevels = 6;
constexpr auto smallestBloomSide = 8;

constexpr auto bloomKnee = 0.45f;
constexpr auto bloomSpread = 0.85f;
constexpr auto fullBloom = 0.16f;
constexpr auto fullGrain = 0.16f;
constexpr auto grainFramesPerSecond = 24.0;

RenderPipelineDescriptor getBloomPipeline(bool adding)
{
    auto descriptor = RenderPipelineDescriptor {};
    descriptor.colorFormat = PixelFormat::RGBA16Float;
    descriptor.blendMode = adding ? BlendMode::Additive : BlendMode::None;
    return descriptor;
}

float getGrainOffset(double time)
{
    auto frame = std::fmod(std::floor(time * grainFramesPerSecond), 240.0);
    return static_cast<float>(frame) * 7.31f;
}
} // namespace

struct PostProcess::Shaders
{
    explicit Shaders(int outputSampleCountToUse)
        : outputSampleCount(outputSampleCountToUse)
    {
        shrink.setVertices(screenQuad);
        shrink.prepare(getBloomPipeline(false));

        spread.setVertices(screenQuad);
        spread.prepare(getBloomPipeline(true));

        getComposite(false);
    }

    // The transparent one is made when it is first needed.
    Detail::CompositeShader& getComposite(bool transparent)
    {
        auto& composite = transparent ? transparentComposite : opaqueComposite;

        if (!composite)
        {
            composite.emplace(transparent);
            composite->setVertices(screenQuad);
            composite->prepare(outputSampleCount);
        }

        return *composite;
    }

    int outputSampleCount;
    Detail::BloomShrinkShader shrink;
    Detail::BloomSpreadShader spread;
    std::optional<Detail::CompositeShader> opaqueComposite;
    std::optional<Detail::CompositeShader> transparentComposite;
};

PostProcess::PostProcess(Device& deviceToUse, int outputSampleCount)
    : device(deviceToUse)
    , shaders(EA::makeOwned<Shaders>(outputSampleCount))
{
}

PostProcess::~PostProcess() = default;

void PostProcess::render(Frame& frame,
                         const Texture& scene,
                         const ControlValues& look,
                         float brightness,
                         double time,
                         Transparency transparency)
{
    resize(scene.width(), scene.height());
    shrink(frame, scene, look.getFloat(Look::threshold));
    spread(frame);

    auto& composite = shaders->getComposite(transparency != Transparency::None);
    composite.scene = scene;
    composite.bloom = levels[0];
    composite.gain = brightness * std::exp2(look.getFloat(Look::exposure));
    composite.bloomAmount = look.getFloat(Look::bloom) * fullBloom;
    composite.vignette = look.getFloat(Look::vignette);
    composite.grain = look.getFloat(Look::grain) * fullGrain;
    composite.grainOffset = getGrainOffset(time);
    composite.coverage = transparency == Transparency::Coverage ? brightness : 0.f;

    auto pass = frame.beginPass();
    pass.draw(composite);
}

void PostProcess::resize(int sceneWidth, int sceneHeight)
{
    if (sceneWidth == width && sceneHeight == height)
        return;

    width = sceneWidth;
    height = sceneHeight;
    levels.clear();

    auto descriptor = TextureDescriptor {};
    descriptor.format = TextureFormat::RGBA16Float;
    descriptor.renderTarget = true;
    descriptor.width = width;
    descriptor.height = height;

    do
    {
        descriptor.width = std::max(descriptor.width / 2, 1);
        descriptor.height = std::max(descriptor.height / 2, 1);
        levels.add(device.makeTexture(descriptor));
    } while (levels.size() < maxBloomLevels
             && std::min(descriptor.width, descriptor.height)
                    >= 2 * smallestBloomSide);
}

void PostProcess::shrink(Frame& frame, const Texture& scene, float threshold)
{
    auto& shader = shaders->shrink;
    auto* source = &scene;
    shader.threshold = threshold;
    shader.knee = std::min(bloomKnee, threshold);
    shader.steadiness = 1.f;

    for (auto& level: levels)
    {
        shader.source = *source;
        shader.texelWidth = 1.f / static_cast<float>(source->width());
        shader.texelHeight = 1.f / static_cast<float>(source->height());

        auto pass = frame.beginPass(level);
        pass.draw(shader);

        shader.threshold = 0.f;
        shader.knee = 0.f;
        shader.steadiness = 0.f;
        source = &level;
    }
}

void PostProcess::spread(Frame& frame)
{
    auto& shader = shaders->spread;
    shader.amount = bloomSpread;

    for (auto index = levels.size() - 1; index > 0; --index)
    {
        auto& source = levels[index];
        shader.source = source;
        shader.texelWidth = 1.f / static_cast<float>(source.width());
        shader.texelHeight = 1.f / static_cast<float>(source.height());

        auto pass = frame.beginPass(levels[index - 1], {.clear = false});
        pass.draw(shader);
    }
}

} // namespace ShaderVST

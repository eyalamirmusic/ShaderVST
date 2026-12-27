#include "PostProcess.h"

#include "LookControls.h"
#include "ShaderHelpers.h"

#include <algorithm>
#include <cmath>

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
constexpr auto brightestInput = 32.f;

constexpr auto linearClamp =
    TextureSampling {TextureFilter::Linear, TextureAddressMode::Clamp};

struct BloomShrinkShader final : ShaderProgram
{
    BloomShrinkShader()
    {
        source.sampling = linearClamp;
        compile();
    }

    void define() override
    {
        auto position = vertexInput(&ScreenVertex::position);
        auto uv = varying(getTextureCoordinates(position));
        setPosition(float4(position, 0.f, 1.f));

        auto at = [&](float x, float y)
        {
            auto offset = float2(texelWidth * x, texelHeight * y);
            return clamp(sample(source, uv + offset).xyz(), 0.f, brightestInput);
        };

        auto boxAt = [&](float x, float y, float reach)
        {
            return (at(x - reach, y - reach) + at(x + reach, y - reach)
                    + at(x - reach, y + reach) + at(x + reach, y + reach))
                   * 0.25f;
        };

        // Bright boxes weigh less on the first level, or a single bright pixel
        // flickers as a large glow.
        auto weigh = [&](const Float3& box, float share)
        {
            auto weight = share / (1.f + getBrightness(box) * steadiness);
            return float4(box * weight, weight);
        };

        auto sum = weigh(boxAt(0.f, 0.f, 1.f), 0.5f)
                   + weigh(boxAt(-1.f, -1.f, 1.f), 0.125f)
                   + weigh(boxAt(1.f, -1.f, 1.f), 0.125f)
                   + weigh(boxAt(-1.f, 1.f, 1.f), 0.125f)
                   + weigh(boxAt(1.f, 1.f, 1.f), 0.125f);
        auto colour = sum.xyz() / sum.w();

        auto brightness = getBrightness(colour);
        auto rising = clamp(brightness - threshold + knee, 0.f, knee * 2.f);
        auto soft = rising * rising / (knee * 4.f + 0.0001f);
        auto kept = max(soft, brightness - threshold) / max(brightness, 0.0001f);

        setFragment(float4(colour * kept, 1.f));
    }

    static Float getBrightness(const Float3& colour)
    {
        return max(max(colour.x(), colour.y()), colour.z());
    }

    Uniform<Texture2D> source;
    Uniform<Float> texelWidth;
    Uniform<Float> texelHeight;
    Uniform<Float> threshold;
    Uniform<Float> knee;
    Uniform<Float> steadiness;

    EACP_SHADER(source, texelWidth, texelHeight, threshold, knee, steadiness)
};

struct BloomSpreadShader final : ShaderProgram
{
    BloomSpreadShader()
    {
        source.sampling = linearClamp;
        compile();
    }

    void define() override
    {
        auto position = vertexInput(&ScreenVertex::position);
        auto uv = varying(getTextureCoordinates(position));
        setPosition(float4(position, 0.f, 1.f));

        auto at = [&](float x, float y)
        {
            auto offset = float2(texelWidth * x, texelHeight * y);
            return sample(source, uv + offset).xyz();
        };

        auto corners = at(-1.f, -1.f) + at(1.f, -1.f) + at(-1.f, 1.f) + at(1.f, 1.f);
        auto sides = at(0.f, -1.f) + at(0.f, 1.f) + at(-1.f, 0.f) + at(1.f, 0.f);
        auto colour = (corners + sides * 2.f + at(0.f, 0.f) * 4.f) * (1.f / 16.f);

        setFragment(float4(colour * amount, 1.f));
    }

    Uniform<Texture2D> source;
    Uniform<Float> texelWidth;
    Uniform<Float> texelHeight;
    Uniform<Float> amount;

    EACP_SHADER(source, texelWidth, texelHeight, amount)
};

struct CompositeShader final : ShaderProgram
{
    CompositeShader()
    {
        scene.sampling = linearClamp;
        bloom.sampling = linearClamp;
        compile();
    }

    void define() override
    {
        auto position = vertexInput(&ScreenVertex::position);
        auto centred = varying(position);
        auto uv = varying(getTextureCoordinates(position));
        setPosition(float4(position, 0.f, 1.f));

        auto light = clamp(sample(scene, uv).xyz(), 0.f, brightestInput)
                     + sample(bloom, uv).xyz() * bloomAmount;

        auto fromCentre = dot(centred, centred);
        auto shade = 1.f - smoothstep(0.5f, 2.2f, fromCentre) * vignette;

        auto mapped = getToneMapped(light * shade * gain);
        auto encoded = pow(mapped, 1.f / 2.2f);

        auto pixel = fragmentCoordinate().xy();
        auto noise = getHash(pixel + grainOffset)
                     + getHash(pixel + grainOffset * 1.7f + 31.7f) - 1.f;
        auto lit = getLuminance(encoded);
        auto grainy = noise * grain * (0.12f + lit * (1.f - lit * 0.75f));
        auto dither = (getHash(pixel) - 0.5f) * (1.5f / 255.f);

        setFragment(float4(clamp(encoded + grainy + dither, 0.f, 1.f), 1.f));
    }

    static Float3 getToneMapped(const Float3& light)
    {
        auto x = light * 0.8f;
        return clamp(
            (x * (x * 2.51f + 0.03f)) / (x * (x * 2.43f + 0.59f) + 0.14f), 0.f, 1.f);
    }

    Uniform<Texture2D> scene;
    Uniform<Texture2D> bloom;
    Uniform<Float> gain;
    Uniform<Float> bloomAmount;
    Uniform<Float> vignette;
    Uniform<Float> grain;
    Uniform<Float> grainOffset;

    EACP_SHADER(scene, bloom, gain, bloomAmount, vignette, grain, grainOffset)
};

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
    explicit Shaders(int outputSampleCount)
    {
        shrink.setVertices(screenQuad);
        shrink.prepare(getBloomPipeline(false));

        spread.setVertices(screenQuad);
        spread.prepare(getBloomPipeline(true));

        composite.setVertices(screenQuad);
        composite.prepare(outputSampleCount);
    }

    BloomShrinkShader shrink;
    BloomSpreadShader spread;
    CompositeShader composite;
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
                         double time)
{
    resize(scene.width(), scene.height());
    shrink(frame, scene, look.getFloat(Look::threshold));
    spread(frame);

    auto& composite = shaders->composite;
    composite.scene = scene;
    composite.bloom = levels[0];
    composite.gain = brightness * std::exp2(look.getFloat(Look::exposure));
    composite.bloomAmount = look.getFloat(Look::bloom) * fullBloom;
    composite.vignette = look.getFloat(Look::vignette);
    composite.grain = look.getFloat(Look::grain) * fullGrain;
    composite.grainOffset = getGrainOffset(time);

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

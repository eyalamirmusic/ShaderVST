#pragma once

#include "ShaderHelpers.h"

namespace ShaderVST::Detail
{
using namespace eacp::GPU;

inline constexpr auto brightestInput = 32.f;
inline constexpr auto faintestGlow = 1.f / 255.f;

inline Float getBrightest(const Float3& colour)
{
    return max(max(colour.x(), colour.y()), colour.z());
}

inline constexpr auto linearClamp =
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
            auto weight = share / (1.f + getBrightest(box) * steadiness);
            return float4(box * weight, weight);
        };

        auto sum = weigh(boxAt(0.f, 0.f, 1.f), 0.5f)
                   + weigh(boxAt(-1.f, -1.f, 1.f), 0.125f)
                   + weigh(boxAt(1.f, -1.f, 1.f), 0.125f)
                   + weigh(boxAt(-1.f, 1.f, 1.f), 0.125f)
                   + weigh(boxAt(1.f, 1.f, 1.f), 0.125f);
        auto colour = sum.xyz() / sum.w();

        auto brightness = getBrightest(colour);
        auto rising = clamp(brightness - threshold + knee, 0.f, knee * 2.f);
        auto soft = rising * rising / (knee * 4.f + 0.0001f);
        auto kept = max(soft, brightness - threshold) / max(brightness, 0.0001f);

        setFragment(float4(colour * kept, 1.f));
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

// Opaque, or transparent with its colour premultiplied by its alpha.
struct CompositeShader final : ShaderProgram
{
    explicit CompositeShader(bool transparentToUse)
        : transparent(transparentToUse)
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

        auto picture = sample(scene, uv);
        auto light = clamp(picture.xyz(), 0.f, brightestInput)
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

        if (!transparent)
        {
            setFragment(float4(clamp(encoded + grainy + dither, 0.f, 1.f), 1.f));
            return;
        }

        // Light hides what is behind it only as far as it is bright, so that its hue
        // stays pure over any background. Glow too faint to see is dropped, or it
        // would veil the empty parts.
        auto covered = clamp(picture.w(), 0.f, 1.f) * coverage;
        auto brightest = getBrightest(encoded);
        auto presence =
            max(smoothstep(faintestGlow, faintestGlow * 5.f, brightest), covered);
        auto textured = encoded + grainy * max(brightest, covered) + dither;
        auto colour = clamp(textured * presence, 0.f, 1.f);

        setFragment(float4(colour, max(getBrightest(colour), covered)));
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

    // How far the scene's own alpha counts. Only read when transparent.
    Uniform<Float> coverage;

    bool transparent;

    EACP_SHADER(
        scene, bloom, gain, bloomAmount, vignette, grain, grainOffset, coverage)
};

} // namespace ShaderVST::Detail

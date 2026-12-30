#pragma once

#include "InkSimulation.h"

#include <ShaderVST/Render/ShaderHelpers.h>

namespace ShaderVST::Ink
{
using namespace eacp::GPU;

struct InkShader final : ShaderProgram
{
    explicit InkShader(bool isClearToUse)
        : isClear(isClearToUse)
    {
        dye.sampling = linearClamp;
        velocity.sampling = linearClamp;
        compile();
    }

    void define() override
    {
        auto position = vertexInput(&ScreenVertex::position);
        auto clip = varying(position);
        setPosition(float4(position, 0.f, 1.f));

        auto still = clip * (0.5f / domainScale) + 0.5f;
        auto flow = sampleLevel(velocity, still, 0.f).xy();
        auto uv = still - flow / extent * sinceStep;

        auto ink = sampleLevel(dye, uv, 0.f).xyz();
        auto thickness = getThickness(ink.x());
        auto slope = getSlope(uv, 0.0016f) * 0.55f + getSlope(uv, 0.006f) * 0.75f;
        auto tilt = slope * relief * -0.028f;
        auto normal = normalize(float3(tilt, 1.f));

        auto light =
            normalize(float3(constant(-0.52f), constant(0.62f), constant(0.60f)));
        auto towardsLight = max(dot(normal, light), 0.f);
        auto halfway = normalize(light + float3(0.f, 0.f, constant(1.f)));
        auto facing = max(dot(normal, halfway), 0.f);
        auto shine = pow(facing, 70.f) * smoothstep(0.08f, 0.5f, thickness) * relief;
        auto shadow = getShadow(uv, thickness, light);

        auto place = ink.y() / max(ink.x(), 1.0e-3f);
        auto hue =
            getPaletteColour(paletteColours, place + (thickness - 0.5f) * 0.10f);

        auto behind = isClear ? float3(thickness * 0.f, 0.f, 0.f)
                              : getBackdrop(clip) * shadow * (1.f - thickness);
        auto raised =
            getRaised(behind, hue, ink, thickness, towardsLight, shadow, shine);
        auto passed = getPassed(hue, ink, slope);
        auto lit = getPaperLight(towardsLight, shadow);
        auto gleam = shine * shadow * 0.10f;

        if (isClear)
        {
            auto stain = getStain(passed, ink.x());
            auto stained = float4(stain.xyz() * lit + gleam, stain.w());
            setFragment(select(onPaper > 0.5f, stained, float4(raised, thickness)));
            return;
        }

        auto paper = getSheet(uv) * passed * lit + gleam;
        setFragment(float4(select(onPaper > 0.5f, paper, raised), 1.f));
    }

    static Float getThickness(const Float& density)
    {
        return (1.f - exp(density * -1.4f)) * smoothstep(0.f, 0.22f, density);
    }

    Float getThicknessAt(const Float2& uv)
    {
        return getThickness(sampleLevel(dye, uv, 0.f).x());
    }

    // Per height of the view.
    Float2 getSlope(const Float2& uv, float reach)
    {
        auto x = float2(reach / extent.x(), 0.f);
        auto y = float2(0.f, reach / extent.y());
        return float2(getThicknessAt(uv + x) - getThicknessAt(uv - x),
                      getThicknessAt(uv + y) - getThicknessAt(uv - y))
               * (0.5f / reach);
    }

    Float getShadow(const Float2& uv, const Float& thickness, const Float3& light)
    {
        constexpr auto numSamples = 9;
        auto jitter = getHash(fragmentCoordinate().xy()) * 0.35f + 0.8f;
        auto blocked = thickness * 0.f;
        auto distance = 0.005f;

        for (auto index = 0; index < numSamples; ++index)
        {
            auto reach = jitter * distance;
            auto above = getThicknessAt(uv + light.xy() * reach / extent) - thickness
                         - reach * 2.2f;
            blocked = blocked + max(above, 0.f);
            distance *= 1.42f;
        }

        return exp(blocked * relief * -0.85f);
    }

    Float3 getBackdrop(const Float2& clip)
    {
        auto fromCentre = dot(clip, clip);
        return getPaletteColour(paletteColours, clip.y() * 0.2f + 0.35f)
               * (0.012f * exp(fromCentre * -0.7f) + 0.003f);
    }

    // The ink as a lit surface, multiplied by its thickness, and its glow.
    static Float3 getRaised(const Float3& behind,
                            const Float3& hue,
                            const Float3& ink,
                            const Float& thickness,
                            const Float& towardsLight,
                            const Float& shadow,
                            const Float& shine)
    {
        auto lit = shadow * towardsLight * (towardsLight * 1.3f + 0.4f) + 0.07f;
        auto body = hue * thickness * lit;
        auto glow = hue * min(ink.z(), 1.5f) * 0.75f;
        auto gloss = (hue * 0.5f + 0.5f) * shine * shadow * 0.55f;
        return behind + body + glow + gloss;
    }

    Float3 getSheet(const Float2& uv)
    {
        auto place = uv * extent;
        auto fibre = getNoise(float2(place.x() * 90.f, place.y() * 420.f))
                     + getNoise(float2(place.x() * 380.f, place.y() * 110.f));
        auto cloud = getFractalNoise(place * 5.f, 3);
        return getTint(0.60f + (fibre - 1.f) * 0.030f + (cloud - 0.5f) * 0.05f,
                       1.f,
                       0.965f,
                       0.89f);
    }

    static Float getPaperLight(const Float& towardsLight, const Float& shadow)
    {
        auto shading = mix(1.f, towardsLight * 1.667f, 0.55f);
        return shading * (shadow * 0.55f + 0.45f);
    }

    // How much of the paper's light gets through the ink.
    Float3 getPassed(const Float3& hue, const Float3& ink, const Float2& slope)
    {
        auto brightest = max(max(hue.x(), hue.y()), max(hue.z(), 1.0e-3f));
        auto absorbed = (1.f - hue / brightest) * 2.8f + 0.20f
                        + (1.f - getSaturation(hue, brightest)) * 0.9f;
        auto rim = min(length(slope) * 0.010f, 0.7f) * relief;
        auto density = ink.x() * (1.f + rim);
        return exp(absorbed * density * -1.f);
    }

    // The colour and alpha which, over white, look like white paper seen through the
    // ink. The alpha is mixed after the picture is encoded, so that is where the white
    // is taken out.
    static Float4 getStain(const Float3& passed, const Float& density)
    {
        auto seen = pow(passed, 1.f / 2.2f);
        auto white = min(seen.x(), min(seen.y(), seen.z()));
        auto present = smoothstep(0.01f, 0.12f, density);
        auto colour = pow(max(seen - white, 0.f) * present, 2.2f);
        return float4(colour, (1.f - white) * present);
    }

    static Float getSaturation(const Float3& colour, const Float& brightest)
    {
        return 1.f - min(colour.x(), min(colour.y(), colour.z())) / brightest;
    }

    // Only the ink, with its coverage as alpha.
    bool isClear;

    Uniform<Texture2D> dye;
    Uniform<Texture2D> velocity;
    Uniform<InputBuffer> paletteColours;

    // Of the whole fluid, in heights of the view.
    Uniform<Float2> extent;
    Uniform<Float> sinceStep;
    Uniform<Float> relief;
    Uniform<Float> onPaper;

    EACP_SHADER(dye, velocity, paletteColours, extent, sinceStep, relief, onPaper)
};

} // namespace ShaderVST::Ink

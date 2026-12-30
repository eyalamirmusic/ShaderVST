#pragma once

#include <ShaderVST/Render/ShaderHelpers.h>

#include <array>

// Enlarging the body and what is behind it to the size of the picture.
namespace ShaderVST::Liquid
{
using namespace eacp::GPU;

inline constexpr auto linearClamp =
    TextureSampling {TextureFilter::Linear, TextureAddressMode::Clamp};

// Draws the body's outline at full size, from how far each of its pixels missed it.
struct EnlargeKernel final : ComputeProgram
{
    explicit EnlargeKernel(bool withoutBackdropToUse)
        : withoutBackdrop(withoutBackdropToUse)
    {
        body.sampling = linearClamp;
        background.sampling = linearClamp;
        opacity.sampling = linearClamp;
        compile();
    }

    void reflectMembers(ShaderVisitor& visitor) override
    {
        EACP_GPU_FIELDS(visitor, body)

        if (withoutBackdrop)
        {
            EACP_GPU_FIELDS(visitor, opacity)
        }
        else
        {
            EACP_GPU_FIELDS(visitor, background)
        }

        EACP_GPU_FIELDS(
            visitor, target, width, height, sourceWidth, sourceHeight, enlargement)
    }

    void define() override
    {
        auto cell = threadPosition();
        auto uv = float2((toFloat(cell.x) + 0.5f) / width,
                         (toFloat(cell.y) + 0.5f) / height);

        auto soft = var(sampleLevel(body, uv, 0.f));
        auto missed = soft.get().w();
        auto coverage = var(1.f - smoothstep(0.05f, 1.05f, missed * enlargement));
        auto light = var(float3(constant(0.f), 0.f, 0.f));

        auto addBackground = [&]
        { light = getSharp(background, uv) * (1.f - coverage.get()); };

        if (!withoutBackdrop)
            ifThen(coverage.get() < 0.999f, addBackground);

        auto addBody = [&]
        {
            auto edge = smoothstep(0.f, 0.3f, missed);
            auto colour = mix(getSharp(body, uv), soft.get().xyz(), edge);
            light = light.get() + colour * coverage.get();
        };

        ifThen(coverage.get() > 0.001f, addBody);

        auto hidden = withoutBackdrop
                          ? coverage.get() * sampleLevel(opacity, uv, 0.f).x()
                          : constant(1.f);
        write(target, cell.x, cell.y, float4(light.get(), hidden));
    }

    // Catmull-Rom, kept within the nearest pixels' range so that nothing rings.
    Float3 getSharp(const Texture2D& source, const Float2& uv)
    {
        auto size = float2(sourceWidth, sourceHeight);
        auto place = uv * size - 0.5f;
        auto below = var(floor(place));
        auto within = var(place - below.get());
        auto t = within.get();

        auto first = t * (t * (1.f - t * 0.5f) - 0.5f);
        auto second = t * t * (t * 1.5f - 2.5f) + 1.f;
        auto third = t * (t * (2.f - t * 1.5f) + 0.5f);
        auto fourth = t * t * (t * 0.5f - 0.5f);
        auto middle = var(second + third);
        auto between = third / middle.get();

        auto at = [&](const Float& x, const Float& y)
        {
            return sampleLevel(
                       source, (below.get() + float2(x, y) + 0.5f) / size, 0.f)
                .xyz();
        };

        auto none = constant(0.f);
        auto one = constant(1.f);
        auto centre = var(at(between.x(), between.y()));
        auto top = first.y() * middle.get().x();
        auto bottom = fourth.y() * middle.get().x();
        auto left = first.x() * middle.get().y();
        auto right = fourth.x() * middle.get().y();
        auto inner = middle.get().x() * middle.get().y();

        auto sum = centre.get() * inner + at(between.x(), constant(-1.f)) * top
                   + at(between.x(), constant(2.f)) * bottom
                   + at(constant(-1.f), between.y()) * left
                   + at(constant(2.f), between.y()) * right;
        auto sharp = sum / (inner + top + bottom + left + right);

        auto a = var(at(none, none));
        auto b = var(at(one, none));
        auto c = var(at(none, one));
        auto d = var(at(one, one));
        auto darkest = min(min(a.get(), b.get()), min(c.get(), d.get()));
        auto brightest = max(max(a.get(), b.get()), max(c.get(), d.get()));
        return clamp(sharp, darkest, brightest);
    }

    bool withoutBackdrop;

    Uniform<Texture2D> body;

    // Only one of them is bound: what is behind the body, or how much of it the body
    // hides if that is left out.
    Uniform<Texture2D> background;
    Uniform<Texture2D> opacity;

    Uniform<WritableTexture2D> target;
    Uniform<Float> width;
    Uniform<Float> height;
    Uniform<Float> sourceWidth;
    Uniform<Float> sourceHeight;

    // The picture's pixels for one of the body's.
    Uniform<Float> enlargement;
};

// Smooths the edges inside the picture along their direction.
struct SmoothingShader final : ShaderProgram
{
    explicit SmoothingShader(bool withoutBackdropToUse)
        : withoutBackdrop(withoutBackdropToUse)
    {
        source.sampling = linearClamp;
        compile();
    }

    void define() override
    {
        auto corner = vertexInput(&ScreenVertex::position);
        auto uv = varying(getTextureCoordinates(corner));
        setPosition(float4(corner, 0.f, 1.f));

        auto texel = float2(texelWidth, texelHeight);
        auto colourAt = [&](const Float2& texels)
        { return sample(source, uv + texels * texel).xyz(); };
        auto cornerAt = [&](float x, float y)
        { return getPerceived(colourAt(float2(constant(x), y))); };

        auto centre = colourAt(float2(constant(0.f), 0.f));
        auto middle = getPerceived(centre);
        auto topLeft = cornerAt(-0.5f, -0.5f);
        auto topRight = cornerAt(0.5f, -0.5f);
        auto bottomLeft = cornerAt(-0.5f, 0.5f);
        auto bottomRight = cornerAt(0.5f, 0.5f);

        auto darkest =
            min(middle, min(min(topLeft, topRight), min(bottomLeft, bottomRight)));
        auto brightest =
            max(middle, max(max(topLeft, topRight), max(bottomLeft, bottomRight)));
        auto contrast = brightest - darkest;

        auto along = float2(bottomLeft + bottomRight - topLeft - topRight,
                            topLeft + bottomLeft - topRight - bottomRight);
        auto smallest = min(abs(along.x()), abs(along.y())) + 0.008f;
        auto edge = clamp(along / smallest, -3.f, 3.f);

        auto getNarrow = [&](const auto& at)
        { return (at(edge * -0.167f) + at(edge * 0.167f)) * 0.5f; };
        auto getWide = [&](const auto& at, const auto& narrow)
        { return narrow * 0.5f + (at(edge * -0.5f) + at(edge * 0.5f)) * 0.25f; };

        auto narrow = getNarrow(colourAt);
        auto wide = getWide(colourAt, narrow);
        auto wideLight = getPerceived(wide);
        auto isTooWide = wideLight < darkest || wideLight > brightest;
        auto amount = smoothstep(0.04f, 0.12f, contrast);
        auto colour = mix(centre, select(isTooWide, narrow, wide), amount);

        if (!withoutBackdrop)
        {
            setFragment(float4(colour, 1.f));
            return;
        }

        // Smoothed as the colour is, which is multiplied by it.
        auto alphaAt = [&](const Float2& texels)
        { return sample(source, uv + texels * texel).w(); };
        auto narrowAlpha = getNarrow(alphaAt);
        auto wideAlpha = getWide(alphaAt, narrowAlpha);
        auto alpha = mix(alphaAt(float2(constant(0.f), 0.f)),
                         select(isTooWide, narrowAlpha, wideAlpha),
                         amount);
        setFragment(float4(colour, alpha));
    }

    static Float getPerceived(const Float3& light)
    {
        auto luminance = max(getLuminance(light), 0.f);
        return sqrt(luminance / (luminance + 0.6f));
    }

    bool withoutBackdrop;

    Uniform<Texture2D> source;
    Uniform<Float> texelWidth;
    Uniform<Float> texelHeight;

    EACP_SHADER(source, texelWidth, texelHeight)
};

} // namespace ShaderVST::Liquid

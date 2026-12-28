#pragma once

#include "GridMotion.h"

#include <ShaderVST/Render/ShaderHelpers.h>

namespace ShaderVST::Kinetic
{
using namespace eacp::GPU;

inline constexpr auto ballRadius = 0.15f;
inline constexpr auto firstBallX = -5.175f;
inline constexpr auto firstBallZ = 2.475f;
inline constexpr auto restHeight = 1.6f;

inline constexpr auto wireRadius = 0.0032f;
inline constexpr auto wireStart = ballRadius + 0.044f;
inline constexpr auto wireEnd = 7.3f;

struct Corner
{
    float offset[2];
};

struct BallInstance
{
    float centre[3];
    float cell[2];
    float metal[3];
};

struct PictureShader final : ShaderProgram
{
    PictureShader()
    {
        picture.sampling = {TextureFilter::Linear, TextureAddressMode::Clamp};
        compile();
    }

    void define() override
    {
        auto position = vertexInput(&ScreenVertex::position);
        auto uv = varying(getTextureCoordinates(position));
        setPosition(float4(position, 0.f, 1.f));
        setFragment(float4(sample(picture, uv).xyz(), 1.f));
    }

    Uniform<Texture2D> picture;

    EACP_SHADER(picture)
};

struct OverlayShader : ShaderProgram
{
    Float3 getConstant(float x, float y, float z)
    {
        return float3(constant(x), constant(y), constant(z));
    }
};

// Multiplies what is already drawn of each sphere.
struct BallShader final : OverlayShader
{
    BallShader() { compile(); }

    void define() override
    {
        auto corner = vertexInput(&Corner::offset);
        auto place = instanceInput(&BallInstance::centre, 1);
        auto itsCell = instanceInput(&BallInstance::cell, 1);
        auto itsMetal = instanceInput(&BallInstance::metal, 1);

        auto toEye = eye - place;
        auto distanceSquared = dot(toEye, toEye);
        auto facing = toEye / sqrt(distanceSquared);
        auto right = normalize(cross(getConstant(0.f, 1.f, 0.f), facing));
        auto above = cross(facing, right);
        auto silhouette =
            sqrt(distanceSquared / (distanceSquared - ballRadius * ballRadius))
            * ballRadius * 1.08f;
        auto world = place + (right * corner.x() + above * corner.y()) * silhouette;
        setPosition(viewProjection * float4(world, 1.f));

        auto position = varying(world);
        auto centre = varying(place);
        auto cell = varying(itsCell);
        auto metal = varying(itsMetal);

        auto ray = normalize(position - eye);
        auto offset = centre - eye;
        auto along = dot(offset, ray);
        auto missSquared = max(dot(offset, offset) - along * along, 0.f);
        auto pixel = along * pixelsToUnits;
        auto coverage =
            clamp((ballRadius - sqrt(missSquared)) / pixel + 0.5f, 0.f, 1.f);
        setDiscardBelow(coverage, 0.002f);

        auto within = sqrt(max(ballRadius * ballRadius - missSquared, 0.f));
        auto hit = eye + ray * (along - within);
        auto normal = normalize(hit - centre);
        auto facingEye = clamp(dot(normal, ray) * -1.f, 0.f, 1.f);
        auto bounced = ray + normal * (facingEye * 2.f);

        auto grazing = 1.f - facingEye;
        auto edge = grazing * grazing * grazing * grazing * grazing;
        auto unchanged = getConstant(1.f, 1.f, 1.f);
        auto tint = mix(metal, unchanged, edge);
        auto seen = mix(constant(1.f), getUnblocked(hit, bounced, cell), neighbours);

        setFragment(float4(mix(unchanged, tint * seen, coverage), 1.f));
    }

    // Another sphere shows as a dark ball with a bright rim, as they all do.
    Float getUnblocked(const Float3& from, const Float3& ray, const Float2& cell)
    {
        constexpr auto reach = 2;
        auto light = constant(1.f);

        for (auto x = -reach; x <= reach; ++x)
            for (auto z = -reach; z <= reach; ++z)
            {
                if (x == 0 && z == 0)
                    continue;

                auto column = floor(cell.x() + 0.5f) + static_cast<float>(x);
                auto row = floor(cell.y() + 0.5f) + static_cast<float>(z);
                auto exists = step(0.f, column) * step(0.f, row)
                              * step(column, numColumns - 1.f)
                              * step(row, numRows - 1.f);
                auto index = clamp(
                    column * static_cast<float>(numRows) + row, 0.f, numBalls - 1.f);
                auto other = float3(column * ballSpacing + firstBallX,
                                    heights[toUInt(index)] + restHeight,
                                    row * -ballSpacing + firstBallZ);

                auto offset = other - from;
                auto along = dot(offset, ray);
                auto missSquared = dot(offset, offset) - along * along;
                auto share = missSquared / (ballRadius * ballRadius);
                auto cover = (1.f - smoothstep(0.9f, 1.05f, share))
                             * step(0.f, along) * exists;
                auto rim = share * share * share;
                light = light * mix(constant(1.f), rim * 0.75f + 0.2f, cover);
            }

        return light;
    }

    Uniform<InputBuffer> heights;
    Uniform<Float4x4> viewProjection;
    Uniform<Float3> eye;

    // The width of a pixel at a distance of 1.
    Uniform<Float> pixelsToUnits;
    Uniform<Float> neighbours;

    EACP_SHADER(heights, viewProjection, eye, pixelsToUnits, neighbours)
};

struct WireShader final : OverlayShader
{
    WireShader() { compile(); }

    void define() override
    {
        auto corner = vertexInput(&Corner::offset);
        auto place = instanceInput(&BallInstance::centre, 1);
        instanceInput(&BallInstance::cell, 1);
        instanceInput(&BallInstance::metal, 1);

        auto height = mix(place.y() + wireStart, constant(wireEnd), corner.y());
        auto point = float3(place.x(), height, place.z());
        auto toEye = eye - point;
        auto side = normalize(cross(getConstant(0.f, 1.f, 0.f), toEye));
        auto pixel = max(dot(toEye, forward) * -1.f, 0.05f) * pixelsToUnits;
        auto halfPixels = wireRadius / pixel;
        auto extent = (halfPixels + 1.f) * corner.x();
        auto world = point + side * (extent * pixel);
        setPosition(viewProjection * float4(world, 1.f));

        auto across = abs(varying(extent));
        auto radius = varying(halfPixels);
        auto position = varying(world);

        // The share of the pixel that the wire hides, however thin it is.
        auto cover =
            clamp(min(across + 0.5f, radius) - max(across - 0.5f, radius * -1.f),
                  0.f,
                  1.f);

        // Where the slot in the ceiling lets the sun in.
        constexpr auto slotLeft = -8.5f;
        constexpr auto slotRight = -7.f;
        constexpr auto slotHeight = 8.6f;
        auto fromSlot = position.x() - (slotHeight - position.y()) * 0.72f;
        auto sunny =
            smoothstep(slotLeft - 0.03f, slotLeft + 0.03f, fromSlot)
            * (1.f - smoothstep(slotRight - 0.03f, slotRight + 0.03f, fromSlot));

        auto up =
            clamp((position.y() - restHeight) / (wireEnd - restHeight), 0.f, 1.f);
        auto daylight = exp((position.x() + 8.5f) * -0.16f);
        auto steel =
            getConstant(0.80f, 0.90f, 1.f) * (daylight * (0.08f + up * 0.22f))
            + getConstant(1.f, 0.96f, 0.9f) * (0.02f + up * up * 0.05f);
        auto lit =
            steel * light + getConstant(1.f, 0.94f, 0.84f) * (sunny * sun * 0.5f);

        setFragment(float4(lit, cover * 0.85f));
    }

    Uniform<Float4x4> viewProjection;
    Uniform<Float3> eye;
    Uniform<Float3> forward;
    Uniform<Float> pixelsToUnits;
    Uniform<Float> light;
    Uniform<Float> sun;

    EACP_SHADER(viewProjection, eye, forward, pixelsToUnits, light, sun)
};

} // namespace ShaderVST::Kinetic

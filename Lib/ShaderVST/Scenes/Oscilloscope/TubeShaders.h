#pragma once

#include "BeamKernels.h"

#include <ShaderVST/Render/ShaderHelpers.h>

#include <numbers>

// The beam, the phosphor it excites and the glass in front. Red holds light, green
// light times its palette position and blue light times its age in seconds.
namespace ShaderVST::Oscilloscope
{

// Drawn numPoints times: a quad around each line between two points, lit by the
// integral of a round Gaussian spot moving along it.
struct BeamShader final : ShaderProgram
{
    static constexpr auto spotReach = 3.2f;
    static constexpr auto brightness = 5.5f;
    static constexpr auto slowing = 0.4f;
    static constexpr auto shortestInSpots = 0.02f;

    BeamShader() { compile(); }

    void define() override
    {
        auto corner = vertexInput(&ScreenVertex::position);
        auto index = instanceId();
        auto next = min(index + 1u, static_cast<unsigned>(numPoints - 1));
        auto point = points.read4(index);
        auto nextPoint = points.read4(next);

        auto from = point.xy() * halfSide;
        auto line = nextPoint.xy() * halfSide - from;
        auto distance = length(line);
        auto isMoving = distance > spot * shortestInSpots;
        auto reached = max(distance, spot * shortestInSpots);
        auto direction = float2(select(isMoving, line.x() / reached, 1.f),
                                select(isMoving, line.y() / reached, 0.f));
        auto normal = float2(-direction.y(), direction.x());

        auto isLinked = abs(nextPoint.w() - point.w()) < 0.5f;
        auto reach = select(isLinked, spot * spotReach, 0.f);
        auto alongLine =
            select(corner.x() > 0.f, reached, 0.f) * select(isLinked, 1.f, 0.f)
            + corner.x() * reach;
        auto acrossLine = corner.y() * reach;
        auto place = from + direction * alongLine + normal * acrossLine;

        // The length that the whole trace would have at this speed.
        auto speed = reached / halfSide * pointsInTrace;
        auto exposed = pow(speed, slowing) / speed * pointsInTrace * brightness;
        auto position =
            smoothstep(slowest, slowest + 5.f, log2(speed + 0.001f)) * 0.86f
            + point.w() * 0.14f;

        setPosition(float4(place / halfSize, 0.f, 1.f));

        auto along = varying(alongLine / spot);
        auto across = varying(acrossLine / spot);
        auto end = varying(reached / spot, Interpolation::flat());
        auto lit = varying(exposed * point.z() * strength / pointsInTrace,
                           Interpolation::flat());
        auto colour = varying(position, Interpolation::flat());

        constexpr auto rootHalf = 1.f / std::numbers::sqrt2_v<float>;
        auto swept = (erf(along * rootHalf) - erf((along - end) * rootHalf)) * 0.5f;
        auto light = max(swept, 0.f) * exp(across * across * -0.5f) * lit;

        setFragment(float4(light, light * colour, 0.f, 1.f));
    }

    Uniform<InputBuffer> points;
    Uniform<Float2> halfSize;
    Uniform<Float> halfSide;
    Uniform<Float> spot;
    Uniform<Float> strength;
    Uniform<Float> pointsInTrace;

    // The speed that the palette starts at, as a power of two.
    Uniform<Float> slowest;

    EACP_SHADER(points, halfSize, halfSide, spot, strength, pointsInTrace, slowest)
};

// The old light decays, and the beam adds what decayed, so that a still figure stays
// equally bright at any frame rate and persistence.
struct PhosphorShader final : ShaderProgram
{
    PhosphorShader() { compile(); }

    void define() override
    {
        auto position = vertexInput(&ScreenVertex::position);
        auto uv = varying(getTextureCoordinates(position));
        setPosition(float4(position, 0.f, 1.f));

        auto old = sample(phosphor, uv).xyz();
        auto excited = sample(beam, uv).xyz();
        auto added = excited * min(brightestBeam / max(excited.x(), 1.f), 1.f);
        auto aged = float3(old.xy(), old.z() + old.x() * delta);
        setFragment(float4(aged * kept + added * (1.f - kept), 1.f));
    }

    static constexpr auto brightestBeam = 24.f;

    Uniform<Texture2D> phosphor;
    Uniform<Texture2D> beam;
    Uniform<Float> kept;
    Uniform<Float> delta;

    EACP_SHADER(phosphor, beam, kept, delta)
};

struct GlassShader final : ShaderProgram
{
    static constexpr auto division = 0.25f;
    static constexpr auto beamShare = 0.7f;

    explicit GlassShader(bool isClearToUse)
        : isClear(isClearToUse)
    {
        phosphor.sampling = {TextureFilter::Linear, TextureAddressMode::Clamp};
        beam.sampling = phosphor.sampling;
        compile();
    }

    void define() override
    {
        auto position = vertexInput(&ScreenVertex::position);
        auto flat = varying(position);
        setPosition(float4(position, 0.f, 1.f));

        auto bulge = float2(flat.y() * flat.y(), flat.x() * flat.x()) * curvature;
        auto tube = flat * (bulge + 1.f);
        auto place = tube * halfSize / halfSide;

        auto rim = halfSize * (0.02f * curvature + 1.f);
        auto edge = getBoxDistance(
            tube * halfSize, rim, halfSide * (0.02f + curvature * 0.9f));
        auto inside = 1.f - smoothstep(-6.f * pixelScale, 1.f * pixelScale, edge);
        auto shade = 1.f - exp(min(edge, 0.f) / halfSide * 9.f) * curvature * 2.f;

        auto uv = getTextureCoordinates(tube);
        auto afterglow = sample(phosphor, uv).xyz();
        auto now = sample(beam, uv).xyz();

        auto picture = getTrace(afterglow, now);

        if (!isClear)
            picture =
                picture + getScale(place, afterglow.x()) + getGlass(flat, place);

        setFragment(float4(picture * inside * max(shade, 0.f), 1.f));
    }

    Float3 getTrace(const Float3& afterglow, const Float3& now)
    {
        auto light = afterglow.x() + now.x() * beamShare;
        auto position = (afterglow.y() + now.y() * beamShare) / (light + 1.0e-4f);
        auto age = afterglow.z() / (afterglow.x() + 1.0e-4f) / persistence;
        auto old = clamp(age - 0.5f, 0.f, 1.5f) * afterglow.x() / (light + 1.0e-4f);

        auto grain =
            0.94f + getHash(floor(fragmentCoordinate().xy() / pixelScale)) * 0.12f;
        auto shown = 1.f - exp(light * grain * -1.1f);
        auto hot = shown * shown * shown * shown;

        auto high = energies[Energy::high];
        auto colour =
            getPaletteColour(paletteColours, position - old * 0.3f + high * 0.15f);
        return colour * shown * 1.05f + hot * 0.45f;
    }

    // The lines etched into the glass, lit from its edge and by the trace behind it.
    Float3 getScale(const Float2& place, const Float& behind)
    {
        auto radius = length(place);
        auto cells = max(getLines(place.x()), getLines(place.y()));
        auto rings = getLines(radius);
        auto axes = max(getLine(place.x()), getLine(place.y()));

        auto diagonal = 1.f / std::numbers::sqrt2_v<float>;
        auto diagonals = max(getLine((place.x() - place.y()) * diagonal),
                             getLine((place.x() + place.y()) * diagonal));
        auto rim = getLine(radius - 0.9f);

        auto figure = max(cells * 0.4f, max(diagonals, rim) * 0.9f);
        auto sweep = cells * 0.75f;
        auto circle = rings * 0.75f;
        auto lines = max(
            select(isFigure > 0.5f, figure, select(isCircle > 0.5f, circle, sweep)),
            max(axes, getTicks(place)));

        auto mid = energies[Energy::mid];
        auto lamp = 0.035f + mid * mid * 0.16f;
        auto lit = lamp + (1.f - exp(-behind)) * 0.10f;
        return getPaletteColour(paletteColours, constant(0.62f)) * lines * lit
               * etched;
    }

    Float getLine(const Float& distance)
    {
        auto pixels = abs(distance) * halfSide;
        return 1.f - smoothstep(0.35f * pixelScale, 1.1f * pixelScale, pixels);
    }

    Float getLines(const Float& along)
    {
        return getLine((fract(along / division + 0.5f) - 0.5f) * division);
    }

    Float getTicks(const Float2& place)
    {
        auto small = division / 5.f;
        auto tickAt = [&](const Float& along, const Float& away)
        {
            auto line = getLine((fract(along / small + 0.5f) - 0.5f) * small);
            return line * (1.f - smoothstep(0.011f, 0.014f, abs(away)));
        };

        return max(tickAt(place.x(), place.y()), tickAt(place.y(), place.x()));
    }

    Float3 getGlass(const Float2& flat, const Float2& place)
    {
        auto low = energies[Energy::low];
        auto fromCentre = dot(place, place);
        auto halo = exp(fromCentre * -1.5f) * (0.006f + low * low * 0.05f);
        auto haze = exp(fromCentre * -0.35f) * 0.004f;

        auto sheen = smoothstep(0.2f, 1.6f, flat.y() - flat.x() * 0.45f);
        return getPaletteColour(paletteColours, constant(0.15f)) * halo
               + getPaletteColour(paletteColours, constant(0.7f))
                     * (haze + sheen * 0.012f * (0.3f + curvature * 2.f));
    }

    // Only the trace, without the glass and the lines etched into it.
    bool isClear;

    Uniform<Texture2D> phosphor;
    Uniform<Texture2D> beam;
    Uniform<InputBuffer> energies;
    Uniform<InputBuffer> paletteColours;
    Uniform<Float2> halfSize;
    Uniform<Float> halfSide;
    Uniform<Float> pixelScale;
    Uniform<Float> persistence;
    Uniform<Float> etched;
    Uniform<Float> curvature;
    Uniform<Float> isFigure;
    Uniform<Float> isCircle;

    EACP_SHADER(phosphor,
                beam,
                energies,
                paletteColours,
                halfSize,
                halfSide,
                pixelScale,
                persistence,
                etched,
                curvature,
                isFigure,
                isCircle)
};

} // namespace ShaderVST::Oscilloscope

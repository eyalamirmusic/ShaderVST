#pragma once

#include "TerrainGround.h"

#include <ShaderVST/Render/Scene.h>

namespace ShaderVST::Terrain
{

// The energies, followed slowly, for the light in the sky and the haze.
struct MoodKernel final : ComputeProgram
{
    MoodKernel() { compile(); }

    void define() override
    {
        auto thread = threadId();
        auto previous = mood[thread];
        auto now = energies[thread];
        auto rate = select(now > previous, rise, fall);
        write(mood, thread, mix(previous, now, rate));
    }

    Uniform<InputBuffer> energies;
    Uniform<OutputBuffer> mood;
    Uniform<Float> rise;
    Uniform<Float> fall;

    EACP_SHADER(energies, mood, rise, fall)
};

struct GridVertex
{
    float column;

    // Below 0 is the foot of the front face.
    float row;
};

struct WaterVertex
{
    float x;
    float z;
};

struct Landscape : ShaderProgram
{
    // Of a normalized direction. The ground and the water fade into it too.
    Float3 getHaze(const Float3& direction)
    {
        auto level = max(length(float2(direction.x(), direction.z())), 0.001f);
        auto beside = direction.x() / level;
        auto above = abs(direction.y());
        auto bass = mood[Energy::low];

        auto colour = getPaletteColour(paletteColours, 0.74f - abs(beside) * 0.95f);
        auto band = exp(above * -6.f) * 0.055f + exp(above * -24.f) * 0.11f;
        auto from = beside * beside * 14.f + above * above * 42.f;
        auto glow = exp(from * -1.f) * (0.09f + bass * bass * 0.75f);
        auto core = exp(from * -7.f) * (0.05f + bass * bass * 0.6f);

        return colour * (band * (0.35f + bass * 1.3f) + glow)
               + (colour * 0.6f + 0.4f) * core;
    }

    // A wave of light that every beat sends up the valley.
    Float getSweep(const Float& depth)
    {
        auto age = onsets[static_cast<unsigned>(Analyzer::onsetAgeSeconds)];
        auto front = age * 15.f;
        auto width = 0.5f + front * 0.13f;
        auto from = (depth - front) / width;
        auto trail = select(from > 0.f, 2.5f, 0.7f);
        return exp(from * from * -trail) * exp(age * -2.4f);
    }

    Float getFog(const Float& depth)
    {
        return 1.f - exp(max(depth, 0.f) * thickness * -1.f);
    }

    // Without a sky, the fog leads to nothing instead of to the haze. Thin fog is left
    // out, or what is behind the picture would show through the nearest mountains.
    static Float4 getFadedOut(const Float3& lit, const Float& fog)
    {
        auto visible = 1.f - smoothstep(0.3f, 1.f, fog);
        return float4(lit * visible, visible);
    }

    Uniform<InputBuffer> paletteColours;
    Uniform<InputBuffer> mood;
    Uniform<InputBuffer> onsets;
    Uniform<Float> thickness;
};

struct SkyShader final : Landscape
{
    SkyShader() { compile(); }

    void define() override
    {
        auto position = vertexInput(&ScreenVertex::position);
        setPosition(float4(position, 1.f, 1.f));

        auto ray = varying(forward + right * position.x() + up * position.y());
        auto seen = normalize(ray);
        auto direction = float3(seen.x(), seen.y() * upright, seen.z());

        auto lit = getHaze(direction) + getStars(direction) + getAurora(direction);
        setFragment(float4(lit, 1.f));
    }

    // Marched upwards through thin curtains, so that they fold in perspective.
    Float3 getAurora(const Float3& direction)
    {
        constexpr auto numSteps = 22.f;

        auto mids = mood[Energy::mid];
        auto highs = mood[Energy::high];
        auto above = max(direction.y(), 0.f);
        auto pixel = fragmentCoordinate();
        auto jitter = getHash(float2(pixel.x(), pixel.y()));
        auto plane = float2(direction.x(), direction.z()) / (above + 0.13f);

        auto light = var(float3(constant(0.f), 0.f, 0.f));
        auto step = var(constant(0.f));

        auto march = [&]
        {
            auto t = (step.get() + jitter) * (1.f / numSteps);
            auto place = plane * (1.1f + t * 0.42f);
            auto bend = getNoise(float2(place.x() * 0.55f + time * 0.05f,
                                        place.y() * 0.55f - time * 0.03f));
            auto fold = getNoise(float2(place.x() * 0.95f + bend * 2.6f,
                                        place.y() * 0.36f + time * 0.045f + 9.f));
            auto curtain = pow(1.f - min(abs(fold * 2.f - 1.f), 1.f), 13.f);
            auto rays = getNoise(float2(place.x() * 11.f + bend * 9.f,
                                        place.y() * 2.2f - time * 0.25f));
            auto streaked = mix(1.f, rays * rays * 2.8f, 0.3f + highs * 0.7f);
            auto fade = exp(t * -2.6f) * smoothstep(0.f, 0.08f, t);
            auto colour = getPaletteColour(paletteColours, 0.86f - t * 0.95f);

            light += colour * (curtain * streaked * fade);
            step += 1.f;
        };
        loop(step.get() < numSteps, march);

        auto window = smoothstep(0.015f, 0.16f, above)
                      * (1.f - smoothstep(0.5f, 0.95f, above));
        auto strength = (0.16f + mids * mids * 1.5f) * aurora * window;
        return light.get() * (strength * 6.f / numSteps);
    }

    Float3 getStars(const Float3& direction)
    {
        auto around = atan2(direction.x(), -direction.z());
        auto cells = float2(around, direction.y()) * (1.f / starSize);
        auto cell = floor(cells);
        auto chance = getHash(cell + 311.f);
        auto centre =
            float2(getHash(cell + 541.f), getHash(cell + 797.f)) * 0.6f + 0.2f;

        auto pixels = length(cells - cell - centre) * starSize * pixelsPerUnit;
        auto dot = 1.f - smoothstep(0.35f, 1.25f, pixels);
        auto highs = mood[Energy::high];
        auto wave = sin(time * (1.5f + chance * 2.f) + chance * 400.f);
        auto twinkle = 0.55f + highs * 1.4f + wave * (0.2f + highs * 0.5f);
        auto isStar = smoothstep(0.86f, 1.f, chance);
        auto brightness =
            dot * isStar * twinkle * smoothstep(0.04f, 0.5f, direction.y());

        return (getPaletteColour(paletteColours, chance * 7.f - 6.f) * 0.4f + 0.6f)
               * brightness * 0.9f;
    }

    static constexpr auto starSize = 0.024f;

    Uniform<Float3> forward;
    Uniform<Float3> right;
    Uniform<Float3> up;

    // -1 for the picture in the water.
    Uniform<Float> upright;
    Uniform<Float> aurora;
    Uniform<Float> pixelsPerUnit;
    Uniform<Float> time;

    EACP_SHADER(paletteColours,
                mood,
                onsets,
                thickness,
                forward,
                right,
                up,
                upright,
                aurora,
                pixelsPerUnit,
                time)
};

struct GroundShader final : Landscape
{
    explicit GroundShader(bool withoutSkyToUse)
        : withoutSky(withoutSkyToUse)
    {
        compile();
    }

    void define() override
    {
        auto column = vertexInput(&GridVertex::column);
        auto gridRow = vertexInput(&GridVertex::row);

        auto isFoot = gridRow < -0.5f;
        auto row = max(gridRow, 0.f);
        auto index =
            toUInt(row) * static_cast<unsigned>(numColumns) + toUInt(column);
        auto point = ground.read2(index);
        auto slope = slopes.read3(index);

        auto distance = select(row < 0.5f, 0.f, row - 1.f + progress);
        auto depth = getDepth(distance);
        auto side = getSide(column);
        auto top = point.x();
        auto height = select(isFoot, bottom, top);
        auto world = float3(
            getReach(side) * getHalfWidth(depth, spread), height, depth * -1.f);

        auto within = Interpolation::perspective(InterpolationSampling::Centroid);

        setPosition(viewProjection * float4(world, 1.f));
        shade(varying(world, within),
              varying(slope, within),
              varying(float3(side, distance, point.y()), within),
              // Centroid derivatives are not repeatable on every GPU.
              varying(float3(side, distance, height)),
              max(varying(top - height), 0.f));
    }

    void shade(const Float3& world,
               const Float3& slope,
               const Float3& place,
               const Float3& centre,
               const Float& drop)
    {
        setDiscardBelow(world.y() + submerged, 0.f);

        auto side = place.x();
        auto distance = place.y();
        auto level = clamp(place.z(), 0.f, 1.f);
        auto depth = world.z() * -1.f;
        auto isFace = smoothstep(0.f, 0.004f, drop);

        auto toEye = eye - world;
        auto view = normalize(toEye);
        auto normal = getNormal(side, distance, slope, centre);
        auto frequency = getFrequency(side);

        auto loudness = clamp(level * (0.9f + frequency * 0.35f), 0.f, 1.f);
        auto power = loudness * loudness * loudness;
        auto colour = getPaletteColour(paletteColours,
                                       frequency * 0.96f + 0.02f - power * 0.06f);
        auto sweep = getSweep(depth);

        auto solid = getSolid(world, normal, view, colour, slope.z(), power, sweep);
        auto wire =
            getWire(side, distance, centre, normal, view, colour, power, sweep);
        auto contour =
            getContours(world, centre, normal, view, colour, power, sweep);
        auto land = select(style < 0.5f, solid, select(style < 1.5f, wire, contour));

        auto wet = exp(abs(world.y()) * -48.f) * exp(depth * -0.12f);
        auto shore = colour * wet * (0.05f + loudness * 0.35f + sweep * 0.2f);
        auto face = getFace(drop, colour, loudness);
        auto lit = mix(land + shore, face, isFace);

        auto ending =
            smoothstep(0.6f, 0.93f, distance * (1.f / static_cast<float>(numRows)));
        auto fog = max(getFog(depth), ending);
        auto sides = smoothstep(1.02f, widestSide, abs(side)) * 0.8f;

        if (withoutSky)
        {
            setFragment(getFadedOut(lit * (1.f - sides), fog));
            return;
        }

        auto low = max(world.y(), 0.f);
        auto direction =
            normalize(float3(view.x() * -1.f, low * 0.02f, view.z() * -1.f));

        setFragment(float4(mix(lit * (1.f - sides), getHaze(direction), fog), 1.f));
    }

    // The mesh's slopes, with rock too fine for the mesh. It fades before a pixel
    // covers more than its detail.
    Float3 getNormal(const Float& side,
                     const Float& distance,
                     const Float3& slope,
                     const Float3& centre)
    {
        auto across = getReach(side) * spread * 1.3f;
        auto acrossPerPixel = fwidth(getReach(centre.x()) * spread * 1.3f);
        auto distancePerPixel = fwidth(centre.y());
        auto row = scroll - distance;
        auto steep = clamp(length(slope.xy()) * 0.9f, 0.f, 1.f);
        auto bumps = float2(constant(0.f), 0.f);

        for (auto frequency: {16, 48})
        {
            auto cells = static_cast<float>(frequency);
            auto acrossCell = 1.f / cells;
            auto rowCell = static_cast<float>(rowsPerNoiseCell) / cells;
            auto step = 0.35f;

            auto footprint =
                max(acrossPerPixel / acrossCell, distancePerPixel / rowCell);
            auto visible = 1.f - smoothstep(0.2f, 0.65f, footprint);

            auto here = getGroundNoise(across, row, frequency);
            auto beside = getGroundNoise(across + acrossCell * step, row, frequency);
            auto behind = getGroundNoise(across, row - rowCell * step, frequency);
            bumps = bumps
                    + float2(beside - here, behind - here)
                          * (visible * (frequency == 16 ? 1.8f : 1.f));
        }

        auto rough = bumps * ((0.12f + steep) * (0.35f + sharpness * 0.9f));
        return normalize(float3(
            (slope.x() + rough.x()) * -1.f, constant(1.f), slope.y() + rough.y()));
    }

    Float3 getSolid(const Float3& world,
                    const Float3& normal,
                    const Float3& view,
                    const Float3& colour,
                    const Float& crest,
                    const Float& power,
                    const Float& sweep)
    {
        auto bass = mood[Energy::low];
        auto mids = mood[Energy::mid];
        auto glowColour = getPaletteColour(paletteColours, constant(0.72f));
        auto skyColour = getPaletteColour(paletteColours, constant(0.55f));

        auto toGlow = normalize(float3(world.x() * -0.35f, constant(0.6f), -1.5f));
        auto glowing = max(dot(normal, toGlow), 0.f);
        auto moon =
            max(dot(normal, normalize(float3(constant(-0.55f), 0.5f, 0.6f))), 0.f);
        auto facing = clamp(dot(normal, view), 0.f, 1.f);
        auto rim = pow(1.f - facing, 4.f);
        auto edge = smoothstep(0.004f, 0.09f, crest);
        auto high = clamp(world.y() * 0.7f, 0.f, 1.f);

        auto open = smoothstep(-0.14f, 0.03f, crest) * 0.75f + 0.25f;
        auto rock = colour * 0.55f + 0.30f;
        auto moonColour = skyColour * 0.45f + 0.55f;
        auto light =
            glowColour * (glowing * (0.09f + bass * bass * 0.40f))
            + skyColour * (normal.y() * normal.y() * (0.006f + mids * 0.03f))
            + moonColour * (moon * moon * 0.19f);
        auto lit = rock * light * open;
        auto silhouette = (glowColour * 0.6f + colour * 0.4f)
                          * (rim * (0.10f + bass * 0.35f) * (0.25f + high));
        auto molten = colour * (power * (0.10f + edge * 1.5f) + edge * 0.02f);
        auto tips = (colour * 0.5f + 0.5f) * (edge * power * power * 1.3f);
        auto swept = colour * (sweep * (0.03f + edge * 0.35f + rim * 0.25f));

        return lit + silhouette + molten + tips + swept;
    }

    Float3 getWire(const Float& side,
                   const Float& distance,
                   const Float3& centre,
                   const Float3& normal,
                   const Float3& view,
                   const Float3& colour,
                   const Float& power,
                   const Float& sweep)
    {
        auto lane = getLine(side * 36.f, fwidth(centre.x() * 36.f), 0.5f);
        auto ridge =
            getLine((scroll - distance) * 0.25f, fwidth(centre.y() * 0.25f), 0.65f);
        auto rim = pow(1.f - clamp(dot(normal, view), 0.f, 1.f), 3.f);

        auto lines = ridge * (0.09f + power * 2.2f + sweep * 0.5f)
                     + lane * (0.045f + power * 0.7f + sweep * 0.3f);
        auto hot = (colour * 0.4f + 0.6f) * (ridge * power * power * 0.9f);
        return colour * (lines + 0.004f + power * 0.05f + rim * 0.02f) + hot;
    }

    Float3 getContours(const Float3& world,
                       const Float3& centre,
                       const Float3& normal,
                       const Float3& view,
                       const Float3& colour,
                       const Float& power,
                       const Float& sweep)
    {
        auto minor = getLine(world.y() * 14.f, fwidth(centre.z() * 14.f), 0.45f);
        auto major = getLine(world.y() * 2.8f, fwidth(centre.z() * 2.8f), 0.9f);
        auto rim = pow(1.f - clamp(dot(normal, view), 0.f, 1.f), 3.f);
        auto high = clamp(world.y() * 0.8f, 0.f, 1.f);

        auto lines = minor * (0.05f + high * 0.3f + power * 0.8f + sweep * 0.3f)
                     + major * (0.14f + high * 0.7f + power * 1.6f + sweep * 0.6f);
        return colour * (lines + 0.006f + high * 0.02f + rim * 0.035f);
    }

    // Lines through the whole numbers, half a width in points. Where they are closer
    // than a few pixels they become their average.
    Float getLine(const Float& position, const Float& change, float halfWidth)
    {
        auto perPixel = max(change, 0.00001f);
        auto width = pixelScale * halfWidth;
        auto pixels = abs(fract(position + 0.5f) - 0.5f) / perPixel;
        auto line = 1.f - smoothstep(width * 0.4f, width + 1.1f, pixels);
        auto average = min(perPixel * (width + 0.5f) * 2.f, 0.35f);
        return mix(line, average, smoothstep(0.12f, 0.38f, perPixel));
    }

    // The cut at the front: the live spectrum, bright along its edge.
    Float3 getFace(const Float& drop, const Float3& colour, const Float& loudness)
    {
        auto perPixel = max(length(float2(dfdx(drop), dfdy(drop))), 0.00001f);
        auto line = 1.f - smoothstep(0.8f, 2.8f, drop / perPixel / pixelScale);
        auto glow = exp(drop * -4.5f);
        auto hot = (colour * 0.6f + 0.4f) * line;
        return colour * (glow * (0.02f + loudness * loudness * 0.55f) + 0.004f)
               + hot * (0.10f + loudness * loudness * 1.6f);
    }

    bool withoutSky;

    Uniform<InputBuffer> ground;
    Uniform<InputBuffer> slopes;
    Uniform<Float4x4> viewProjection;
    Uniform<Float3> eye;

    // How far below the water is drawn.
    Uniform<Float> submerged;
    Uniform<Float> progress;
    Uniform<Float> spread;
    Uniform<Float> scroll;
    Uniform<Float> sharpness;
    Uniform<Float> style;
    Uniform<Float> pixelScale;

    EACP_SHADER(paletteColours,
                mood,
                onsets,
                thickness,
                ground,
                slopes,
                viewProjection,
                eye,
                submerged,
                progress,
                spread,
                scroll,
                sharpness,
                style,
                pixelScale)
};

struct WaterShader final : Landscape
{
    explicit WaterShader(bool withoutSkyToUse)
        : withoutSky(withoutSkyToUse)
    {
        mirrored.sampling = {TextureFilter::Linear, TextureAddressMode::Clamp};
        compile();
    }

    void define() override
    {
        auto x = vertexInput(&WaterVertex::x);
        auto z = vertexInput(&WaterVertex::z);
        auto world = varying(float3(x, x * 0.f, z));
        setPosition(viewProjection * float4(x, x * 0.f, z, 1.f));

        auto depth = world.z() * -1.f;
        auto view = normalize(eye - world);
        auto waves = getWaves(world.x(), depth);

        auto pixel = fragmentCoordinate();
        auto screen = float2(pixel.x() / width, pixel.y() / height);
        auto moved = screen + float2(waves.x() * 0.035f, waves.y() * 0.09f);

        auto at = [&](float offset)
        {
            auto blur = offset * (0.004f + length(waves) * 0.03f);
            return sample(mirrored, moved + float2(waves.x() * blur, blur)).xyz();
        };
        auto seen = at(0.f) * 0.34f + (at(-1.f) + at(1.f)) * 0.22f
                    + (at(-2.4f) + at(2.4f)) * 0.11f;

        auto grazing = 1.f - clamp(view.y(), 0.f, 1.f);
        auto mirror = 0.34f + 0.62f * pow(grazing, 3.f);

        auto highs = mood[Energy::high];
        auto colour = getPaletteColour(paletteColours, constant(0.7f));
        auto facet = max(waves.x() + waves.y(), 0.f);
        auto sparkle = pow(min(facet * 2.2f, 1.f), 5.f) * (0.02f + highs * 0.5f);
        auto sweep = getSweep(depth) * smoothstep(-0.5f, 0.f, depth);
        auto swept = sweep * (0.035f + facet * 0.35f);

        auto lit = seen * mirror + colour * (0.0025f + sparkle + swept);

        if (withoutSky)
        {
            // All of it, or the sky it mirrors would stand as a band at the horizon.
            auto ending = smoothstep(farthestWater * 0.3f, farthestWater, depth);
            setFragment(getFadedOut(lit, max(getFog(depth), ending)));
            return;
        }

        auto fog = getFog(depth) * 0.75f + smoothstep(20.f, 70.f, depth) * 0.25f;
        auto away =
            normalize(float3(view.x() * -1.f, constant(0.f), view.z() * -1.f));
        setFragment(float4(mix(lit, getHaze(away), fog), 1.f));
    }

    // The slopes of the surface. The water runs with its banks.
    Float2 getWaves(const Float& x, const Float& depth)
    {
        auto row = scroll - getDistance(max(depth, -3.9f));
        auto slopes = float2(constant(0.f), 0.f);

        for (auto frequency: {8, 20, 56})
        {
            auto cells = static_cast<float>(frequency) * 0.4f;
            auto drift = time * (frequency == 20 ? -0.16f : 0.11f);
            auto across = x + drift;
            auto rowStep = 0.3f * static_cast<float>(rowsPerNoiseCell)
                           / static_cast<float>(frequency);
            auto acrossStep = 0.3f / cells;

            auto rowsPerPixel = fwidth(row) / static_cast<float>(rowsPerNoiseCell)
                                * static_cast<float>(frequency);
            auto visible = 1.f - smoothstep(0.25f, 0.9f, rowsPerPixel);

            auto noiseAt = [&](const Float& atX, const Float& atRow)
            { return getGroundNoise(atX * 0.4f, atRow, frequency); };

            auto here = noiseAt(across, row);
            slopes = slopes
                     + float2(noiseAt(across + acrossStep, row) - here,
                              noiseAt(across, row + rowStep) - here)
                           * visible;
        }

        auto bass = mood[Energy::low];
        return slopes * (0.25f + bass * 0.5f) / (1.f + max(depth, 0.f) * 0.10f);
    }

    // Where it has faded out if there is no sky: about where the ground has.
    static constexpr auto farthestWater = 60.f;

    bool withoutSky;

    Uniform<Texture2D> mirrored;
    Uniform<Float4x4> viewProjection;
    Uniform<Float3> eye;
    Uniform<Float> width;
    Uniform<Float> height;
    Uniform<Float> scroll;
    Uniform<Float> time;

    EACP_SHADER(paletteColours,
                mood,
                onsets,
                thickness,
                mirrored,
                viewProjection,
                eye,
                width,
                height,
                scroll,
                time)
};

} // namespace ShaderVST::Terrain

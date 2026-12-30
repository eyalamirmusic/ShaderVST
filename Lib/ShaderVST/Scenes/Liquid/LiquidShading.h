#pragma once

#include "LiquidProgram.h"

#include <cmath>

namespace ShaderVST::Liquid
{

// The studio, the pool and the materials, in linear light.
struct ShadedProgram : LiquidProgram
{
    static constexpr auto refractionIndex = 1.36f;

    void reflectMembers(ShaderVisitor& visitor) override
    {
        LiquidProgram::reflectMembers(visitor);
        EACP_GPU_FIELDS(visitor,
                        paletteColours,
                        pool,
                        firstColour,
                        middleColour,
                        lastColour,
                        studioTurn,
                        waveStrength,
                        mirroring,
                        clearness,
                        inkiness,
                        milkiness)
    }

    void declareShading()
    {
        declareShape();
        declareNormal();
        declareColour();
        declareStudio();
        declareSurface();
        declareWorld();
    }

    // The palette, drifting through the body.
    void declareColour()
    {
        getBodyColour = function<Float3(Float3)>(
            "liquidColour",
            [&](Float3 position)
            {
                auto drift = getPhase(Motion::film);
                auto place =
                    0.46f
                    + sin(position.x() * 1.3f + position.y() * 0.9f + drift) * 0.32f
                    + sin(position.z() * 1.7f - position.y() * 1.4f - drift) * 0.18f;
                return getPaletteColour(paletteColours, place);
            });
    }

    // How much of a lamp of the given size a direction meets.
    static Float getSoftbox(const Float3& direction,
                            const std::array<float, 3>& facing,
                            float halfWidth,
                            float halfHeight,
                            float softness)
    {
        auto flat = std::sqrt(facing[0] * facing[0] + facing[2] * facing[2]);
        auto size = std::sqrt(flat * flat + facing[1] * facing[1]);
        auto x = facing[0] / size;
        auto y = facing[1] / size;
        auto z = facing[2] / size;
        auto level = flat / size;

        auto towards = direction.x() * x + direction.y() * y + direction.z() * z;
        auto nearer = max(towards, 0.02f);
        auto sideways =
            (direction.x() * (z / level) - direction.z() * (x / level)) / nearer;
        auto upwards = (direction.y() * level
                        - (direction.x() * x + direction.z() * z) * (y / level))
                       / nearer;

        auto isWithin = [&](const Float& offset, float halfSize)
        {
            return 1.f
                   - smoothstep(
                       halfSize - softness, halfSize + softness, abs(offset));
        };

        auto falloff = 0.72f + 0.28f * clamp(upwards / halfHeight, -1.f, 1.f);
        return isWithin(sideways, halfWidth) * isWithin(upwards, halfHeight)
               * falloff * smoothstep(0.02f, 0.2f, towards);
    }

    // The studio turns with the camera, so that every orbit is as well lit.
    Float3 getStudioDirection(const Float3& direction)
    {
        return float3(
            direction.x() * studioTurn.y() - direction.z() * studioTurn.x(),
            direction.y(),
            direction.x() * studioTurn.x() + direction.z() * studioTurn.y());
    }

    Float3 getLamps(const Float3& studioDirection)
    {
        auto low = getMotion(Motion::low);
        auto high = getMotion(Motion::high);

        auto softbox = [&](const std::array<float, 3>& facing,
                           float halfWidth,
                           float halfHeight,
                           float softness)
        {
            return getSoftbox(
                studioDirection, facing, halfWidth, halfHeight, softness);
        };

        auto key = softbox({-0.62f, 0.78f, 0.52f}, 0.46f, 0.30f, 0.03f);
        auto right = softbox({0.94f, 0.32f, 0.10f}, 0.16f, 0.85f, 0.035f);
        auto left = softbox({-0.90f, 0.22f, -0.42f}, 0.20f, 0.75f, 0.05f);
        auto top = softbox({0.22f, 0.80f, -0.66f}, 0.85f, 0.26f, 0.12f);

        return (0.75f + middleColour * 0.25f) * (key * 5.f)
               + lastColour * (right * (3.6f + high * 2.f))
               + firstColour * (left * (3.6f + low * 1.5f))
               + middleColour * (top * (1.6f + low * 1.6f));
    }

    // The lamps and the walls around the liquid, seen only in it.
    void declareStudio()
    {
        getStudio = function<Float3(Float3)>(
            "liquidStudio",
            [&](Float3 worldDirection)
            {
                auto direction = var(getStudioDirection(worldDirection));
                auto x = direction.get().x();
                auto y = direction.get().y();
                auto z = direction.get().z();
                auto lamps = getLamps(direction.get());

                auto walls = middleColour * (exp(abs(y) * -3.5f) * 0.34f)
                             + firstColour * (max(z * -1.f, 0.f) * 0.11f)
                             + lastColour * (max(x, 0.f) * 0.09f)
                             + middleColour * (max(y, 0.f) * 0.07f);

                return lamps + walls;
            });
    }

    // What the camera sees where there is no liquid.
    Float3 getBackdrop(const Float3& worldDirection)
    {
        auto direction = getStudioDirection(worldDirection);
        auto elevation = direction.y();
        auto facing = max(direction.z() * -1.f, 0.f);
        auto aside = direction.x() * direction.x();
        auto horizon = exp(abs(elevation + 0.02f) * -9.f) * exp(aside * -3.f);
        auto glow = facing * exp(aside * -5.5f - elevation * elevation * 9.f);
        auto low = getMotion(Motion::low);

        return middleColour * (0.0022f + horizon * 0.016f)
               + mix(firstColour, middleColour, 0.6f)
                     * (glow * (0.018f + low * 0.035f));
    }

    // The pool's height, then its slope along x and along z.
    void declareSurface()
    {
        getSurface = function<Float3(Float2)>(
            "liquidSurface",
            [&](Float2 place)
            {
                constexpr auto cells = static_cast<unsigned>(poolCells);
                constexpr auto sixth = 1.f / 6.f;

                auto centred = var((place + poolHalfSize) / poolCellSize - 0.5f);
                auto below = var(floor(centred.get()));
                auto within = var(centred.get() - below.get());
                auto t = within.get();
                auto rest = 1.f - t;

                auto weights = std::array<Float2, 4> {
                    rest * rest * rest * sixth,
                    (t * t * (t * 3.f - 6.f) + 4.f) * sixth,
                    (rest * rest * (rest * 3.f - 6.f) + 4.f) * sixth,
                    t * t * t * sixth};
                auto slopes = std::array<Float2, 4> {rest * rest * -0.5f,
                                                     t * (t * 1.5f - 2.f),
                                                     rest * (2.f - rest * 1.5f),
                                                     t * t * 0.5f};

                auto cellAt = [&](const Float& firstCell, std::size_t offset)
                {
                    constexpr auto lastCell = static_cast<float>(poolCells - 1);
                    auto index = firstCell + static_cast<float>(offset) - 1.f;
                    return toUInt(clamp(index, 0.f, lastCell) + 0.25f);
                };

                auto sum = float3(constant(0.f), 0.f, 0.f);

                for (auto y = std::size_t {0}; y < 4; ++y)
                {
                    auto firstOfRow = cellAt(below.get().y(), y) * cells;
                    auto row = float2(constant(0.f), 0.f);

                    for (auto x = std::size_t {0}; x < 4; ++x)
                        row = row
                              + float2(weights[x].x(), slopes[x].x())
                                    * pool.read2(firstOfRow
                                                 + cellAt(below.get().x(), x))
                                          .x();

                    sum = sum
                          + float3(row.x() * weights[y].y(),
                                   row.y() * weights[y].y(),
                                   row.x() * slopes[y].y());
                }

                auto isInside = 1.f
                                - smoothstep(poolHalfSize * 0.7f,
                                             poolHalfSize * 0.98f,
                                             length(place));
                auto perCell = 1.f / poolCellSize;
                return sum * float3(constant(1.f), perCell, perCell)
                       * (isInside * waveStrength);
            });
    }

    // The light the balls shed on a place in the pool, then how much of the sky they
    // hide from it.
    Float4 getContact(const Float3& place)
    {
        auto light = var(float3(constant(0.f), 0.f, 0.f));
        auto hidden = var(0.f);
        auto index = var(0u);

        auto addBall = [&]
        {
            auto ball = var(balls.read4(index.get()));
            auto towards = var(ball.get().xyz() - place);
            auto squared = dot(towards.get(), towards.get()) + 0.03f;
            auto radius = ball.get().w();
            auto share = var(radius * radius * max(towards.get().y(), 0.02f)
                             / (squared * sqrt(squared)));
            light = light.get() + getBodyColour(ball.get().xyz()) * share.get();
            hidden += share.get();
            index += 1u;
        };

        loop(index.get() < toUInt(ballCount), addBall);

        auto total = hidden.get();
        return float4(light.get() / (1.f + total * 0.6f), total / (total + 0.9f));
    }

    static Float getFresnel(const Float& facing, const Float& straightOn)
    {
        auto rest = 1.f - clamp(facing, 0.f, 1.f);
        auto squared = rest * rest;
        return straightOn + (1.f - straightOn) * squared * squared * rest;
    }

    // Light caught by the waves' slopes, through the palette from the middle outwards.
    Float3 getRings(const Float3& place, const Float3& surface)
    {
        auto steepness = dot(surface.yz(), surface.yz());
        auto caught = steepness / (steepness + 0.22f);
        auto low = getMotion(Motion::low);
        auto outwards = length(place.xz()) * 0.36f;
        return getPaletteColour(paletteColours, outwards)
               * (caught * (0.05f + low * 0.20f));
    }

    // Everything around the body, seen from a place on it: the studio and the pool.
    void declareWorld()
    {
        getWorld = function<Float3(Float3, Float3)>(
            "liquidWorld",
            [&](Float3 position, Float3 direction)
            {
                auto studio = [&] { returnEarly(getStudio(direction)); };
                ifThen(direction.y() > -0.03f, studio);

                auto down = min(direction.y(), -0.03f);
                auto distance = max((poolHeight - position.y()) / down, 0.f);
                auto place = var(position + direction * distance);
                auto surface =
                    var(getSurface(float2(place.get().x(), place.get().z())));
                auto normal = normalize(float3(surface.get().y() * -1.4f,
                                               constant(1.f),
                                               surface.get().z() * -1.4f));
                auto bounced = reflect(direction, normal);
                auto mirrored = normalize(
                    float3(bounced.x(), max(bounced.y(), 0.02f), bounced.z()));
                auto fresnel =
                    getFresnel(dot(normal, direction) * -1.f, constant(0.10f));

                auto ground = dot(place.get().xz(), place.get().xz());
                auto low = getMotion(Motion::low);
                auto lit = exp(ground * -0.9f) * (0.05f + low * 0.16f)
                           * (1.f + clamp(surface.get().x() * 9.f, -0.6f, 2.f));
                auto seen =
                    getStudio(mirrored) * fresnel + getBodyColour(place.get()) * lit;
                return seen + getRings(place.get(), surface.get()) * 0.8f;
            });
    }

    std::function<Float3(Float3)> getBodyColour;
    std::function<Float3(Float3)> getStudio;
    std::function<Float3(Float2)> getSurface;
    std::function<Float3(Float3, Float3)> getWorld;

    Uniform<InputBuffer> paletteColours;
    Uniform<InputBuffer> pool;
    Uniform<Float3> firstColour;
    Uniform<Float3> middleColour;
    Uniform<Float3> lastColour;

    // The sine and the cosine.
    Uniform<Float2> studioTurn;

    Uniform<Float> waveStrength;

    // The material: how much it reflects straight on, then how much of it is glass, ink
    // and pearl.
    Uniform<Float> mirroring;
    Uniform<Float> clearness;
    Uniform<Float> inkiness;
    Uniform<Float> milkiness;
};

// The liquid's light, then how many pixels the ray misses it by. Shades a little past
// the edge, for enlarging it.
struct BodyKernel final : ShadedProgram
{
    static constexpr auto shadedPast = 2.6f;

    explicit BodyKernel(bool withoutBackdropToUse)
        : withoutBackdrop(withoutBackdropToUse)
    {
        compile();
    }

    void reflectMembers(ShaderVisitor& visitor) override
    {
        ShadedProgram::reflectMembers(visitor);
        EACP_GPU_FIELDS(visitor, hits, target)

        if (withoutBackdrop)
        {
            EACP_GPU_FIELDS(visitor, opacity)
        }
    }

    void define() override
    {
        declareShading();
        declareBeyond();

        auto view = getView();
        auto cell = threadPosition();
        auto hit = var(load(hits, uint2(cell.x, cell.y), 0u));
        auto light = var(float3(constant(0.f), 0.f, 0.f));

        auto shadeBody = [&](Var<Float>* passing)
        {
            auto shade = [&]
            {
                auto position = var(view.eye + view.ray * hit.get().x());
                light = clamp(getBody(position.get(), view.ray, passing), 0.f, 24.f);
            };

            ifThen(hit.get().y() < shadedPast, shade);
        };

        if (withoutBackdrop)
        {
            auto passing = var(0.f);
            shadeBody(&passing);
            auto hidden = 1.f - passing.get();
            write(opacity, cell.x, cell.y, float4(hidden, hidden, hidden, 1.f));
        }
        else
        {
            shadeBody(nullptr);
        }

        write(target, cell.x, cell.y, float4(light.get(), min(hit.get().y(), 8.f)));
    }

    // What the glass shows of the world beyond it. Without a backdrop only the lamps
    // are left, as sparks in it: the pool and the walls make way for what is really
    // behind it.
    void declareBeyond()
    {
        if (!withoutBackdrop)
        {
            getBeyond = getWorld;
            return;
        }

        auto getLampsAlong = function<Float3(Float3)>(
            "liquidLamps",
            [&](Float3 direction)
            { return getLamps(var(getStudioDirection(direction)).get()); });
        getBeyond = [getLampsAlong](const Float3&, const Float3& direction)
        { return getLampsAlong(direction); };
    }

    // Light, and the share of what is behind the glass that passes through it.
    struct GlassLook
    {
        Float3 light;
        Float passing;
    };

    // Colours that change with the angle, as on oil or a shell.
    Float3 getFilm(const Float3& position, const Float3& normal, const Float& facing)
    {
        auto drift = getPhase(Motion::film);
        auto thickness =
            1.15f + normal.y() * 0.55f
            + sin(position.x() * 2.3f + position.z() * 1.9f + drift) * 0.28f
            + sin(position.y() * 3.1f - position.x() * 1.1f - drift) * 0.22f;
        auto turns = thickness * (0.45f + facing * 0.55f);
        return getPaletteColour(paletteColours, 0.5f + 0.5f * cos(turns * 7.5f));
    }

    static Float getGlint(const Float3& reflected, const std::array<float, 3>& lamp)
    {
        auto size =
            std::sqrt(lamp[0] * lamp[0] + lamp[1] * lamp[1] + lamp[2] * lamp[2]);
        auto towards = reflected.x() * (lamp[0] / size)
                       + reflected.y() * (lamp[1] / size)
                       + reflected.z() * (lamp[2] / size);
        return exp((towards - 1.f) * 900.f);
    }

    // What a shiny body mirrors: the world, or the body itself.
    Float3 getMirrored(const Float3& position,
                       const Float3& normal,
                       const Float3& direction)
    {
        constexpr auto steps = 32u;
        constexpr auto farthest = 2.2f;

        auto from = var(position + normal * 0.03f);
        auto travelled = var(0.03f);
        auto away = var(1.f);
        auto step = var(0u);

        auto march = [&]
        {
            away = getDistance(from.get() + direction * travelled.get());
            ifThen(away.get() < 0.004f, [&] { breakLoop(); });
            travelled += max(away.get() * 0.95f, 0.012f);
            step += 1u;
        };

        loop(step.get() < steps && travelled.get() < farthest, march);

        auto seenFrom = var(from.get());
        auto seenAlong = var(direction);
        auto filter = var(float3(constant(1.f), 1.f, 1.f));

        auto bounce = [&]
        {
            auto place = from.get() + direction * travelled.get();
            auto second = var(getNormal(place));
            auto facing = dot(second.get(), direction) * -1.f;
            auto strength = getFresnel(facing, max(mirroring, 0.12f));
            filter = mix(float3(constant(1.f), 1.f, 1.f), getBodyColour(place), 0.5f)
                     * strength;
            seenFrom = place;
            seenAlong = normalize(reflect(direction, second.get()));
        };

        ifThen(away.get() < 0.02f, bounce);
        return getWorld(seenFrom.get(), seenAlong.get()) * filter.get();
    }

    // Light through the body, coloured by how far it went.
    GlassLook getTransmitted(const Float3& position,
                             const Float3& normal,
                             const Float3& ray)
    {
        constexpr auto steps = 14u;
        constexpr auto dispersion = 0.035f;

        auto inward = var(refract(ray, normal, 1.f / refractionIndex));
        auto entry = var(position - normal * 0.015f);
        auto depth = var(0.02f);
        auto step = var(0u);

        auto traverse = [&]
        {
            auto beneath =
                var(getDistance(entry.get() + inward.get() * depth.get()) * -1.f);
            ifThen(beneath.get() < 0.002f,
                   [&]
                   {
                       depth += beneath.get();
                       breakLoop();
                   });
            depth += max(beneath.get(), 0.012f);
            step += 1u;
        };

        loop(step.get() < steps, traverse);

        auto exit = var(entry.get() + inward.get() * depth.get());
        auto back = var(getNormal(exit.get()) * -1.f);

        auto leave = [&](float index)
        {
            auto leaving = var(refract(inward.get(), back.get(), index));
            auto isTrapped = dot(leaving.get(), leaving.get()) < 0.01f;
            return select(
                isTrapped, reflect(inward.get(), back.get()), leaving.get());
        };

        auto longest =
            var(getBeyond(exit.get(), leave(refractionIndex - dispersion)));
        auto shortest =
            var(getBeyond(exit.get(), leave(refractionIndex + dispersion)));
        auto behind = float3(longest.get().x(),
                             (longest.get().y() + shortest.get().y()) * 0.5f,
                             shortest.get().z());

        auto colour =
            var(getBodyColour(position + inward.get() * (depth.get() * 0.5f)));
        auto brightest =
            max(max(colour.get().x(), colour.get().y()), colour.get().z());
        auto absorbed = 1.12f - colour.get() / max(brightest, 0.05f);
        auto tint = exp(absorbed * (depth.get() * -1.8f));
        auto low = getMotion(Motion::low);
        auto within = colour.get()
                      * ((1.f - exp(depth.get() * -1.1f)) * (0.05f + low * 0.28f));

        return {behind * tint + within, (tint.x() + tint.y() + tint.z()) / 3.f};
    }

    // Passing gets the share of what is behind the body that passes through it. Null
    // with a backdrop, as compilers warn of a variable that is never read.
    Float3 getBody(const Float3& position, const Float3& ray, Var<Float>* passing)
    {
        constexpr auto ripples =
            std::array<Wave, numShimmers> {{{17.f, 11.f, -14.f, 0.0021f},
                                            {-13.f, 19.f, 12.f, 0.0019f},
                                            {15.f, -16.f, 21.f, 0.0015f}}};

        auto high = getMotion(Motion::high);
        auto low = getMotion(Motion::low);
        auto shimmer = getWaveSlope(position, ripples, Motion::shimmers);
        auto smooth = var(getNormal(position));
        auto normal = var(normalize(smooth.get() + shimmer * (high * 1.9f)));
        auto facing = var(max(dot(normal.get(), ray) * -1.f, 0.f));

        auto mirrored = var(normalize(reflect(ray, normal.get())));
        auto reflected = var(getMirrored(position, smooth.get(), mirrored.get()));
        auto fresnel = var(getFresnel(facing.get(), mirroring));
        auto colour = var(getBodyColour(position));
        auto film = var(getFilm(position, normal.get(), facing.get()));
        // Near enough for getDistance() not to skip the waves.
        constexpr auto probe = 0.12f;
        auto open = var(
            clamp(getDistance(position + smooth.get() * probe) / probe, 0.25f, 1.f));

        auto beneath = var(float3(constant(0.f), 0.f, 0.f));

        auto addGlass = [&]
        {
            auto through = getTransmitted(position, normal.get(), ray);
            beneath = through.light * clearness;

            if (passing != nullptr)
                *passing = through.passing * clearness * (1.f - fresnel.get());
        };

        auto addInk = [&]
        {
            auto rim = 1.f - facing.get();
            auto sheen = film.get() * (rim * rim * (0.16f + low * 0.55f));
            beneath = beneath.get()
                      + (sheen + colour.get() * (0.006f + low * 0.03f))
                            * (open.get() * inkiness);
        };

        auto addPearl = [&]
        {
            auto studio = getStudioDirection(normal.get());
            auto fromKey = clamp(
                dot(studio, normalize(float3(constant(-0.62f), 0.78f, 0.52f))) * 0.6f
                    + 0.4f,
                0.f,
                1.f);
            auto fromRight = clamp(studio.x() * 0.6f + 0.25f, 0.f, 1.f);
            auto fromLeft = clamp(studio.x() * -0.7f + 0.1f, 0.f, 1.f);
            auto fromPool = clamp(studio.y() * -0.6f + 0.2f, 0.f, 1.f);

            auto light = (0.8f + middleColour * 0.2f) * (fromKey * fromKey * 0.55f)
                         + lastColour * (fromRight * 0.16f)
                         + firstColour * (fromLeft * 0.20f)
                         + colour.get() * (fromPool * (0.05f + low * 0.35f));
            auto nacre = mix(colour.get(), film.get(), 0.55f);
            auto albedo = mix(float3(constant(0.86f), 0.86f, 0.86f), nacre, 0.62f);
            beneath = beneath.get() + light * albedo * (open.get() * milkiness);
        };

        ifThen(clearness > 0.002f, addGlass);
        ifThen(inkiness > 0.002f, addInk);
        ifThen(milkiness > 0.002f, addPearl);

        auto coating = mix(float3(constant(1.f), 1.f, 1.f),
                           film.get() * 1.35f,
                           0.30f + inkiness * 0.25f);
        auto metal = mix(coating, colour.get() * 1.3f, mirroring * 0.42f);
        auto shine = reflected.get() * metal * (fresnel.get() + 0.03f)
                     * (0.55f + open.get() * 0.45f);

        auto studioMirrored = var(getStudioDirection(mirrored.get()));
        auto glint = getGlint(studioMirrored.get(), {-0.35f, 0.80f, 0.75f});
        auto second = getGlint(studioMirrored.get(), {0.80f, 0.55f, 0.55f});

        return beneath.get() * (1.f - fresnel.get()) + shine
               + (0.7f + middleColour * 0.3f) * (glint * (7.f + high * 6.f))
               + lastColour * (second * (5.f + high * 6.f));
    }

    bool withoutBackdrop;
    std::function<Float3(Float3, Float3)> getBeyond;

    Uniform<Texture2D> hits;
    Uniform<WritableTexture2D> target;

    // How much the body hides of what is behind it. Only written without a backdrop.
    Uniform<WritableTexture2D> opacity;
};

// The pool, the backdrop and the glow in the air, wherever the body does not hide them.
struct BackgroundKernel final : ShadedProgram
{
    BackgroundKernel() { compile(); }

    void reflectMembers(ShaderVisitor& visitor) override
    {
        ShadedProgram::reflectMembers(visitor);
        EACP_GPU_FIELDS(visitor, body, target)
    }

    void define() override
    {
        declareShading();

        auto view = getView();
        auto cell = threadPosition();
        auto light = var(float3(constant(0.f), 0.f, 0.f));

        auto missedAt = [&](float x, float y)
        {
            auto column = clamp(toFloat(cell.x) + x, 0.f, width - 1.f);
            auto row = clamp(toFloat(cell.y) + y, 0.f, height - 1.f);
            return load(body, uint2(toUInt(column + 0.25f), toUInt(row + 0.25f)), 0u)
                .w();
        };

        auto missed = max(max(missedAt(-2.f, 0.f), missedAt(2.f, 0.f)),
                          max(missedAt(0.f, -2.f), missedAt(0.f, 2.f)));

        auto shade = [&]
        {
            light = getBackdrop(view.ray);
            ifThen(view.toPool < 40.f,
                   [&]
                   {
                       light = getPool(
                           view.eye + view.ray * view.toPool, view.ray, view.toPool);
                   });
            light = light.get() + getHalo(view.eye, view.ray, view.toPool);
        };

        ifThen(missed > 0.f, shade);
        write(target, cell.x, cell.y, float4(clamp(light.get(), 0.f, 24.f), 1.f));
    }

    Float3 getHalo(const Float3& eye, const Float3& ray, const Float& farthest)
    {
        auto sum = var(float4(constant(0.f), 0.f, 0.f, 0.f));
        auto index = var(0u);

        auto addBall = [&]
        {
            auto ball = var(balls.read4(index.get()));
            auto towards = ball.get().xyz() - eye;
            auto along = clamp(dot(towards, ray), 0.f, farthest);
            auto away = max(length(towards - ray * along) - ball.get().w(), 0.f);
            auto strength =
                exp(away * -5.5f) * smoothstep(0.f, 0.2f, ball.get().w());
            sum = sum.get() + float4(ball.get().xyz() * strength, strength);
            index += 1u;
        };

        loop(index.get() < toUInt(ballCount), addBall);

        auto strength = sum.get().w() / (1.f + sum.get().w());
        auto source = sum.get().xyz() / max(sum.get().w(), 0.0001f);
        auto low = getMotion(Motion::low);
        return getBodyColour(source) * (strength * (0.010f + low * 0.075f));
    }

    Float3 getPool(const Float3& flat, const Float3& ray, const Float& distance)
    {
        constexpr auto steps = 48u;
        constexpr auto swell =
            std::array<Wave, numShimmers> {{{2.1f, 0.f, 3.3f, 0.0110f},
                                            {-4.9f, 0.f, 3.6f, 0.0055f},
                                            {8.7f, 0.f, 6.9f, 0.0022f}}};

        auto shift = getSurface(flat.xz()).x() / min(ray.y(), -0.12f);
        auto place = var(flat + ray * shift);
        auto ground = place.get().xz();
        auto surface = var(getSurface(ground));
        auto drifting = getWaveSlope(place.get(), swell, Motion::shimmers)
                        * min(waveStrength, 1.4f);
        auto calming = exp(distance * -0.10f);
        auto slopeX = (surface.get().y() * 1.5f + drifting.x()) * calming;
        auto slopeZ = (surface.get().z() * 1.5f + drifting.z()) * calming;
        auto normal =
            var(normalize(float3(slopeX * -1.f, constant(1.f), slopeZ * -1.f)));

        auto bounced = reflect(ray, normal.get());
        auto mirrored = var(
            normalize(float3(bounced.x(), max(bounced.y(), 0.01f), bounced.z())));
        auto fresnel = getFresnel(dot(normal.get(), ray) * -1.f, constant(0.15f));

        auto along = max(dot(place.get(), mirrored.get()) * -1.f, 0.f);
        auto closest = place.get() + mirrored.get() * along;
        auto chord = boundingRadius * boundingRadius - dot(closest, closest);
        auto halfChord = sqrt(max(chord, 0.f));
        auto travelled = var(max(along - halfChord, 0.02f));
        auto end = along + halfChord;
        auto nearest = var(1000.f);
        auto nearestTravelled = var(0.f);
        auto step = var(0u);

        auto march = [&]
        {
            auto away =
                var(getDistance(place.get() + mirrored.get() * travelled.get()));
            ifThen(away.get() < nearest.get(),
                   [&]
                   {
                       nearest = away.get();
                       nearestTravelled = travelled.get();
                   });
            ifThen(away.get() < distance * getPixelAngle() * 0.2f,
                   [&] { breakLoop(); });
            travelled += max(away.get() * 0.9f, distance * getPixelAngle() * 0.5f);
            step += 1u;
        };

        ifThen(chord > 0.f,
               [&] { loop(step.get() < steps && travelled.get() < end, march); });

        auto overhead = smoothstep(0.32f, 0.70f, ray.y() * -1.f);
        auto image = var(getReflectedTubes(mirrored.get(), 1.f - overhead * 0.75f));
        auto pixel = (distance + nearestTravelled.get()) * getPixelAngle();
        auto shown = var(1.f - smoothstep(0.3f, 1.5f, nearest.get() / pixel));

        ifThen(shown.get() > 0.001f,
               [&]
               {
                   auto hit = place.get() + mirrored.get() * nearestTravelled.get();
                   auto reflection = getDistantBody(hit, mirrored.get());
                   image = mix(image.get(), reflection, shown.get());
               });

        auto contact = var(getContact(place.get()));
        auto low = getMotion(Motion::low);
        auto kick = getMotion(Motion::kick);
        auto gathered = clamp(surface.get().x() * 9.f, -0.6f, 2.f);
        auto lit = (0.030f + low * 0.16f + kick * 0.07f) * (1.f + gathered);
        auto depths = contact.get().xyz() * lit + middleColour * 0.0025f
                      + getRings(place.get(), surface.get());

        auto open = mix(1.f - contact.get().w() * 0.75f, 1.f, shown.get());
        auto surfaceLight =
            image.get() * (fresnel * 2.2f * open) + depths * (1.f - fresnel);
        auto haze = 1.f - exp(distance * distance * -0.006f);
        return mix(surfaceLight, getBackdrop(ray), haze);
    }

    // Thin tubes above most of what flat water mirrors: ripples draw them as lines.
    Float3 getReflectedTubes(const Float3& worldDirection, const Float& brightness)
    {
        auto direction = getStudioDirection(worldDirection);

        auto tubeAt = [&](float elevation, float thickness)
        {
            auto away = (direction.y() - elevation) / thickness;
            return exp(away * away * -1.f);
        };

        auto behind = smoothstep(0.1f, 0.5f, direction.z() * -1.f);
        auto place = clamp(direction.x() * 0.9f + 0.45f, 0.f, 1.f);
        auto tubes = tubeAt(0.36f, 0.022f) * 0.22f + tubeAt(0.60f, 0.018f) * 2.4f
                     + tubeAt(0.71f, 0.026f) * 7.f;
        return getBackdrop(worldDirection) * 1.6f
               + getPaletteColour(paletteColours, place)
                     * (tubes * behind * brightness);
    }

    // The body as the pool mirrors it.
    Float3 getDistantBody(const Float3& position, const Float3& ray)
    {
        auto normal = var(getNormal(position));
        auto facing = max(dot(normal.get(), ray) * -1.f, 0.f);
        auto fresnel = getFresnel(facing, mirroring);
        auto colour = var(getBodyColour(position));
        auto low = getMotion(Motion::low);

        auto through = getStudio(normalize(ray - normal.get() * 0.35f));
        auto upwards = normal.get().y() * 0.5f + 0.5f;
        auto beneath = through * colour.get() * (clearness * 0.5f)
                       + colour.get()
                             * (milkiness * (0.08f + upwards * 0.30f)
                                + facing * (0.02f + low * 0.18f));
        auto tint = mix(float3(constant(1.f), 1.f, 1.f), colour.get(), 0.35f);

        return beneath * (1.f - fresnel)
               + getStudio(reflect(ray, normal.get())) * tint * fresnel;
    }

    Uniform<Texture2D> body;
    Uniform<WritableTexture2D> target;
};

} // namespace ShaderVST::Liquid

#pragma once

#include "InkSimulation.h"

#include <ShaderVST/Render/ShaderHelpers.h>

namespace ShaderVST::Ink
{
using namespace eacp::GPU;

inline constexpr auto linearClamp =
    TextureSampling {TextureFilter::Linear, TextureAddressMode::Clamp};

inline constexpr auto fastestFlow = 3.f;

inline Float getBell(const Float& distance, const Float& width)
{
    auto scaled = distance / width;
    return exp(scaled * scaled * -1.f);
}

inline Float getBell(const Float& distance, float width)
{
    auto scaled = distance * (1.f / width);
    return exp(scaled * scaled * -1.f);
}

inline Float2 getDirection(const Float2& vector)
{
    return vector / (length(vector) + 1.0e-5f);
}

inline Float2 getTurned(const Float2& vector)
{
    return float2(vector.y() * -1.f, vector.x());
}

// Catmull-Rom without its corners, held within the four nearest texels so that it
// neither rings nor grows.
inline Float4 sampleSharply(const Texture2D& texture, const Float2& position)
{
    auto size = toFloat(dimensions(texture));
    auto texel = position * size;
    auto centre = floor(texel - 0.5f) + 0.5f;
    auto f = texel - centre;

    auto first = f * (f * (1.f - f * 0.5f) - 0.5f);
    auto second = f * f * (f * 1.5f - 2.5f) + 1.f;
    auto third = f * (f * (2.f - f * 1.5f) + 0.5f);
    auto last = f * f * (f * 0.5f - 0.5f);
    auto middle = second + third;

    auto before = (centre - 1.f) / size;
    auto within = (centre + third / middle) / size;
    auto after = (centre + 2.f) / size;

    auto at = [&](const Float& x, const Float& y)
    { return sampleLevel(texture, float2(x, y), 0.f); };

    auto below = middle.x() * first.y();
    auto left = first.x() * middle.y();
    auto inner = middle.x() * middle.y();
    auto right = last.x() * middle.y();
    auto above = middle.x() * last.y();

    auto sum = at(within.x(), before.y()) * below + at(before.x(), within.y()) * left
               + at(within.x(), within.y()) * inner
               + at(after.x(), within.y()) * right
               + at(within.x(), after.y()) * above;
    auto sharp = sum / (below + left + inner + right + above);

    auto low = centre / size;
    auto high = (centre + 1.f) / size;
    auto a = at(low.x(), low.y());
    auto b = at(high.x(), low.y());
    auto c = at(low.x(), high.y());
    auto d = at(high.x(), high.y());

    return clamp(sharp, min(min(a, b), min(c, d)), max(max(a, b), max(c, d)));
}

struct FlowKernel : ComputeProgram
{
    Float2 getCell() { return toFloat(threadId2()); }

    // From 0 to 1 over the whole fluid.
    Float2 getPosition() { return (getCell() + 0.5f) / size; }

    void store(const Float4& value)
    {
        auto p = threadPosition();
        write(target, p.x, p.y, value);
    }

    // Velocities are kept on the sides of the cells: x on the left one and y on the
    // lower one.
    static Float2 sampleVelocity(const Texture2D& texture, const Float2& position)
    {
        auto half = 0.5f / toFloat(dimensions(texture));
        return float2(
            sampleLevel(texture, position + float2(half.x(), 0.f), 0.f).x(),
            sampleLevel(texture, position + float2(0.f, half.y()), 0.f).y());
    }

    // Where the fluid at a position was one step ago.
    Float2 getOrigin(const Texture2D& texture, const Float2& position)
    {
        auto here = sampleVelocity(texture, position);
        auto halfway = position - here / extent * (stepSeconds * 0.5f);
        return position - sampleVelocity(texture, halfway) / extent * stepSeconds;
    }

    Uniform<WritableTexture2D> target;

    // Of the target, in texels.
    Uniform<Float2> size;

    // Of the whole fluid, in heights of the view.
    Uniform<Float2> extent;
};

// What the sound does at a place.
struct SoundKernel : FlowKernel
{
    explicit SoundKernel(const Analyzer& analyzer)
        : numBands(analyzer.getOptions().numBands)
    {
        levels = analyzer.getLevels();
        energies = analyzer.getEnergies();
        onsets = analyzer.getOnsets();
    }

    struct Nozzle
    {
        // Across the row of jets.
        Float distance;

        // Along it, from 0 to 1, which is also the frequency.
        Float along;
        Float inside;
        Float2 direction;
    };

    Float2 getPlace() { return (getPosition() - 0.5f) * extent; }

    Nozzle getLine(const Float2& place)
    {
        auto width = view.x() * 0.90f;
        auto along = place.x() / width + 0.5f;
        auto baseline = sin(place.x() * 3.1f + time * 0.37f) * 0.025f - 0.36f;
        auto lean = sin(along * 8.f + time * 0.43f) * 0.40f;

        return {place.y() - baseline,
                clamp(along, 0.f, 1.f),
                smoothstep(-0.01f, 0.02f, along)
                    * (1.f - smoothstep(0.98f, 1.01f, along)),
                getDirection(float2(lean, 1.f))};
    }

    Nozzle getRing(const Float2& place)
    {
        auto scaled = place / ring;
        auto outwards = getDirection(scaled);
        auto distance = (length(scaled) - 1.f) * min(ring.x(), ring.y());
        auto angle = acos(clamp(outwards.y() * -1.f, -0.9999f, 0.9999f));
        auto lean = sin(angle * 3.f + time * 0.31f) * 0.55f;

        return {distance,
                angle * 0.31830989f,
                smoothstep(0.f, 0.4f, length(scaled)),
                getDirection(outwards + getTurned(outwards) * lean)};
    }

    Nozzle getCorners(const Float2& place)
    {
        auto side = float2(select(place.x() < 0.f, -1.f, 1.f),
                           select(place.y() < 0.f, -1.f, 1.f));
        auto fromCorner = view * 0.5f - place * side;
        auto radius = unit * 0.17f;
        auto inwards = getDirection(fromCorner);
        auto turn = atan2(max(fromCorner.y(), 1.0e-4f), max(fromCorner.x(), 1.0e-4f))
                    * 0.63661977f;
        auto along = clamp(turn, 0.f, 1.f);
        auto lean =
            sin(along * 5.f + time * 0.4f + side.x() + side.y() * 2.f) * 0.5f;
        auto bent = getDirection(inwards + getTurned(inwards) * lean);

        return {length(fromCorner) - radius,
                select(side.x() * side.y() > 0.f, along, 1.f - along),
                smoothstep(0.f, 0.04f, min(fromCorner.x(), fromCorner.y())),
                bent * side * -1.f};
    }

    Nozzle getNozzle(const Float2& place)
    {
        auto line = getLine(place);
        auto round = getRing(place);
        auto corners = getCorners(place);
        auto isLine = layout < 0.5f;
        auto isRing = layout < 1.5f;

        auto pick = [&](const auto& first, const auto& second, const auto& third)
        { return select(isLine, first, select(isRing, second, third)); };

        return {pick(line.distance, round.distance, corners.distance),
                pick(line.along, round.along, corners.along),
                pick(line.inside, round.inside, corners.inside),
                pick(line.direction, round.direction, corners.direction)};
    }

    // Separate jets rather than a sheet, each as loud as its band.
    Float getJets(const Nozzle& nozzle)
    {
        auto wander = sin(time * 0.23f + nozzle.along * 11.f) * 0.7f;
        auto wave = cos(nozzle.along * numJets * 6.2831853f + wander) * 0.5f + 0.5f;
        return wave * wave * wave * nozzle.inside;
    }

    Float getLoudness(const Float& frequency)
    {
        auto level = sampleBandsSmoothly(levels, frequency, numBands);
        auto loud = clamp((level - 0.18f) * 1.45f, 0.f, 1.2f);
        return loud * loud;
    }

    Float getEnergy(unsigned index)
    {
        auto energy = clamp(energies[index] * 1.5f, 0.f, 1.2f);
        return energy * energy;
    }

    Float getKick() { return clamp(onsets[Analyzer::onsetPulse], 0.f, 1.f); }

    Float2 getBurstCentre()
    {
        return view * 0.5f
               * float2(sin(time * 0.29f) * 0.16f, sin(time * 0.41f + 1.f) * 0.14f);
    }

    // Uneven around the burst, so that it throws out plumes rather than a disc.
    Float getLobes(const Float2& fromCentre)
    {
        auto around = getDirection(fromCentre) * 1.7f;
        auto noise = getNoise(float2(around.x() + time * 0.83f, around.y() + 7.f));
        return smoothstep(0.35f, 0.75f, noise);
    }

    int numBands;

    Uniform<InputBuffer> levels;
    Uniform<InputBuffer> energies;
    Uniform<InputBuffer> onsets;
    Uniform<Float> layout;
    Uniform<Float> numJets;
    Uniform<Float> time;

    // The view's width and height, and the radii of the ring.
    Uniform<Float2> view;
    Uniform<Float2> ring;

    // The view's shorter side, up to 1.
    Uniform<Float> unit;
};

struct StartDyeKernel final : FlowKernel
{
    StartDyeKernel() { compile(); }

    void define() override
    {
        auto place = (getPosition() - 0.5f) * extent;
        auto warp = getFractalNoise(place * 2.3f + 3.f, 3);
        auto ribbon = getNoise(float2(place.x() * 1.6f + warp * 3.f,
                                      place.y() * 2.6f - warp * 4.f + 9.f));
        auto density = smoothstep(0.52f, 0.95f, ribbon) * 0.8f;
        auto colour = clamp(place.x() / extent.x() + 0.5f, 0.f, 1.f);
        store(float4(density, density * colour, 0.f, 1.f));
    }

    EACP_SHADER(target, size, extent)
};

struct ClearKernel final : FlowKernel
{
    ClearKernel() { compile(); }

    void define() override { store(float4(getCell() * 0.f, 0.f, 0.f)); }

    EACP_SHADER(target, size, extent)
};

struct AdvectVelocityKernel final : FlowKernel
{
    AdvectVelocityKernel()
    {
        velocity.sampling = linearClamp;
        compile();
    }

    void define() override
    {
        auto half = 0.5f / size;
        auto here = getPosition();
        auto toLeft = float2(half.x(), 0.f);
        auto toBelow = float2(0.f, half.y());

        auto x = getMoved(getOrigin(velocity, here - toLeft) + toLeft);
        auto y = getMoved(getOrigin(velocity, here - toBelow) + toBelow);

        auto fromEdge = min(here, 1.f - here);
        auto kept = smoothstep(0.f, 0.02f, min(fromEdge.x(), fromEdge.y()));
        auto moved = float2(x.x(), y.y()) * kept * drag;
        store(float4(moved, 0.f, 1.f));
    }

    Float4 getMoved(const Float2& at)
    {
        auto sharp = sampleSharply(velocity, at);
        auto step = 1.5f / size;
        auto smooth =
            (sampleLevel(velocity, at + float2(step.x(), step.y()), 0.f)
             + sampleLevel(velocity, at + float2(step.x(), step.y() * -1.f), 0.f)
             + sampleLevel(velocity, at + float2(step.x() * -1.f, step.y()), 0.f)
             + sampleLevel(velocity, at - step, 0.f))
            * 0.25f;
        return mix(sharp, smooth, softness * 0.5f);
    }

    Uniform<Texture2D> velocity;
    Uniform<Float> drag;
    Uniform<Float> softness;

    EACP_SHADER(target, size, extent, velocity, drag, softness)
};

struct CurlKernel final : FlowKernel
{
    CurlKernel()
    {
        velocity.sampling = linearClamp;
        compile();
    }

    // At the lower left corner of the cell, in turns of a cell.
    void define() override
    {
        auto at = [&](float x, float y)
        {
            return sampleLevel(
                velocity, getPosition() + float2(x / size.x(), y / size.y()), 0.f);
        };

        auto here = at(0.f, 0.f);
        auto curl = here.y() - at(-1.f, 0.f).y() - here.x() + at(0.f, -1.f).x();
        store(float4(curl, 0.f, 0.f, 1.f));
    }

    Uniform<Texture2D> velocity;

    EACP_SHADER(target, size, extent, velocity)
};

struct ForceKernel final : SoundKernel
{
    explicit ForceKernel(const Analyzer& analyzer)
        : SoundKernel(analyzer)
    {
        velocity.sampling = linearClamp;
        curl.sampling = linearClamp;
        compile();
    }

    void define() override
    {
        auto place = getPlace();
        auto before = sampleLevel(velocity, getPosition(), 0.f).xy();

        auto push = getJetPush(place) + getKickPush(place) + getSwirlPush(place)
                    + getFinePush(place);
        auto after =
            before
            + (push * force + getDrift(place) + getConfinement()) * stepSeconds;

        auto speed = length(after);
        auto limited = after * (min(speed, fastestFlow) / (speed + 1.0e-5f));
        store(float4(limited, 0.f, 1.f));
    }

    Float2 getJetPush(const Float2& place)
    {
        auto nozzle = getNozzle(place);
        auto strength = getJets(nozzle) * getBell(nozzle.distance, 0.03f)
                        * getLoudness(nozzle.along);
        return nozzle.direction * strength * (20.f * unit);
    }

    Float2 getKickPush(const Float2& place)
    {
        auto from = (place - getBurstCentre()) / unit;
        auto reach = getBell(length(from), 0.13f) * getLobes(from);
        return from * (reach * getKick() * 95.f * unit);
    }

    Float2 getSwirlPush(const Float2& place)
    {
        auto push = place * 0.f;

        for (auto index = 0; index < 3; ++index)
        {
            auto turn = static_cast<float>(index) * 2.1f;
            auto centre = view
                          * float2(cos(time * 0.21f + turn) * 0.27f,
                                   sin(time * 0.26f + turn * 1.3f) * 0.24f);
            auto from = (place - centre) / unit;
            auto spin = index == 1 ? -1.f : 1.f;
            push = push + getTurned(from) * (getBell(length(from), 0.17f) * spin);
        }

        return push * (getEnergy(Energy::mid) * (swirl * 1.8f + 0.1f) * 3.f * unit);
    }

    Float2 getFinePush(const Float2& place)
    {
        auto angle =
            getNoise(float3(place.x() * 17.f, place.y() * 17.f, time * 1.7f)) * 15.f;
        return float2(cos(angle), sin(angle)) * (getEnergy(Energy::high) * 0.9f);
    }

    Float2 getDrift(const Float2& place)
    {
        auto angle =
            getNoise(float3(place.x() * 2.2f, place.y() * 2.2f, time * 0.13f))
            * 14.f;
        return float2(cos(angle), sin(angle)) * 0.20f;
    }

    // Puts back the small vortices that the grid smooths away.
    Float2 getConfinement()
    {
        auto at = [&](float x, float y)
        {
            return sampleLevel(
                       curl, getPosition() + float2(x / size.x(), y / size.y()), 0.f)
                .x();
        };

        auto slope = float2(abs(at(1.5f, 0.5f)) - abs(at(-0.5f, 0.5f)),
                            abs(at(0.5f, 1.5f)) - abs(at(0.5f, -0.5f)));
        auto uphill = slope / (length(slope) + 1.0e-4f);
        auto turning = at(0.5f, 0.5f);
        return getTurned(uphill) * (turning * swirl * -9.f);
    }

    Uniform<Texture2D> velocity;
    Uniform<Texture2D> curl;
    Uniform<Float> force;
    Uniform<Float> swirl;

    EACP_SHADER(target,
                size,
                extent,
                levels,
                energies,
                onsets,
                layout,
                numJets,
                time,
                view,
                ring,
                unit,
                velocity,
                curl,
                force,
                swirl)
};

struct DivergenceKernel final : SoundKernel
{
    explicit DivergenceKernel(const Analyzer& analyzer)
        : SoundKernel(analyzer)
    {
        velocity.sampling = linearClamp;
        compile();
    }

    void define() override
    {
        auto at = [&](float x, float y)
        {
            return sampleLevel(
                velocity, getPosition() + float2(x / size.x(), y / size.y()), 0.f);
        };

        auto here = at(0.f, 0.f);
        auto leaving = at(1.f, 0.f).x() - here.x() + at(0.f, 1.f).y() - here.y();

        // A kick lets fluid in at the centre, which pushes everything else outwards.
        auto from = (getPlace() - getBurstCentre()) / unit;
        auto swell = getBell(length(from), 0.09f) * getKick() * force * 11.f;
        store(float4(leaving - swell * extent.y() / size.y(), 0.f, 0.f, 1.f));
    }

    Uniform<Texture2D> velocity;
    Uniform<Float> force;

    EACP_SHADER(target,
                size,
                extent,
                levels,
                energies,
                onsets,
                layout,
                numJets,
                time,
                view,
                ring,
                unit,
                velocity,
                force)
};

// One colour of a checkerboard at a time, in place: every neighbour of a cell is of the
// other colour. Outside the fluid the pressure is 0.
struct PressureKernel final : ComputeProgram
{
    PressureKernel() { compile(); }

    void define() override
    {
        auto p = threadPosition();
        auto x = toInt(p.x * 2u + (p.y + parity) % 2u);
        auto y = toInt(p.y);
        auto lastColumn = columns - 1;
        auto lastRow = rows - 1;

        auto at = [&](const Int& column, const Int& row)
        { return load(pressure, int2(column, row)).x(); };

        auto left = select(x > 0, at(max(x - 1, 0), y), 0.f);
        auto right = select(x < lastColumn, at(min(x + 1, lastColumn), y), 0.f);
        auto below = select(y > 0, at(x, max(y - 1, 0)), 0.f);
        auto above = select(y < lastRow, at(x, min(y + 1, lastRow)), 0.f);
        auto leaving = load(divergence, int2(x, y), 0).x();

        auto here = at(x, y);
        auto settled = (left + right + below + above - leaving) * 0.25f;
        auto next = here + (settled - here) * overshoot;
        write(pressure, int2(x, y), float4(next, 0.f, 0.f, 1.f));
    }

    static constexpr auto overshoot = 1.78f;

    Uniform<StorageTexture2D<TextureFormat::R32Float, StorageAccess::ReadWrite>>
        pressure;
    Uniform<Texture2D> divergence;
    Uniform<UInt> parity;
    Uniform<Int> columns;
    Uniform<Int> rows;

    EACP_SHADER(pressure, divergence, parity, columns, rows)
};

struct ProjectKernel final : FlowKernel
{
    ProjectKernel()
    {
        velocity.sampling = linearClamp;
        compile();
    }

    void define() override
    {
        auto p = threadPosition();
        auto x = toInt(p.x);
        auto y = toInt(p.y);

        auto here = load(pressure, int2(x, y), 0).x();
        auto left =
            select(x > 0, load(pressure, int2(max(x - 1, 0), y), 0).x(), 0.f);
        auto below =
            select(y > 0, load(pressure, int2(x, max(y - 1, 0)), 0).x(), 0.f);

        auto moving = load(velocity, int2(x, y), 0).xy();
        store(float4(moving - float2(here - left, here - below), 0.f, 1.f));
    }

    Uniform<Texture2D> velocity;
    Uniform<Texture2D> pressure;

    EACP_SHADER(target, size, extent, velocity, pressure)
};

// Dye to add: density, density times colour, and glow.
struct EmissionKernel final : SoundKernel
{
    explicit EmissionKernel(const Analyzer& analyzer)
        : SoundKernel(analyzer)
    {
        compile();
    }

    void define() override
    {
        auto place = getPlace();
        auto sum = getJetDye(place) + getKickDye(place) + getThreads(place);
        store(float4(sum, 1.f));
    }

    static Float3
        getDye(const Float& density, const Float& colour, const Float& glow)
    {
        return float3(density, density * colour, density * glow);
    }

    Float3 getJetDye(const Float2& place)
    {
        auto nozzle = getNozzle(place);
        auto loudness = getLoudness(nozzle.along);
        auto density = getJets(nozzle) * getBell(nozzle.distance, 0.017f)
                       * (loudness * 13.f + 1.8f);
        return getDye(density, nozzle.along, loudness);
    }

    Float3 getKickDye(const Float2& place)
    {
        auto from = (place - getBurstCentre()) / unit;
        auto lobes = getLobes(from);
        auto density =
            getBell(length(from), 0.045f) * (lobes * 0.7f + 0.3f) * getKick() * 11.f;
        return getDye(density, lobes * 0.12f, constant(0.55f));
    }

    // Short bright strokes that the flow draws out into filaments.
    Float3 getThreads(const Float2& place)
    {
        constexpr auto cellSize = 0.085f;
        auto scaled = place * (1.f / cellSize);
        auto cell = floor(scaled);
        auto turns = time * 5.f + getHash(cell + 3.7f) * 9.f;
        auto seed = float3(cell.x() + 40.f, cell.y() + 40.f, floor(turns));

        // Brief, or a crossing flow would sweep a stroke into a patch.
        auto isNew = 1.f - smoothstep(0.15f, 0.35f, fract(turns));

        auto chance = getHash(seed);
        auto angle = getHash(seed + 17.f) * 6.2831853f;
        auto pitch = getHash(seed + 31.f);
        auto offset =
            float2(getHash(seed + 47.f), getHash(seed + 59.f)) * 0.4f + 0.3f;
        auto from = (scaled - cell - offset) * cellSize;

        auto direction = float2(cos(angle), sin(angle));
        auto along = clamp(dot(from, direction), -0.015f, 0.015f);
        auto stroke = getBell(length(from - direction * along), 0.0026f);
        auto high = getEnergy(Energy::high);
        auto lit = smoothstep(0.f, 0.12f, high * 0.26f - chance) * isNew;
        return getDye(
            stroke * lit * (high * 30.f + 10.f), pitch * 0.35f + 0.65f, high);
    }

    EACP_SHADER(target,
                size,
                extent,
                levels,
                energies,
                onsets,
                layout,
                numJets,
                time,
                view,
                ring,
                unit)
};

struct AdvectDyeKernel final : FlowKernel
{
    AdvectDyeKernel()
    {
        velocity.sampling = linearClamp;
        dye.sampling = linearClamp;
        emission.sampling = linearClamp;
        compile();
    }

    void define() override
    {
        auto here = getPosition();
        auto origin = getOrigin(velocity, here);
        auto step = 1.5f / size;

        auto sharp = sampleSharply(dye, origin);
        auto smooth =
            (sampleLevel(dye, origin + step, 0.f)
             + sampleLevel(dye, origin - step, 0.f)
             + sampleLevel(dye, origin + float2(step.x(), step.y() * -1.f), 0.f)
             + sampleLevel(dye, origin + float2(step.x() * -1.f, step.y()), 0.f))
            * 0.25f;
        auto moved = mix(sharp, smooth, softness * 0.55f).xyz();

        auto added = getAdded(here, origin);
        auto room = clamp(1.f - moved.x() * (1.f / densest), 0.f, 1.f);

        // Thin dye goes first, which keeps the space between the plumes clear.
        auto thinning = 1.f - exp(moved.x() * -7.f) * (1.6f * stepSeconds);
        auto kept = moved * float3(fade, fade, fade * glowFade) * thinning;
        auto next = kept + added * (room * amount * stepSeconds);

        auto density = clamp(next.x(), 0.f, densest);
        store(float4(
            density, clamp(next.y(), 0.f, density), clamp(next.z(), 0.f, 2.f), 1.f));
    }

    // Over the whole step, or a thin stroke would leave a comb of copies behind it in
    // a fast flow.
    Float3 getAdded(const Float2& here, const Float2& origin)
    {
        constexpr auto numSamples = 6;
        auto sum = sampleLevel(emission, here, 0.f);

        for (auto index = 1; index < numSamples; ++index)
        {
            auto along = static_cast<float>(index) / static_cast<float>(numSamples);
            sum = sum + sampleLevel(emission, mix(here, origin, along), 0.f);
        }

        return sum.xyz() * (1.f / static_cast<float>(numSamples));
    }

    static constexpr auto densest = 2.4f;

    Uniform<Texture2D> velocity;
    Uniform<Texture2D> dye;
    Uniform<Texture2D> emission;
    Uniform<Float> amount;
    Uniform<Float> fade;
    Uniform<Float> glowFade;
    Uniform<Float> softness;

    EACP_SHADER(target,
                size,
                extent,
                velocity,
                dye,
                emission,
                amount,
                fade,
                glowFade,
                softness)
};

} // namespace ShaderVST::Ink

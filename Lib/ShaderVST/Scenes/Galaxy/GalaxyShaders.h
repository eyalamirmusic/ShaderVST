#pragma once

#include "GalaxyShape.h"

#include <ShaderVST/Render/Analyzer.h>
#include <ShaderVST/Render/ShaderHelpers.h>

namespace ShaderVST::Galaxy
{
using namespace eacp::GPU;

// Stars far behind the galaxy, which do not turn with it.
inline constexpr auto numBackdropStars = 1400u;

// The few that outshine the rest, as many at any star count.
inline constexpr auto numGiants = 260u;

inline constexpr auto armTurnRate = 0.13f;

struct Star
{
    // In clip space, and the radius in pixels.
    float place[2];
    float radius;

    // From 0 for a soft dot to 1 for a bright point in a halo.
    float sharpness;
    float colour[4];
};

struct Corner
{
    float offset[2];
};

struct StarTraits
{
    static UInt scramble(const UInt& seed)
    {
        auto state = seed * 747796405u + 2891336453u;
        auto word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
        return (word >> 22u) ^ word;
    }

    Float get(unsigned trait) const
    {
        return toFloat(scramble(index * 16u + trait) >> 8u) * (1.f / 16777216.f);
    }

    const UInt& index;
};

// Follows the levels slowly enough for whole arms to move with them.
struct FieldKernel final : ComputeProgram
{
    FieldKernel() { compile(); }

    void define() override
    {
        auto band = threadId();
        auto level = clamp(levels[band], 0.f, 1.f);
        auto held = field[band];
        auto rate = select(level > held, 16.f, 3.2f);
        write(field, band, mix(level, held, exp(rate * -delta)));
    }

    Uniform<OutputBuffer> field;
    Uniform<InputBuffer> levels;
    Uniform<Float> delta;

    EACP_SHADER(field, levels, delta)
};

// Starts a wave at each onset and lets the earlier ones travel on.
struct WaveKernel final : ComputeProgram
{
    WaveKernel() { compile(); }

    void define() override
    {
        auto first = threadId() * (numWaves * waveStride);
        auto sinceOnset = onsets[unsigned {Analyzer::onsetAgeSeconds}];

        // A variable, since the writes below change what it was worked out from.
        auto started = var(select(
            sinceOnset < waves[first] - 0.02f && sinceOnset < 0.2f, 1.f, 0.f));
        auto isNew = started.get() > 0.5f;

        for (auto wave = numWaves; wave-- > 0u;)
        {
            auto slot = first + wave * waveStride;
            auto age = waves[slot];
            auto strength = waves[slot + 1u];
            auto older = wave > 0u ? waves[slot - waveStride] : sinceOnset - delta;
            auto olderStrength =
                wave > 0u ? waves[slot - waveStride + 1u]
                          : clamp(0.55f + energies[Energy::low] * 0.8f, 0.f, 1.f);

            write(waves, slot, min(select(isNew, older, age) + delta, oldestWave));
            write(waves, slot + 1u, select(isNew, olderStrength, strength));
        }
    }

    static constexpr auto oldestWave = 30.f;

    Uniform<OutputBuffer> waves;
    Uniform<InputBuffer> onsets;
    Uniform<InputBuffer> energies;
    Uniform<Float> delta;

    EACP_SHADER(waves, onsets, energies, delta)
};

struct StarKernel final : ComputeProgram
{
    explicit StarKernel(int numBandsToUse)
        : numBands(numBandsToUse)
    {
        compile();
    }

    void define() override
    {
        auto index = threadId();
        auto traits = StarTraits {index};
        auto shape = Shape {levels,
                            waves,
                            armPhase,
                            winding,
                            oldArms,
                            newArms,
                            armBlend,
                            drift,
                            burst,
                            numBands};

        auto isBulge = traits.get(0u) < 0.13f;
        auto orbit = getOrbit(traits, isBulge);
        auto radius = max(orbit.x(), 0.004f);

        // A variable, so that nothing below reads the buffer again after the write.
        auto turned = var(fract(turns[index] + spun * getTurnRate(radius)));
        write(turns, index, turned.get());
        auto angle = turned.get() * fullTurn;

        auto isLoose = traits.get(1u) < 0.22f;
        auto contrast =
            select(isLoose, 0.2f, 0.80f) * smoothstep(0.05f, 0.22f, radius);
        auto fromArm = angle + shape.getGathering(angle, contrast)
                       + (traits.get(2u) - 0.5f) * 0.12f;
        auto density = shape.getDensity(fromArm, constant(0.7f));

        auto level = shape.getLevel(radius);
        auto loudness = level * level;
        auto shock = shape.getShock(radius);
        auto reach = radius + shock.push * (0.6f + traits.get(3u) * 0.5f);
        auto around = fromArm + shape.getArmAngle(radius);

        auto lift = orbit.y() * (1.f + loudness * 0.9f + shock.light * 0.8f);
        auto warp = sin(around - armPhase) * radius * radius * 0.05f;
        auto resting = float3(cos(around) * reach, lift + warp, sin(around) * reach);
        auto position = resting + getSwirl(traits, resting) * swirling;

        auto depth =
            cameraDistance - position.y() * tiltCosine + position.z() * tiltSine;
        auto nearness = cameraDistance / max(depth, 0.5f);
        auto x = position.x();
        auto y = position.y() * tiltSine + position.z() * tiltCosine;
        auto placed =
            float2(x * rollCosine - y * rollSine, x * rollSine + y * rollCosine)
            * (scale * nearness);

        auto isBackdrop = index < numBackdropStars;
        auto far = float2((traits.get(4u) * 2.f - 1.f) * halfWidth,
                          (traits.get(5u) * 2.f - 1.f) * halfHeight);
        auto pixel = select(isBackdrop, far, placed);

        auto rank = traits.get(6u);
        auto giant = pow(rank, 5.f);
        auto isGiant = index < numBackdropStars + numGiants && !isBackdrop;
        auto bright = pow(rank, 14.f);
        auto size =
            pointRadius * nearness
            * (0.75f + bright * 0.95f + select(isGiant, 3.2f + giant * 4.5f, 0.f));

        auto dust = shape.getDust(radius, fromArm);
        auto buried = clamp(0.8f - position.y() * 9.f, 0.25f, 1.f);
        auto visible = exp(dust * buried * -2.6f);

        auto twinkle =
            pow(sin(time * (3.f + traits.get(7u) * 6.f) + traits.get(8u) * fullTurn)
                        * 0.5f
                    + 0.5f,
                6.f);
        auto treble = energies[Energy::high];
        auto sparkle = treble * twinkle * smoothstep(0.86f, 1.f, rank) * 5.f;

        auto light = (0.16f + loudness * 1.25f + density * 0.10f)
                         * (0.42f + bright * 2.0f) * (1.f + shock.light * 1.9f)
                     + sparkle * (0.25f + density * 0.3f);
        auto crowding = 0.24f + smoothstep(0.f, 0.42f, radius) * 0.76f;
        auto lit =
            light * visible * crowding
            * select(isGiant, backdropLight * (2.2f + giant * 2.5f), starLight);
        auto faint = (0.05f + pow(rank, 30.f) * 0.5f) * (0.7f + twinkle * 0.3f)
                     * backdropLight;

        auto place = shape.getBand(radius) + (traits.get(9u) - 0.5f) * 0.26f
                     + shock.light * 0.12f;
        auto hue = getPaletteColour(paletteColours, place);
        auto paleness = select(isBackdrop, 0.65f, 0.12f + bright * 0.4f);
        auto white = getLuminance(hue) * 0.5f + 0.35f;
        auto colour = mix(hue, float3(white, white, white), paleness)
                      * select(isBackdrop, faint, lit);

        auto slot = index * 2u;
        write(stars,
              slot,
              float4(pixel.x() / halfWidth,
                     pixel.y() / halfHeight,
                     select(isBackdrop, pointRadius * (0.8f + bright * 0.5f), size),
                     select(isGiant, 1.f, 0.f)));
        write(stars, slot + 1u, float4(colour, 0.f));
    }

    // The distance from the axis, and the height.
    Float2 getOrbit(const StarTraits& traits, const Bool& isBulge)
    {
        auto product = max(traits.get(10u) * traits.get(11u), 1.0e-6f);
        auto unlimited = log(product) * -0.235f + 0.02f;
        auto disc =
            select(unlimited > 1.35f, 0.25f + traits.get(12u) * 0.95f, unlimited);
        auto thickness = (traits.get(13u) + traits.get(14u) - 1.f)
                         * (0.030f + exp(disc * disc * -22.f) * 0.06f);

        auto ball = pow(traits.get(10u), 1.7f) * 0.24f + 0.012f;
        auto rise = traits.get(13u) * 2.f - 1.f;

        return select(isBulge,
                      float2(ball * sqrt(1.f - rise * rise), ball * rise * 0.72f),
                      float2(disc, thickness));
    }

    // In turns per second, seen from the arms: the inner stars overtake them.
    static Float getTurnRate(const Float& radius)
    {
        return (0.30f / (radius + 0.28f) - armTurnRate) * (1.f / fullTurn);
    }

    struct Wave
    {
        float x, y, z, speed, amount;
    };

    Float3 getSlope(const Float3& position, const Wave& wave)
    {
        auto phase = position.x() * wave.x + position.y() * wave.y
                     + position.z() * wave.z + drift * wave.speed;
        auto slope = cos(phase) * wave.amount;
        return float3(slope * wave.x, slope * wave.y, slope * wave.z);
    }

    // The cross product of two gradients has no divergence, so it stirs the stars
    // into threads without leaving holes.
    Float3 getSwirl(const StarTraits& traits, const Float3& position)
    {
        auto a = getSlope(position, {3.1f, 1.7f, -2.3f, 0.21f, 0.07f})
                 + getSlope(position, {-4.2f, 2.9f, 5.4f, -0.17f, 0.10f})
                 + getSlope(position, {11.3f, -5.8f, 7.1f, 0.33f, 0.055f})
                 + getSlope(position, {-19.1f, 8.7f, 17.2f, 0.41f, 0.030f});
        auto b = getSlope(position, {-1.9f, 6.3f, 2.7f, -0.19f, 0.09f})
                 + getSlope(position, {5.6f, 8.2f, -2.4f, 0.23f, 0.09f})
                 + getSlope(position, {8.4f, 13.1f, -12.6f, -0.29f, 0.050f})
                 + getSlope(position, {18.7f, 16.9f, 23.3f, 0.37f, 0.028f});
        auto stray = float3(traits.get(15u) - 0.5f,
                            (traits.get(2u) - 0.5f) * 0.4f,
                            traits.get(3u) - 0.5f);

        return cross(a, b) * 0.055f + stray * 0.05f;
    }

    int numBands;

    Uniform<OutputBuffer> turns;
    Uniform<OutputBuffer> stars;
    Uniform<InputBuffer> levels;
    Uniform<InputBuffer> waves;
    Uniform<InputBuffer> energies;
    Uniform<InputBuffer> paletteColours;
    Uniform<Float> time;
    Uniform<Float> spun;
    Uniform<Float> armPhase;
    Uniform<Float> winding;
    Uniform<Float> oldArms;
    Uniform<Float> newArms;
    Uniform<Float> armBlend;
    Uniform<Float> drift;
    Uniform<Float> burst;
    Uniform<Float> swirling;
    Uniform<Float> tiltSine;
    Uniform<Float> tiltCosine;
    Uniform<Float> rollSine;
    Uniform<Float> rollCosine;
    Uniform<Float> scale;
    Uniform<Float> halfWidth;
    Uniform<Float> halfHeight;
    Uniform<Float> pointRadius;
    Uniform<Float> starLight;
    Uniform<Float> backdropLight;

    EACP_SHADER(turns,
                stars,
                levels,
                waves,
                energies,
                paletteColours,
                time,
                spun,
                armPhase,
                winding,
                oldArms,
                newArms,
                armBlend,
                drift,
                burst,
                swirling,
                tiltSine,
                tiltCosine,
                rollSine,
                rollCosine,
                scale,
                halfWidth,
                halfHeight,
                pointRadius,
                starLight,
                backdropLight)
};

struct StarShader final : ShaderProgram
{
    StarShader() { compile(); }

    void define() override
    {
        auto corner = vertexInput(&Corner::offset);
        auto place = instanceInput(&Star::place, 1);
        auto radius = instanceInput(&Star::radius, 1);
        auto sharpness = instanceInput(&Star::sharpness, 1);
        auto light = instanceInput(&Star::colour, 1);

        auto offset = float2(corner.x() * radius / halfWidth,
                             corner.y() * radius / halfHeight);
        setPosition(float4(place + offset, 0.f, 1.f));

        auto within = varying(corner);
        auto sharp = varying(sharpness);
        auto colour = varying(light.xyz());

        auto falloff = max(1.f - dot(within, within), 0.f);
        auto soft = falloff * falloff;
        auto halo = pow(falloff, 22.f) + soft * falloff * 0.10f;
        setFragment(float4(colour * mix(soft, halo, sharp), 1.f));
    }

    Uniform<Float> halfWidth;
    Uniform<Float> halfHeight;

    EACP_SHADER(halfWidth, halfHeight)
};

// The unresolved light: the disc's gas, its glowing clouds and the bulge.
struct GasShader final : ShaderProgram
{
    explicit GasShader(int numBandsToUse)
        : numBands(numBandsToUse)
    {
        compile();
    }

    void define() override
    {
        auto corner = vertexInput(&ScreenVertex::position);
        auto pixel =
            varying(float2(corner.x() * halfWidth, corner.y() * halfHeight));
        setPosition(float4(corner, 0.f, 1.f));

        auto shape = Shape {levels,
                            waves,
                            armPhase,
                            winding,
                            oldArms,
                            newArms,
                            armBlend,
                            drift,
                            burst,
                            numBands};

        // A ray from the camera, which looks down at the centre of the disc.
        auto ahead = scale * cameraDistance;
        auto across = (pixel.x() * rollCosine + pixel.y() * rollSine) / ahead;
        auto up = (pixel.y() * rollCosine - pixel.x() * rollSine) / ahead;
        auto towards =
            float3(across, up * tiltSine - tiltCosine, up * tiltCosine + tiltSine);
        auto fall = max(towards.y() * -1.f, 0.02f);
        auto distance = tiltCosine * cameraDistance / fall;
        auto x = across * distance;
        auto z = towards.z() * distance - tiltSine * cameraDistance;
        auto radius = clamp(sqrt(x * x + z * z), 0.003f, 6.f);

        auto shock = shape.getShock(radius);
        auto fromArm = atan2(z, x) - shape.getArmAngle(radius);
        auto dust = shape.getDust(radius, fromArm);
        auto isAhead = smoothstep(0.02f, 0.06f, towards.y() * -1.f);
        auto disc = getDisc(shape, radius, fromArm, dust, shock) * isAhead
                    * min(sqrt(length(towards) / fall), 1.8f);

        auto eye = float3(
            constant(0.f), tiltCosine * cameraDistance, tiltSine * -cameraDistance);
        auto nearest = length(cross(eye, towards)) / length(towards);
        auto inFront = smoothstep(0.03f, -0.10f, z) * tiltSine * isAhead;
        auto shade = exp(dust * inFront * -2.4f);

        auto total = disc + getBulge(nearest, shape.getHit()) * shade;
        auto brightest = max(total.x(), max(total.y(), total.z()));
        setFragment(float4(total / (1.f + brightest * 0.55f), 1.f));
    }

    Float3 getDisc(const Shape& shape,
                   const Float& radius,
                   const Float& fromArm,
                   const Float& dust,
                   const Shock& shock)
    {
        auto level = shape.getLevel(radius);
        auto loudness = level * level;
        auto place = shape.getInDisc(radius, fromArm);
        auto streaks =
            getFractalNoise(shape.getAlongArms(radius, fromArm) * 1.6f + 4.f, 3);
        auto billows = getFractalNoise(place + streaks * 1.5f, 4);
        auto cloud = streaks * 0.35f + billows * 0.65f;
        auto wisps = smoothstep(0.34f, 0.70f, cloud);

        auto arm = shape.getDensity(fromArm, constant(0.78f));
        auto rim = 1.f - smoothstep(0.7f, 1.35f, radius);
        auto surface = exp(radius * -2.3f) * rim;
        auto veil = surface * (0.10f + arm * (0.12f + wisps * 0.55f));
        auto lit = veil * (0.45f + loudness * 1.3f + energies[Energy::mid] * 0.45f)
                   * (1.f + shock.light * 1.5f) * exp(dust * -2.2f);

        auto seeds = getNoise(place * 3.3f + 31.f) * getNoise(place * 7.1f + 11.f);
        auto knots = smoothstep(0.25f, 0.85f, seeds) * smoothstep(1.0f, 2.4f, arm)
                     * wisps * smoothstep(0.15f, 0.35f, radius) * rim;
        auto nurseries = knots * exp(dust * -2.6f)
                         * (0.14f + loudness * 0.8f + shock.light * 0.4f);

        auto position = shape.getBand(radius) + (cloud - 0.5f) * 0.35f;
        return getPaletteColour(paletteColours, position) * lit
               + getPaletteColour(paletteColours, position + 0.22f) * nurseries;
    }

    // A beat swells the core, and leaves the wide halo alone.
    Float3 getBulge(const Float& nearest, const Float& hit)
    {
        auto low = energies[Energy::low];
        auto pump = 0.62f + low * low * 0.9f;
        auto swell = 1.f + hit * 0.8f;
        auto heart =
            exp(nearest * nearest * -900.f / (swell * swell)) * 1.5f * swell;
        auto body = exp(nearest * -15.f) * 0.75f * (1.f + hit * 1.1f);
        auto halo = exp(nearest * -5.f) * 0.055f;

        auto warm = getPaletteColour(paletteColours, constant(0.06f));
        auto glow = getLuminance(warm) * 0.5f + 0.4f;
        auto pale = mix(warm, float3(glow, glow, glow), 0.45f);
        return (pale * heart + mix(warm, pale, 0.35f) * body + warm * halo) * pump;
    }

    int numBands;

    Uniform<InputBuffer> levels;
    Uniform<InputBuffer> waves;
    Uniform<InputBuffer> energies;
    Uniform<InputBuffer> paletteColours;
    Uniform<Float> armPhase;
    Uniform<Float> winding;
    Uniform<Float> oldArms;
    Uniform<Float> newArms;
    Uniform<Float> armBlend;
    Uniform<Float> drift;
    Uniform<Float> burst;
    Uniform<Float> tiltSine;
    Uniform<Float> tiltCosine;
    Uniform<Float> rollSine;
    Uniform<Float> rollCosine;
    Uniform<Float> scale;
    Uniform<Float> halfWidth;
    Uniform<Float> halfHeight;

    EACP_SHADER(levels,
                waves,
                energies,
                paletteColours,
                armPhase,
                winding,
                oldArms,
                newArms,
                armBlend,
                drift,
                burst,
                tiltSine,
                tiltCosine,
                rollSine,
                rollCosine,
                scale,
                halfWidth,
                halfHeight)
};

} // namespace ShaderVST::Galaxy

#pragma once

#include <ShaderVST/Render/ShaderHelpers.h>

#include <array>

// The moving parts of the Liquid scene: its balls of liquid and the pool's surface.
namespace ShaderVST::Liquid
{
using namespace eacp::GPU;

// Lengths are in units of about the body's radius, with y up and the body around the
// origin.
inline constexpr auto poolHeight = -1.02f;
inline constexpr auto poolHalfSize = 3.f;
inline constexpr auto poolCells = 256;
inline constexpr auto poolCellSize =
    2.f * poolHalfSize / static_cast<float>(poolCells);

inline constexpr auto fallingDrop = 0;
inline constexpr auto bouncingDrop = 1;
inline constexpr auto numDrops = 2;
inline constexpr auto numLobes = 3;
inline constexpr auto maxBlobs = 16;
inline constexpr auto numOrbiters = maxBlobs - numLobes;
inline constexpr auto numBalls = numDrops + maxBlobs;

inline constexpr auto numWaves = 6;
inline constexpr auto numShimmers = 3;

// The slots of the motion buffer. Phases are in turns, from 0 to 1.
namespace Motion
{
inline constexpr auto low = 0;
inline constexpr auto slowLow = 1;
inline constexpr auto mid = 2;
inline constexpr auto high = 3;
inline constexpr auto kick = 4;

inline constexpr auto dropPhase = 5;
inline constexpr auto dropCount = 6;
inline constexpr auto landingX = 7;
inline constexpr auto landingZ = 8;
inline constexpr auto strike = 9;

inline constexpr auto waves = 10;
inline constexpr auto shimmers = waves + numWaves;
inline constexpr auto lobes = shimmers + numShimmers;
inline constexpr auto orbits = lobes + numLobes;
inline constexpr auto breaths = orbits + numOrbiters;
inline constexpr auto idleDrop = breaths + numOrbiters;
inline constexpr auto film = idleDrop + 1;
inline constexpr auto count = film + 1;
} // namespace Motion

inline Float getRadians(const Float& turns)
{
    return turns * 6.2831853f;
}

// One thread: follows the sound, advances every phase and places the balls.
struct MotionKernel final : ComputeProgram
{
    MotionKernel() { compile(); }

    void define() override
    {
        auto low = follow(Motion::low, getEnergy(Energy::low), 11.f, 3.2f);
        auto slowLow = follow(Motion::slowLow, low, 1.3f, 1.3f);
        auto mid = follow(Motion::mid, getEnergy(Energy::mid), 4.f, 1.6f);
        follow(Motion::high, getEnergy(Energy::high), 9.f, 2.4f);
        auto kick = follow(Motion::kick, clamp(onsets[0u], 0.f, 1.f), 34.f, 5.f);

        auto flow = 0.55f + mid * 1.7f;

        for (auto index = 0; index < numWaves; ++index)
        {
            constexpr auto rates =
                std::array {0.071f, -0.083f, 0.097f, -0.113f, 0.131f, -0.149f};
            advance(Motion::waves + index, flow * rates[toIndex(index)]);
        }

        for (auto index = 0; index < numShimmers; ++index)
        {
            constexpr auto rates = std::array {0.41f, -0.53f, 0.61f};
            advance(Motion::shimmers + index, flow * rates[toIndex(index)]);
        }

        advance(Motion::film, flow * 0.05f);

        auto swelling = 1.f + low * 0.12f + kick * 0.13f;
        auto lift = slowLow * 0.05f + kick * 0.09f;

        for (auto index = 0; index < numLobes; ++index)
            placeLobe(index, flow, swelling, lift);

        for (auto index = 0; index < numOrbiters; ++index)
            placeOrbiter(index, flow, low, kick, lift);

        placeDrops();
    }

    static constexpr std::size_t toIndex(int index)
    {
        return static_cast<std::size_t>(index);
    }

    Float getEnergy(unsigned band) { return clamp(energies[band], 0.f, 1.f); }

    void store(int slot, const Float& value)
    {
        write(motion, threadId() + static_cast<unsigned>(slot), value);
    }

    Float follow(int slot, const Float& target, float attack, float release)
    {
        auto held = var(motion[static_cast<unsigned>(slot)]);
        auto rate = select(target > held.get(), attack, release);
        auto value = var(mix(target, held.get(), exp(rate * -delta)));
        store(slot, value.get());
        return value.get();
    }

    Float advance(int slot, const Float& turnsPerSecond)
    {
        auto held = motion[static_cast<unsigned>(slot)];
        auto turns = var(fract(held + turnsPerSecond * delta));
        store(slot, turns.get());
        return turns.get();
    }

    void place(int ball, const Float3& position, const Float& radius)
    {
        write(balls,
              threadId() + static_cast<unsigned>(ball),
              float4(position, radius));
    }

    Float getPresence(int blob)
    {
        return smoothstep(0.f, 1.f, blobCount - static_cast<float>(blob));
    }

    void placeLobe(int index,
                   const Float& flow,
                   const Float& swelling,
                   const Float& lift)
    {
        constexpr auto rates = std::array {0.037f, -0.047f, 0.029f};
        constexpr auto reaches = std::array {0.12f, 0.44f, 0.50f};
        constexpr auto radii = std::array {0.54f, 0.39f, 0.33f};
        auto slot = toIndex(index);

        auto angle = getRadians(advance(Motion::lobes + index, flow * rates[slot]));
        auto reach = swelling * reaches[slot] * spread;
        auto height = sin(angle * 2.f + 1.3f * static_cast<float>(index));

        place(numDrops + index,
              float3(cos(angle) * reach,
                     height * reach * 0.7f + lift,
                     sin(angle) * reach),
              swelling * blobSize * getPresence(index) * radii[slot]);
    }

    void placeOrbiter(int index,
                      const Float& flow,
                      const Float& low,
                      const Float& kick,
                      const Float& lift)
    {
        constexpr auto orbitRates = std::array {0.043f,
                                                -0.036f,
                                                0.051f,
                                                0.032f,
                                                -0.047f,
                                                0.039f,
                                                -0.056f,
                                                0.034f,
                                                -0.041f,
                                                0.048f,
                                                -0.031f,
                                                0.053f,
                                                -0.045f};
        constexpr auto breathRates = std::array {0.061f,
                                                 0.073f,
                                                 0.053f,
                                                 0.083f,
                                                 0.067f,
                                                 0.091f,
                                                 0.059f,
                                                 0.077f,
                                                 0.063f,
                                                 0.087f,
                                                 0.057f,
                                                 0.071f,
                                                 0.081f};
        constexpr auto tilts = std::array {0.35f,
                                           0.75f,
                                           -0.55f,
                                           0.15f,
                                           0.6f,
                                           -0.8f,
                                           0.45f,
                                           -0.3f,
                                           0.85f,
                                           -0.65f,
                                           0.25f,
                                           -0.45f,
                                           0.7f};
        constexpr auto radii = std::array {0.23f,
                                           0.15f,
                                           0.19f,
                                           0.11f,
                                           0.17f,
                                           0.09f,
                                           0.13f,
                                           0.20f,
                                           0.10f,
                                           0.16f,
                                           0.12f,
                                           0.18f,
                                           0.08f};
        auto slot = toIndex(index);

        auto angle =
            getRadians(advance(Motion::orbits + index, flow * orbitRates[slot]));
        auto breath =
            getRadians(advance(Motion::breaths + index, flow * breathRates[slot]));
        auto reach =
            (0.94f + sin(breath) * 0.36f + low * 0.10f + kick * 0.12f) * spread;
        auto lean = sin(angle + static_cast<float>(index) * 0.9f) * tilts[slot];

        place(numDrops + numLobes + index,
              float3(cos(angle) * reach,
                     lean * reach * 0.8f + 0.10f + lift,
                     sin(angle) * reach),
              blobSize * getPresence(numLobes + index) * (1.f + low * 0.25f)
                  * radii[slot]);
    }

    // With a beat, one drop reaches the pool as the next beat is due and another jumps
    // out where the last one hit. Without one, a drop falls now and then.
    void placeDrops()
    {
        constexpr auto hanging = 0.42f;
        constexpr auto goldenAngle = 2.3999632f;
        constexpr auto dropStart = -0.26f;
        constexpr auto dropRadius = 0.085f;
        constexpr auto idleTurnsPerSecond = 0.17f;
        constexpr auto jumpSpeed = 2.9f;
        constexpr auto gravity = 12.5f;

        auto age = onsets[2u];
        auto beat = onsets[3u];
        auto idle = advance(Motion::idleDrop, constant(idleTurnsPerSecond));
        auto before = var(motion[static_cast<unsigned>(Motion::dropPhase)]);
        auto phase = var(select(beat > 0.f, clamp(onsets[1u], 0.f, 1.f), idle));
        auto hasLanded = phase.get() < before.get() - 0.3f;

        auto held = var(motion[static_cast<unsigned>(Motion::dropCount)]);
        auto placeOf = [&](const Float& number)
        {
            auto angle = number * goldenAngle;
            auto reach = 0.16f + fract(number * 0.618034f) * 0.26f;
            return float2(cos(angle), sin(angle)) * reach;
        };

        auto lastLanding = float2(motion[static_cast<unsigned>(Motion::landingX)],
                                  motion[static_cast<unsigned>(Motion::landingZ)]);
        auto landing = var(select(hasLanded, placeOf(held.get()), lastLanding));
        auto number = var(select(hasLanded, held.get() + 1.f, held.get()));
        number = select(number.get() > 987.f, 0.f, number.get());

        store(Motion::dropPhase, phase.get());
        store(Motion::dropCount, number.get());
        store(Motion::landingX, landing.get().x());
        store(Motion::landingZ, landing.get().y());
        store(Motion::strike, exp(age * -18.f));

        auto fall = clamp((phase.get() - hanging) / (1.f - hanging), 0.f, 1.f);
        auto from = var(placeOf(number.get()));
        place(fallingDrop,
              float3(from.get().x(),
                     dropStart - fall * fall * (dropStart - poolHeight + 0.05f),
                     from.get().y()),
              smoothstep(0.f, hanging, phase.get()) * dropRadius);

        auto jump = age * (jumpSpeed - age * (gravity * 0.5f));
        auto isOut = smoothstep(-0.03f, 0.05f, jump) * smoothstep(1.f, 0.5f, age);
        place(bouncingDrop,
              float3(landing.get().x(), poolHeight + jump, landing.get().y()),
              isOut * 0.075f);
    }

    Uniform<InputBuffer> energies;
    Uniform<InputBuffer> onsets;
    Uniform<OutputBuffer> motion;
    Uniform<OutputBuffer> balls;
    Uniform<Float> delta;
    Uniform<Float> blobCount;
    Uniform<Float> blobSize;
    Uniform<Float> spread;

    EACP_SHADER(energies, onsets, motion, balls, delta, blobCount, blobSize, spread)
};

// One step of the wave equation over the pool's cells, each a height and a velocity.
// Stable for a delta up to longestStep.
struct PoolKernel final : ComputeProgram
{
    static constexpr auto longestStep = 1.f / 90.f;
    static constexpr auto waveSpeed = 0.95f;

    PoolKernel() { compile(); }

    void define() override
    {
        constexpr auto cells = static_cast<unsigned>(poolCells);
        constexpr auto lastCell = static_cast<float>(poolCells - 1);
        constexpr auto stiffness =
            waveSpeed * waveSpeed / (poolCellSize * poolCellSize);

        auto cell = threadPosition();
        auto column = toFloat(cell.x);
        auto row = toFloat(cell.y);

        auto cellAt = [&](float x, float y)
        {
            auto neighbourColumn = toUInt(clamp(column + x, 0.f, lastCell) + 0.25f);
            auto neighbourRow = toUInt(clamp(row + y, 0.f, lastCell) + 0.25f);
            return before.read2(neighbourRow * cells + neighbourColumn);
        };

        auto centre = cellAt(0.f, 0.f);
        auto sides = cellAt(-1.f, 0.f) + cellAt(1.f, 0.f) + cellAt(0.f, -1.f)
                     + cellAt(0.f, 1.f);
        auto corners = cellAt(-1.f, -1.f) + cellAt(1.f, -1.f) + cellAt(-1.f, 1.f)
                       + cellAt(1.f, 1.f);
        auto curvature = (sides * 4.f + corners - centre * 20.f) * (1.f / 6.f);

        auto position = (float2(column, row) + 0.5f) * poolCellSize - poolHalfSize;
        auto reach = length(position);
        auto shore = smoothstep(poolHalfSize * 0.6f, poolHalfSize * 0.98f, reach);

        auto landing = float2(motion[static_cast<unsigned>(Motion::landingX)],
                              motion[static_cast<unsigned>(Motion::landingZ)]);
        auto fromLanding = position - landing;
        auto width = dot(fromLanding, fromLanding) * 60.f;
        auto strike = motion[static_cast<unsigned>(Motion::strike)];
        auto force = (width - 1.f) * exp(width * -1.f) * strike * 60.f;

        auto low = motion[static_cast<unsigned>(Motion::low)];
        auto slowLow = motion[static_cast<unsigned>(Motion::slowLow)];
        force = force + exp(reach * reach * -5.f) * (slowLow - low) * 3.f;

        auto ball = balls.read4(static_cast<unsigned>(fallingDrop));
        auto away = position - float2(ball.x(), ball.z());
        auto depth = (ball.y() - poolHeight) * 11.f;
        auto isBig = smoothstep(0.f, 0.05f, ball.w());
        force = force
                - exp(dot(away, away) * -110.f) * exp(depth * depth * -1.f) * isBig
                      * 14.f;

        auto velocity = centre.y()
                        + delta
                              * (curvature.x() * stiffness + curvature.y() * 7.f
                                 + force - centre.x() * 0.8f);
        auto nextVelocity = velocity * exp(delta * (-0.75f - shore * 9.f));
        auto nextHeight = centre.x() + nextVelocity * delta;

        write(after,
              cell.y * cells + cell.x,
              clamp(float2(nextHeight, nextVelocity), -4.f, 4.f));
    }

    Uniform<InputBuffer> before;
    Uniform<OutputBuffer> after;
    Uniform<InputBuffer> motion;
    Uniform<InputBuffer> balls;
    Uniform<Float> delta;

    EACP_SHADER(before, after, motion, balls, delta)
};

} // namespace ShaderVST::Liquid

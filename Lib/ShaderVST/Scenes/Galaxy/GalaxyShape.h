#pragma once

#include <ShaderVST/Render/ShaderHelpers.h>

// The galaxy as formulas, shared by the kernel that moves the stars and the shader that
// draws the gas between them. The disc lies in the x and z plane; its radius is about 1.
namespace ShaderVST::Galaxy
{

inline constexpr auto pi = 3.14159265f;
inline constexpr auto fullTurn = 6.2831853f;
inline constexpr auto cameraDistance = 3.4f;
inline constexpr auto numWaves = 4u;

// An age in seconds and a strength for each wave, the newest first.
inline constexpr auto waveStride = 2u;

struct Shock
{
    eacp::GPU::Float push;
    eacp::GPU::Float light;
};

struct Shape
{
    using Float = eacp::GPU::Float;
    using Float2 = eacp::GPU::Float2;
    using Float3 = eacp::GPU::Float3;
    using InputBuffer = eacp::GPU::InputBuffer;

    // Bass is in the centre and treble at the rim.
    static Float getBand(const Float& radius)
    {
        return eacp::GPU::clamp(radius * 0.86f, 0.f, 1.f);
    }

    Float getLevel(const Float& radius) const
    {
        return sampleBandsSmoothly(levels, getBand(radius), numBands);
    }

    Float getArmAngle(const Float& radius) const
    {
        return armPhase - eacp::GPU::log(radius + 0.1f) * winding
               + getLevel(radius) * 0.4f;
    }

    // The steady state of stars that slow down inside the arms: 1 on average, and the
    // contrast from 0 to 1 decides how far it rises and falls.
    static Float
        getDensity(const Float& fromArm, const Float& numArms, const Float& contrast)
    {
        return eacp::GPU::sqrt(1.f - contrast * contrast)
               / (1.f - contrast * eacp::GPU::cos(fromArm * numArms));
    }

    Float getDensity(const Float& fromArm, const Float& contrast) const
    {
        return eacp::GPU::mix(getDensity(fromArm, oldArms, contrast),
                              getDensity(fromArm, newArms, contrast),
                              armBlend);
    }

    // How far an evenly spread star moves along its orbit to give getDensity().
    static Float
        getGathering(const Float& angle, const Float& numArms, const Float& contrast)
    {
        auto half = angle * numArms * 0.5f;
        auto sine = eacp::GPU::sin(half);
        auto cosine = eacp::GPU::cos(half);
        auto slow = eacp::GPU::sqrt(1.f - contrast);
        auto fast = eacp::GPU::sqrt(1.f + contrast);

        return eacp::GPU::atan2((slow - fast) * sine * cosine,
                                fast * cosine * cosine + slow * sine * sine)
               * 2.f / numArms;
    }

    Float getGathering(const Float& angle, const Float& contrast) const
    {
        return eacp::GPU::mix(getGathering(angle, oldArms, contrast),
                              getGathering(angle, newArms, contrast),
                              armBlend);
    }

    // Constant along an arm, and without a seam where the angle wraps.
    Float3 getAlongArms(const Float& radius, const Float& fromArm) const
    {
        return eacp::GPU::float3(eacp::GPU::cos(fromArm) * 2.4f + 9.f,
                                 eacp::GPU::sin(fromArm) * 2.4f + 9.f,
                                 eacp::GPU::log(radius + 0.1f) * 3.1f + 20.f
                                     + drift * 0.03f);
    }

    // A place in the disc that turns with the arms, for clouds that are not stretched
    // along them.
    Float3 getInDisc(const Float& radius, const Float& fromArm) const
    {
        auto turned = fromArm + getArmAngle(radius) - armPhase;
        return eacp::GPU::float3(eacp::GPU::cos(turned) * radius * 7.f + 40.f,
                                 eacp::GPU::sin(turned) * radius * 7.f + 40.f,
                                 drift * 0.07f + 3.f);
    }

    // Lanes on the inner edge of each arm, with feathers reaching out of them.
    Float getDust(const Float& radius, const Float& fromArm) const
    {
        auto place = getAlongArms(radius, fromArm);
        auto within = getInDisc(radius, fromArm);
        auto warp = getNoise(within * 0.9f) - 0.5f;
        auto coarse = getFractalNoise(place * 1.5f + warp * 1.6f, 3);
        auto fine = getFractalNoise(within * 1.9f - warp * 1.5f, 3);
        auto ridges = 1.f - eacp::GPU::abs(coarse * 2.f - 1.f);
        auto threads = 1.f - eacp::GPU::abs(fine * 2.f - 1.f);

        auto inner = fromArm + 0.34f + warp * 0.35f;
        auto lane = getDensity(inner, radius * 0.f + 0.82f);
        auto reach = eacp::GPU::smoothstep(0.05f, 0.2f, radius)
                     * (1.f - eacp::GPU::smoothstep(0.75f, 1.25f, radius));

        return (lane * ridges * ridges * 0.75f
                + ridges * ridges * threads * threads * 0.7f)
               * reach;
    }

    Shock getShock(const Float& radius) const
    {
        auto push = radius * 0.f;
        auto light = radius * 0.f;

        for (auto wave = 0u; wave < numWaves; ++wave)
        {
            auto age = waves[wave * waveStride];
            auto front = 0.08f + (1.f - eacp::GPU::exp(age * -1.5f)) * 1.45f;
            auto width = 0.045f + age * 0.06f;
            auto ahead = (radius - front) / width;
            auto behind = ahead + 1.9f;
            auto strength =
                waves[wave * waveStride + 1u] * eacp::GPU::exp(age * -2.4f) * burst;
            auto crest = strength * eacp::GPU::exp(ahead * ahead * -1.f);
            auto wake = strength * eacp::GPU::exp(behind * behind * -0.7f);
            push = push + (crest + wake) * width * 1.1f;
            light = light + crest * 3.2f - wake * 0.5f;
        }

        // The centre is bright already: a wave lights up as it leaves it.
        auto outside = eacp::GPU::smoothstep(0.03f, 0.15f, radius);
        return {push * outside, eacp::GPU::max(light, -0.5f) * outside};
    }

    // How hard the last beats still shake the core: a rise within a few frames, then a
    // smooth fall. The waves add up, so that a new one does not cut an old one short.
    Float getHit() const
    {
        auto hit = burst * 0.f;

        for (auto wave = 0u; wave < numWaves; ++wave)
        {
            auto age = waves[wave * waveStride];
            hit = hit
                  + waves[wave * waveStride + 1u] * eacp::GPU::exp(age * -6.5f)
                        * (1.f - eacp::GPU::exp(age * -70.f));
        }

        return hit * burst;
    }

    const InputBuffer& levels;
    const InputBuffer& waves;
    const Float& armPhase;
    const Float& winding;
    const Float& oldArms;
    const Float& newArms;
    const Float& armBlend;
    const Float& drift;
    const Float& burst;
    int numBands;
};

} // namespace ShaderVST::Galaxy

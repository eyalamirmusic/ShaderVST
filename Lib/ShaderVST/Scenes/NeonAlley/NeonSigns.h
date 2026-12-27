#pragma once

#include "AlleyModel.h"

#include <ShaderVST/Render/Scene.h>

#include <array>

namespace ShaderVST::NeonAlley
{

struct SignSettings
{
    float response = 1.f;
    float restingGlow = 0.f;
    float flicker = 0.f;
};

// A gas tube: glows dimly at rest, and stutters for a moment when struck.
class NeonTube
{
public:
    void follow(float level, float surge, int index, float delta) noexcept;

    // 1 at full strength; a surge goes above it.
    float getStrength(const SignSettings& settings) const noexcept;

private:
    float getDropout() const noexcept;

    int number = 0;
    int strikes = 0;
    float level = 0.f;
    float surge = 0.f;
    float usualLevel = 0.f;
    float strikeAge = 10.f;
    float time = 0.f;
};

class NeonSigns
{
public:
    void follow(const SceneFrame& frame) noexcept;

    float getStrength(int sign, const SignSettings& settings) const noexcept;

    // The kick, from 1 when it hits down to 0.
    float getSurge() const noexcept { return surge; }

private:
    void followKick(float low, float delta) noexcept;

    std::array<NeonTube, numSigns> tubes;
    float usualLow = 0.f;
    float surge = 0.f;
    float kickAge = 10.f;
};

} // namespace ShaderVST::NeonAlley

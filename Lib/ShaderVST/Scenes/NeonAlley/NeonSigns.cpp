#include "NeonSigns.h"

#include <algorithm>
#include <cmath>

namespace ShaderVST::NeonAlley
{
namespace
{
constexpr auto strikeRise = 0.12f;
constexpr auto shortestStrikeGap = 0.32f;
constexpr auto stutterSeconds = 0.2f;
constexpr auto stuttersPerSecond = 34.f;

// This one's transformer is failing, music or not.
constexpr auto faultySign = 5;
constexpr auto faultPeriod = 7.3f;

float getApproach(float seconds, float delta)
{
    return 1.f - std::exp(-delta / seconds);
}

float getRandom(int a, int b)
{
    auto value =
        std::sin(static_cast<float>(a) * 12.9898f + static_cast<float>(b) * 78.233f)
        * 43758.547f;
    return value - std::floor(value);
}

// Whether the tube is out in this short moment.
bool isOut(int number, int occasion, float age)
{
    auto moment = static_cast<int>(age * stuttersPerSecond);
    return getRandom(number * 31 + occasion, moment) < 0.5f;
}
} // namespace

void NeonTube::follow(float newLevel,
                      float newSurge,
                      int index,
                      float delta) noexcept
{
    number = index;
    time = std::fmod(time + delta, faultPeriod * 512.f);
    strikeAge = std::min(strikeAge + delta, 10.f);

    if (newLevel - usualLevel > strikeRise && strikeAge > shortestStrikeGap)
    {
        strikeAge = 0.f;
        ++strikes;
    }

    usualLevel += (newLevel - usualLevel) * getApproach(0.12f, delta);
    level = newLevel;
    surge = newSurge;
}

float NeonTube::getDropout() const noexcept
{
    if (strikeAge < stutterSeconds && isOut(number, strikes, strikeAge))
        return 0.8f * (1.f - strikeAge / stutterSeconds);

    if (number != faultySign)
        return 0.f;

    auto cycle = static_cast<int>(time / faultPeriod);
    auto age = time - static_cast<float>(cycle) * faultPeriod;
    return age < 0.7f && isOut(number, cycle, age) ? 0.75f : 0.f;
}

float NeonTube::getStrength(const SignSettings& settings) const noexcept
{
    constexpr auto contrast = 1.7f;
    constexpr auto humPerSecond = 47.f;

    auto driven = std::pow(level, contrast) * settings.response;
    auto steady = std::max(settings.restingGlow, 0.f) + driven
                  + surge * 0.45f * settings.response;
    auto hum = 0.05f * std::sin(time * humPerSecond + static_cast<float>(number))
               * std::sin(time * 3.1f + static_cast<float>(number) * 1.7f);
    return steady
           * (1.f - settings.flicker * std::clamp(getDropout() + hum, 0.f, 1.f));
}

void NeonSigns::followKick(float low, float delta) noexcept
{
    constexpr auto kickRise = 0.1f;
    constexpr auto shortestKickGap = 0.18f;
    constexpr auto surgeSeconds = 0.16f;

    kickAge = std::min(kickAge + delta, 10.f);
    surge *= std::exp(-delta / surgeSeconds);

    if (low - usualLow > kickRise && kickAge > shortestKickGap)
    {
        surge = 1.f;
        kickAge = 0.f;
    }

    usualLow += (low - usualLow) * getApproach(0.1f, delta);
}

void NeonSigns::follow(const SceneFrame& frame) noexcept
{
    constexpr auto bandsPerSign = 2;
    constexpr auto lastBand = static_cast<float>(numSigns * bandsPerSign - 1);
    constexpr auto surgingSigns = 4.f;

    followKick(frame.loudness.low, frame.delta);

    for (auto sign = 0; sign < numSigns; ++sign)
    {
        auto band = static_cast<float>(sign * bandsPerSign);
        auto level = std::max(frame.getBandLevel(band / lastBand),
                              frame.getBandLevel((band + 1.f) / lastBand));
        auto nearness = std::max(1.f - static_cast<float>(sign) / surgingSigns, 0.f);
        tubes[static_cast<std::size_t>(sign)].follow(
            level, surge * nearness, sign, frame.delta);
    }
}

float NeonSigns::getStrength(int sign, const SignSettings& settings) const noexcept
{
    return tubes[static_cast<std::size_t>(sign)].getStrength(settings);
}

} // namespace ShaderVST::NeonAlley

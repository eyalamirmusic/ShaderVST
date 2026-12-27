#include "HiFiMotion.h"

#include <ShaderVST/Render/BandFollower.h>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace ShaderVST::HiFi
{
namespace
{
constexpr auto fullTurn = 2.f * std::numbers::pi_v<float>;
constexpr auto longestStep = 1.f / 240.f;

// The loudness of 0 VU, about -13 dB of full scale. Loudness::all spans
// decibelsOfLoudness in decibels.
constexpr auto loudnessOfZeroVu = 0.81f;
constexpr auto decibelsOfLoudness = 38.f;
constexpr auto needleStop = 1.03f;

float advancePhase(float phase, float turnsPerSecond, float delta)
{
    return std::fmod(phase + turnsPerSecond * delta * fullTurn, fullTurn);
}

float getNeedleShare(float level)
{
    if (level <= 0.f)
        return 0.f;

    auto vu = (level - loudnessOfZeroVu) * decibelsOfLoudness;
    return std::min(std::pow(10.f, (vu - 3.f) / 20.f), needleStop);
}

// The valves share the spectrum in equal parts, lowest first.
float getValveLevel(std::span<const float> bandLevels, std::size_t valve)
{
    constexpr auto samples = 4;
    auto loudest = 0.f;

    for (auto i = 0; i < samples; ++i)
    {
        auto within = (static_cast<float>(i) + 0.5f) / static_cast<float>(samples);
        auto position =
            (static_cast<float>(valve) + within) / static_cast<float>(numValves);
        loudest = std::max(loudest, getBandLevel(bandLevels, position));
    }

    return loudest;
}
} // namespace

float Follower::follow(float target,
                       float riseSeconds,
                       float fallSeconds,
                       float delta)
{
    auto seconds = target > value ? riseSeconds : fallSeconds;
    value += (target - value) * (1.f - std::exp(-delta / seconds));
    return value;
}

float Spring::follow(float target,
                     float radiansPerSecond,
                     float damping,
                     float delta)
{
    auto steps = static_cast<int>(std::ceil(delta / longestStep));
    auto step = steps > 0 ? delta / static_cast<float>(steps) : 0.f;

    for (auto i = 0; i < steps; ++i)
    {
        auto pull = (target - value) * radiansPerSecond * radiansPerSecond;
        velocity += (pull - velocity * 2.f * damping * radiansPerSecond) * step;
        value += velocity * step;
    }

    return value;
}

float VuNeedle::follow(float level, float riseSeconds, float delta)
{
    // The standard's movement overshoots by about 1 %.
    constexpr auto damping = 0.81f;
    constexpr auto radiansToSettle = 4.3f;
    spring.follow(
        getNeedleShare(level), radiansToSettle / riseSeconds, damping, delta);

    auto stopped = std::clamp(spring.value, 0.f, needleStop);

    if (stopped != spring.value)
        spring = {.value = stopped};

    return stopped;
}

float WooferCone::follow(float bass, float kick, float delta)
{
    constexpr auto radiansPerSecond = 58.f;
    constexpr auto damping = 0.32f;
    constexpr auto hum = 0.22f;
    constexpr auto humFrequency = 13.f;

    phase = advancePhase(phase, humFrequency, delta);
    auto target = kick * 1.5f + std::sin(phase) * bass * bass * hum;
    return std::clamp(
        spring.follow(target, radiansPerSecond, damping, delta), -1.f, 1.f);
}

float TweeterDome::follow(float treble, float delta)
{
    constexpr auto shiverFrequency = 23.f;
    phase = advancePhase(phase, shiverFrequency, delta);
    return std::sin(phase) * std::clamp(treble, 0.f, 1.f);
}

const std::array<float, numValves>&
    ValveHeat::follow(std::span<const float> bandLevels, float delta)
{
    // The large valves cool slowly and the small ones flicker.
    for (auto i = std::size_t {0}; i < heat.size(); ++i)
    {
        auto isLarge = i < heat.size() / 2;
        auto level = getValveLevel(bandLevels, i);
        heat[i] = followers[i].follow(
            level * level, 0.035f, isLarge ? 0.32f : 0.16f, delta);
    }

    return heat;
}

float ValveHeat::getMean() const
{
    auto sum = 0.f;

    for (auto value: heat)
        sum += value;

    return sum / static_cast<float>(numValves);
}

float KickFollower::follow(float bass, float delta)
{
    auto kick = bass - average.value;
    average.follow(bass, 0.16f, 0.3f, delta);
    return std::clamp(kick, 0.f, 1.f);
}

} // namespace ShaderVST::HiFi

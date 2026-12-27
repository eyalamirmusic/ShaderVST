#pragma once

#include <array>
#include <span>

// How the parts of the set move and glow with the sound, without a GPU. Everything
// is independent of the frame rate.
namespace ShaderVST::HiFi
{

// Approaches a value, faster on the way up than on the way down.
struct Follower
{
    float follow(float target, float riseSeconds, float fallSeconds, float delta);

    float value = 0.f;
};

struct Spring
{
    float follow(float target, float radiansPerSecond, float damping, float delta);

    float value = 0.f;
    float velocity = 0.f;
};

// The share of the needle's sweep, which is linear in voltage: 0 at rest, 0.708 at
// 0 VU and 1 at +3 VU.
class VuNeedle
{
public:
    // Reaches 99 % of a steady level in this time.
    float follow(float level, float riseSeconds, float delta);

private:
    Spring spring;
};

class WooferCone
{
public:
    // From -1 to 1, outwards positive. The kick is how far the bass rises above its
    // average.
    float follow(float bass, float kick, float delta);

private:
    Spring spring;
    float phase = 0.f;
};

class TweeterDome
{
public:
    // From -1 to 1.
    float follow(float treble, float delta);

private:
    float phase = 0.f;
};

inline constexpr auto numValves = 8;

// From 0 at rest to 1, each valve for a part of the spectrum: the four large rear
// ones from left to right, then the four small front ones.
class ValveHeat
{
public:
    const std::array<float, numValves>& follow(std::span<const float> bandLevels,
                                               float delta);

    float getMean() const;

private:
    std::array<Follower, numValves> followers;
    std::array<float, numValves> heat {};
};

// How far the bass is above its recent average, from 0 to 1.
class KickFollower
{
public:
    float follow(float bass, float delta);

private:
    Follower average;
};

} // namespace ShaderVST::HiFi

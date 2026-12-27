#include "GridMotion.h"

#include <algorithm>
#include <cmath>

namespace ShaderVST::Kinetic
{
namespace
{
constexpr auto stepsPerSecond = 120.f;
constexpr auto stepSeconds = 1.f / stepsPerSecond;

// Relative to rest, where the model's wires still reach their slots.
constexpr auto lowestHeight = -0.28f;
constexpr auto highestHeight = 2.f;

float getFollow(float seconds, float timeConstant)
{
    return 1.f - std::exp(-seconds / timeConstant);
}

// Bends what is close to the end of the wire back below it.
float softenTop(float height)
{
    constexpr auto bend = 1.6f;
    constexpr auto room = highestHeight - bend - 0.04f;
    return height < bend ? height : bend + room * std::tanh((height - bend) / room);
}
} // namespace

float KickFinder::find(float bass, float delta)
{
    constexpr auto smallestJump = 0.1f;
    constexpr auto shortestGap = 0.24f;

    average += (bass - average) * getFollow(delta, 0.3f);
    secondsSinceKick += delta;
    auto jump = bass - average;

    if (jump < smallestJump || secondsSinceKick < shortestGap)
        return 0.f;

    secondsSinceKick = 0.f;
    return std::clamp(jump * 3.f, 0.3f, 1.f);
}

GridMotion::GridMotion()
{
    for (auto column = 0; column < numColumns; ++column)
        for (auto row = 0; row < numRows; ++row)
        {
            auto index = getBallIndex(column, row);
            winches[index].height = getIdleWave(column, row) * 0.5f;
            before[index] = heights[index] = winches[index].height;
        }
}

const BallHeights& GridMotion::getHeights() const noexcept
{
    return heights;
}

void GridMotion::startRipple(float strength)
{
    ripples[static_cast<std::size_t>(nextRipple)] = {strength, 0.f};
    nextRipple = (nextRipple + 1) % numRipples;
}

void GridMotion::advance(const ColumnLevels& levels,
                         const MotionSettings& settings,
                         float delta)
{
    unspent += delta;

    while (unspent >= stepSeconds)
    {
        for (auto i = std::size_t {0}; i < winches.size(); ++i)
            before[i] = winches[i].height;

        step(levels, settings);
        unspent -= stepSeconds;
    }

    auto progress = unspent * stepsPerSecond;

    for (auto i = std::size_t {0}; i < winches.size(); ++i)
        heights[i] = std::lerp(before[i], winches[i].height, progress);
}

void GridMotion::step(const ColumnLevels& levels, const MotionSettings& settings)
{
    record(levels);
    idleSeconds += stepSeconds;

    if (rowDelay < 0.f)
        rowDelay = settings.rowDelay;

    rowDelay += (settings.rowDelay - rowDelay) * getFollow(stepSeconds, 0.6f);

    for (auto& ripple: ripples)
        ripple.age += stepSeconds;

    auto calm = settings.idle * (1.f - 0.8f * activity);

    for (auto column = 0; column < numColumns; ++column)
        for (auto row = 0; row < numRows; ++row)
        {
            auto age = static_cast<float>(row) / static_cast<float>(numRows - 1);
            auto level = getRecorded(column, rowDelay * static_cast<float>(row));
            auto target = level * settings.travel * (1.f - 0.3f * age)
                          + getIdleWave(column, row) * calm
                          + getRippleHeight(column, row) * settings.travel;

            winches[getBallIndex(column, row)].pull(softenTop(target),
                                                    settings.springiness);
        }
}

void GridMotion::Winch::pull(float target, float springiness)
{
    constexpr auto mostSpeed = 5.f;
    constexpr auto mostAcceleration = 60.f;

    auto stiffness = std::lerp(11.f, 9.f, springiness);
    auto damping = std::lerp(1.f, 0.22f, springiness);
    auto acceleration = stiffness * stiffness * (target - height)
                        - 2.f * damping * stiffness * speed;

    speed +=
        std::clamp(acceleration, -mostAcceleration, mostAcceleration) * stepSeconds;
    speed = std::clamp(speed, -mostSpeed, mostSpeed);
    height += speed * stepSeconds;

    if (height < lowestHeight || height > highestHeight)
    {
        height = std::clamp(height, lowestHeight, highestHeight);
        speed = 0.f;
    }
}

void GridMotion::record(const ColumnLevels& levels)
{
    auto sum = 0.f;

    for (auto column = 0; column < numColumns; ++column)
    {
        auto at = [&](int other)
        {
            return levels[static_cast<std::size_t>(
                std::clamp(other, 0, numColumns - 1))];
        };

        // Neighbours share a little, so the grid reads as one surface.
        auto level = at(column) * 0.6f + (at(column - 1) + at(column + 1)) * 0.2f;
        auto& value = smoothed[static_cast<std::size_t>(column)];
        auto seconds = level > value ? 0.03f : 0.12f;
        value += (level - value) * getFollow(stepSeconds, seconds);
        sum += value;
    }

    newest = (newest + 1) % historySize;
    history[static_cast<std::size_t>(newest)] = smoothed;

    auto loudness = std::min(sum / static_cast<float>(numColumns) * 4.f, 1.f);
    activity += (loudness - activity)
                * getFollow(stepSeconds, loudness > activity ? 0.4f : 1.6f);
}

float GridMotion::getRecorded(int column, float secondsAgo) const
{
    auto steps = std::clamp(
        secondsAgo * stepsPerSecond, 0.f, static_cast<float>(historySize - 2));
    auto whole = static_cast<int>(steps);

    auto at = [&](int stepsAgo)
    {
        auto slot = (newest - stepsAgo + historySize) % historySize;
        return history[static_cast<std::size_t>(slot)]
                      [static_cast<std::size_t>(column)];
    };

    return std::lerp(at(whole), at(whole + 1), steps - static_cast<float>(whole));
}

float GridMotion::getIdleWave(int column, int row) const
{
    auto across = static_cast<double>(column);
    auto back = static_cast<double>(row);
    auto wide = std::sin(idleSeconds * 0.85 - back * 0.42 + across * 0.30);
    auto slow = std::sin(idleSeconds * 0.47 - back * 0.23 - across * 0.17 + 1.3);
    return static_cast<float>(0.75 + 0.48 * wide + 0.27 * slow);
}

float GridMotion::getRippleHeight(int column, int row) const
{
    constexpr auto speed = 4.5f;
    constexpr auto halfWidth = 0.75f;
    constexpr auto tallest = 0.2f;
    constexpr auto origin = 4.f;

    auto across = (static_cast<float>(column) - origin) * ballSpacing;
    auto back = static_cast<float>(row) * ballSpacing;
    auto distance = std::sqrt(across * across + back * back);
    auto height = 0.f;

    for (const auto& ripple: ripples)
    {
        auto offset = (distance - ripple.age * speed) / halfWidth;
        auto fade = std::exp(-ripple.age * 1.1f);
        height += ripple.strength * fade * std::exp(-offset * offset);
    }

    return height * tallest;
}

} // namespace ShaderVST::Kinetic

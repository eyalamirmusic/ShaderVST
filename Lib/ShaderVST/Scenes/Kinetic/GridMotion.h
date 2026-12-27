#pragma once

#include <array>
#include <cstddef>

// How the grid of spheres moves, without a GPU: each hangs from a winch that follows
// the sound with limited speed and acceleration. Independent of the frame rate.
// Lengths are in metres and times in seconds.
namespace ShaderVST::Kinetic
{

// Columns run from low to high frequency, rows from newest to oldest.
inline constexpr auto numColumns = 24;
inline constexpr auto numRows = 12;
inline constexpr auto numBalls = numColumns * numRows;
inline constexpr auto ballSpacing = 0.45f;

constexpr std::size_t getBallIndex(int column, int row)
{
    return static_cast<std::size_t>(column * numRows + row);
}

using ColumnLevels = std::array<float, numColumns>;
using BallHeights = std::array<float, numBalls>;

struct MotionSettings
{
    // Of a ball at the loudest.
    float travel = 1.6f;

    // Between a row and the one behind it.
    float rowDelay = 0.09f;

    // From 0, which never overshoots, to 1.
    float springiness = 0.3f;

    // From 0 to 1.
    float idle = 0.5f;
};

// Finds the moments the bass jumps above its recent average.
class KickFinder
{
public:
    // The kick's strength from 0 to 1 when one begins, otherwise 0.
    float find(float bass, float delta);

private:
    float average = 0.f;
    float secondsSinceKick = 1.f;
};

class GridMotion
{
public:
    GridMotion();

    void startRipple(float strength);
    void advance(const ColumnLevels& levels,
                 const MotionSettings& settings,
                 float delta);

    // Above rest, by getBallIndex().
    const BallHeights& getHeights() const noexcept;

private:
    static constexpr auto historySize = 512;
    static constexpr auto numRipples = 4;

    struct Winch
    {
        void pull(float target, float springiness);

        float height = 0.f;
        float speed = 0.f;
    };

    struct Ripple
    {
        float strength = 0.f;
        float age = 100.f;
    };

    void step(const ColumnLevels& levels, const MotionSettings& settings);
    void record(const ColumnLevels& levels);
    float getRecorded(int column, float secondsAgo) const;
    float getIdleWave(int column, int row) const;
    float getRippleHeight(int column, int row) const;

    std::array<ColumnLevels, historySize> history {};
    std::array<Winch, numBalls> winches;
    std::array<Ripple, numRipples> ripples;
    BallHeights before {};
    BallHeights heights {};
    ColumnLevels smoothed {};

    int newest = 0;
    int nextRipple = 0;
    float rowDelay = -1.f;
    float activity = 0.f;
    double idleSeconds = 0.0;
    float unspent = 0.f;
};

} // namespace ShaderVST::Kinetic

#pragma once

#include <ShaderVST/Render/Analyzer.h>
#include <ShaderVST/Render/ShaderHelpers.h>

// The shape of the ground. A row is one step of the scroll and row 0 the live one. A
// side is -1 at the left end of the spectrum, 0 in the river and 1 at the right end.
// The river has the treble on its banks, the ends have the bass.
namespace ShaderVST::Terrain
{
using namespace eacp::GPU;

inline constexpr auto numColumns = 353;
inline constexpr auto numRows = 320;
inline constexpr auto numPoints = numColumns * numRows;

inline constexpr auto widestSide = 1.32f;
inline constexpr auto riverSide = 0.10f;
inline constexpr auto bottom = -0.35f;

// The noise repeats after this many rows, so the scroll wraps there unseen.
inline constexpr auto scrollPeriod = 8192;
inline constexpr auto rowsPerNoiseCell = 32;

inline constexpr auto rowDepth = 0.08f;
inline constexpr auto rowDepthGrowth = 0.0004f;
inline constexpr auto frontWidth = 3.3f;
inline constexpr auto widening = 0.8f;

inline Float getDepth(const Float& distance)
{
    return distance * (rowDepth + distance * rowDepthGrowth);
}

inline Float getDistance(const Float& depth)
{
    constexpr auto squared = rowDepth * rowDepth;
    auto root = sqrt(max(squared + depth * (4.f * rowDepthGrowth), 0.00001f));
    return (root - rowDepth) * (0.5f / rowDepthGrowth);
}

inline Float getHalfWidth(const Float& depth, const Float& spread)
{
    return spread * (frontWidth + max(depth, 0.f) * widening);
}

inline Float getSide(const Float& column)
{
    constexpr auto perColumn = 2.f * widestSide / static_cast<float>(numColumns - 1);
    return column * perColumn - widestSide;
}

// Of the half width. The land past the ends of the spectrum is stretched, to be wider
// than any view of it.
inline Float getReach(const Float& side)
{
    auto beyond = max(abs(side) - 1.f, 0.f) * 3.5f;
    return side + select(side < 0.f, beyond * -1.f, beyond);
}

// 0 at the river, 1 at the end of the spectrum.
inline Float getInland(const Float& side)
{
    return (abs(side) - riverSide) * (1.f / (1.f - riverSide));
}

inline Float getFrequency(const Float& side)
{
    return mix(0.96f, 0.05f, clamp(getInland(side), 0.f, 1.f));
}

// Rows are counted from the start of the scroll.
inline Float getGroundNoise(const Float& across, const Float& row, int frequency)
{
    constexpr auto periodCells = scrollPeriod / rowsPerNoiseCell;
    auto cells = static_cast<float>(frequency);
    auto period = static_cast<float>(periodCells * frequency);

    auto position = float2(across * cells + cells * 37.f,
                           row * (cells / static_cast<float>(rowsPerNoiseCell)));
    auto cell = floor(position);
    auto within = position - cell;
    auto blend = within * within * (3.f - within * 2.f);

    auto cornerAt = [&](float x, float y)
    {
        auto along = cell.y() + y;
        auto wrapped = along - floor(along / period) * period;
        return getHash(float2(cell.x() + x, wrapped));
    };

    return mix(mix(cornerAt(0.f, 0.f), cornerAt(1.f, 0.f), blend.x()),
               mix(cornerAt(0.f, 1.f), cornerAt(1.f, 1.f), blend.x()),
               blend.y());
}

// A held note fills only a band or two, which alone would stand as a needle. It lifts
// the bands around it, more of them above the bass. The mean of the fourth powers
// leans towards the loudest band, and the lift returns part of what it still loses.
// Every band in reach is read, as skipping any would leave teeth on the ridge.
inline Float getRidge(const InputBuffer& bands,
                      const Float& frequency,
                      int numBands,
                      const UInt& firstBand)
{
    constexpr auto widestReach = 10;

    auto lastBand = static_cast<float>(numBands - 1);
    auto centre =
        clamp(frequency * static_cast<float>(numBands) - 0.5f, 0.f, lastBand);
    auto below = floor(centre);

    auto reach = mix(
        7.f, static_cast<float>(widestReach), smoothstep(0.15f, 0.45f, frequency));
    auto lift = mix(1.f, 1.2f, smoothstep(0.08f, 0.2f, frequency));

    auto getFourthPower = [](const Float& value)
    {
        auto square = value * value;
        return square * square;
    };

    auto weightAt = [&](int offset)
    {
        auto away = (below + static_cast<float>(offset) - centre) / reach;
        return getFourthPower(max(1.f - away * away, 0.f));
    };

    auto powerAt = [&](int offset)
    {
        auto band = clamp(below + static_cast<float>(offset), 0.f, lastBand);
        return getFourthPower(bands[firstBand + toUInt(band)]);
    };

    auto total = weightAt(0);
    auto sum = powerAt(0) * total;

    for (auto offset = 1 - widestReach; offset <= widestReach; ++offset)
    {
        if (offset == 0)
            continue;

        auto weight = weightAt(offset);
        sum = sum + powerAt(offset) * weight;
        total = total + weight;
    }

    return sqrt(sqrt(sum / total)) * lift;
}

// Follows the live row, and fills the rows the scroll has passed since the last frame.
// Dispatched over the columns, as only one thread may read and then replace a level.
struct RecordKernel final : ComputeProgram
{
    explicit RecordKernel(int numBandsToUse)
        : numBands(numBandsToUse)
    {
        compile();
    }

    void define() override
    {
        constexpr auto columns = static_cast<unsigned>(numColumns);
        constexpr auto rows = static_cast<unsigned>(numRows);

        auto column = threadId();
        auto side = getSide(toFloat(column));
        auto frequency = getFrequency(side);
        auto channel =
            select(side < 0.f, unsignedInteger(0u), static_cast<unsigned>(numBands));
        auto inside = 1.f - smoothstep(1.f, 1.28f, abs(side));

        auto kick = onsets[static_cast<unsigned>(Analyzer::onsetPulse)]
                    * energies[Energy::low] * 0.22f
                    * (1.f - smoothstep(0.08f, 0.42f, frequency));
        auto heard = getRidge(stereoLevels, frequency, numBands, channel);
        auto wanted = clamp((heard + kick) * inside, 0.f, 1.f);
        auto previous = levels[previousSlot * columns + column];
        auto level = var(mix(previous, wanted, follow));
        auto age = var(0u);

        auto fillRow = [&]
        {
            auto slot = (newestSlot + rows - age.get()) % rows;
            write(levels, slot * columns + column, level.get());
            age += 1u;
        };

        loop(age.get() <= numNewRows, fillRow);
    }

    int numBands;

    Uniform<InputBuffer> stereoLevels;
    Uniform<InputBuffer> energies;
    Uniform<InputBuffer> onsets;
    Uniform<OutputBuffer> levels;
    Uniform<UInt> newestSlot;
    Uniform<UInt> previousSlot;
    Uniform<UInt> numNewRows;
    Uniform<Float> follow;

    EACP_SHADER(stereoLevels,
                energies,
                onsets,
                levels,
                newestSlot,
                previousSlot,
                numNewRows,
                follow)
};

struct GroundKernel : ComputeProgram
{
    static Float getRowDistance(const Float& row, const Float& progress)
    {
        return select(row < 0.5f, 0.f, row - 1.f + progress);
    }

    Uniform<Float> progress;
    Uniform<Float> spread;
};

// A height and a level for every point, in rows from the front.
struct HeightKernel final : GroundKernel
{
    HeightKernel() { compile(); }

    void define() override
    {
        constexpr auto columns = static_cast<unsigned>(numColumns);

        auto thread = threadId();
        auto column = thread % columns;
        auto row = toFloat(thread / columns);
        auto distance = getRowDistance(row, progress);
        auto away = distance * (1.f / static_cast<float>(numRows));

        auto levelBeside = [&](float rowOffset, float columnOffset)
        {
            auto age = clamp(row + rowOffset, 0.f, static_cast<float>(numRows - 1));
            auto slot = (newestSlot + static_cast<unsigned>(numRows) - toUInt(age))
                        % static_cast<unsigned>(numRows);
            auto beside = clamp(toFloat(column) + columnOffset,
                                0.f,
                                static_cast<float>(numColumns - 1));
            return levels[slot * columns + toUInt(beside)];
        };

        auto both = [&](float offset)
        { return levelBeside(0.f, -offset) + levelBeside(0.f, offset); };

        auto levelAt = [&](float offset) { return levelBeside(offset, 0.f); };

        auto alone = levelAt(0.f);
        auto broad = alone * 0.14f + both(2.f) * 0.13f + both(5.f) * 0.12f
                     + both(8.f) * 0.09f + both(11.f) * 0.06f + both(14.f) * 0.03f;
        auto here = mix(broad, alone, sharpness * sharpness * sharpness * 0.85f);
        auto around = alone * 0.3f + (levelAt(-1.f) + levelAt(1.f)) * 0.22f
                      + (levelAt(-2.f) + levelAt(2.f)) * 0.13f;
        auto change = alone - around;

        // Changes over time stand out nearby, and are smoothed away far off.
        auto farOff = smoothstep(0.12f, 0.6f, away);
        auto level =
            clamp(here + change * mix(sharpness * 1.6f, -1.f, farOff), 0.f, 1.f);

        auto side = getSide(toFloat(column));
        auto inland = getInland(side);
        auto across = getReach(side) * spread * 1.3f;
        auto groundRow = scroll - distance;

        auto rough = getRough(across, groundRow, 2) * 0.58f
                     + getRough(across, groundRow, 5) * 0.27f
                     + getRough(across, groundRow, 12) * 0.15f;

        // The shore winds, and the hills behind it climb.
        auto winding = getGroundNoise(across * 0.4f, groundRow, 2) - 0.5f;
        auto bank = smoothstep(-0.05f, 0.32f, inland + winding * 0.16f);
        auto hills = clamp(inland, 0.f, 1.4f);

        // Lower at the front, to be seen over.
        auto swell = smoothstep(0.f, 36.f, distance) * 0.55f + 0.45f;
        auto land = -0.12f + bank * 0.14f
                    + rough * bank * swell * (0.2f + hills * 1.2f) * tallness;

        auto tilted = clamp(level * (1.f + (1.f - hills) * 0.16f), 0.f, 1.f);
        auto risen = pow(tilted + 0.0001f, 1.5f + sharpness * 1.4f)
                     * (0.28f + rough * 1.5f) * swell;
        auto music = risen * bank * 1.9f * tallness;

        auto sinking = smoothstep(0.74f, 0.97f, away);
        auto height = mix(land + music, bottom, sinking);

        write2(ground, thread, float2(height, level));
    }

    Float getRough(const Float& across, const Float& row, int frequency)
    {
        auto noise = getGroundNoise(across, row, frequency);
        auto fold = 1.f - abs(noise * 2.f - 1.f);
        return mix(noise, fold * fold, 0.25f + sharpness * 0.75f);
    }

    Uniform<InputBuffer> levels;
    Uniform<OutputBuffer> ground;
    Uniform<UInt> newestSlot;
    Uniform<Float> scroll;
    Uniform<Float> sharpness;
    Uniform<Float> tallness;

    EACP_SHADER(
        levels, ground, newestSlot, scroll, sharpness, tallness, progress, spread)
};

// The slopes across and along, and how far each point stands above its surroundings.
struct SlopeKernel final : GroundKernel
{
    SlopeKernel() { compile(); }

    void define() override
    {
        constexpr auto columns = static_cast<unsigned>(numColumns);
        constexpr auto lastColumn = static_cast<float>(numColumns - 1);
        constexpr auto lastRow = static_cast<float>(numRows - 1);

        auto thread = threadId();
        auto column = toFloat(thread % columns);
        auto row = toFloat(thread / columns);

        auto heightAt = [&](const Float& atColumn, const Float& atRow)
        {
            auto index = toUInt(atRow) * columns + toUInt(atColumn);
            return ground[index * 2u];
        };

        auto depthAt = [&](const Float& atRow)
        { return getDepth(getRowDistance(atRow, progress)); };

        auto left = max(column - 1.f, 0.f);
        auto right = min(column + 1.f, lastColumn);
        auto front = max(row - 1.f, 0.f);
        auto back = min(max(row + 1.f, 2.f), lastRow);

        auto halfWidth = getHalfWidth(depthAt(row), spread);
        auto width =
            (getReach(getSide(right)) - getReach(getSide(left))) * halfWidth;
        auto acrossSlope = (heightAt(right, row) - heightAt(left, row)) / width;
        auto alongSlope = (heightAt(column, back) - heightAt(column, front))
                          / (depthAt(back) - depthAt(front));

        auto here = heightAt(column, row);
        auto around = (heightAt(max(column - 4.f, 0.f), row)
                       + heightAt(min(column + 4.f, lastColumn), row)
                       + heightAt(column, max(row - 2.f, 0.f))
                       + heightAt(column, min(row + 2.f, lastRow)))
                      * 0.25f;

        write3(slopes, thread, float3(acrossSlope, alongSlope, here - around));
    }

    Uniform<InputBuffer> ground;
    Uniform<OutputBuffer> slopes;

    EACP_SHADER(ground, slopes, progress, spread)
};

} // namespace ShaderVST::Terrain

#pragma once

#include "RadialKernels.h"

#include <ShaderVST/Render/ShaderHelpers.h>

namespace ShaderVST::Radial
{
inline constexpr auto pi = 3.14159265f;

// Lengths are in halves of the picture's shorter side.
inline constexpr auto ringRadius = 0.36f;
inline constexpr auto contourRadius = 0.265f;
inline constexpr auto contourSwing = 0.09f;
inline constexpr auto coreRadius = 0.115f;
inline constexpr auto tallestBar = 0.34f;

inline constexpr auto rowsPerRipple = 8;
inline constexpr auto ripplesPerPixel = 3;
inline constexpr auto waveSpeed = 0.8f;
inline constexpr auto starRows = 1024;

struct CurvePoint
{
    Float value;
    Float slope;
};

// A cubic B-spline that is even around positions 0 and 1, where the folds meet. The
// slope is per unit of position.
inline CurvePoint sampleCurve(const InputBuffer& points,
                              const Float& position,
                              int numPoints,
                              const UInt& firstPoint)
{
    auto count = static_cast<float>(numPoints);
    auto centred = clamp(position, 0.f, 1.f) * count - 0.5f;
    auto below = floor(centred);
    auto t = centred - below;
    auto rest = 1.f - t;

    auto pointAt = [&](float offset)
    {
        auto fromStart = abs(below + offset + 0.5f);
        auto mirrored = count - 0.5f - abs(count - fromStart);
        return points[firstPoint
                      + toUInt(clamp(mirrored + 0.25f, 0.f, count - 1.f))];
    };

    auto a = pointAt(-1.f);
    auto b = pointAt(0.f);
    auto c = pointAt(1.f);
    auto d = pointAt(2.f);

    auto value = a * rest * rest * rest + b * (t * t * (t * 3.f - 6.f) + 4.f)
                 + c * (rest * rest * (rest * 3.f - 6.f) + 4.f) + d * t * t * t;
    auto slope =
        (b - a) * rest * rest + (c - b) * (1.f + t * rest * 2.f) + (d - c) * t * t;

    return {value * (1.f / 6.f), slope * (0.5f * count)};
}

// A layer covers a square around the middle, reaching this far, or the whole picture.
struct LayerShader : BandShader<ShaderProgram>
{
    Float2 beginLayer()
    {
        auto corner = vertexInput(&ScreenVertex::position);
        auto reached = float2(corner.x() * min(reach, halfWidth),
                              corner.y() * min(reach, halfHeight));
        setPosition(
            float4(reached.x() / halfWidth, reached.y() / halfHeight, 0.f, 1.f));
        return varying(reached);
    }

    Float getTurns(const Float2& position)
    {
        auto offCentre = select(length(position) < 0.00001f, 0.00001f, 0.f);
        return atan2(position.y(), position.x() + offCentre) * (0.5f / pi) + turn;
    }

    // From 0 to 1 and back in every fold.
    static Float getFold(const Float& turns, const Float& numFolds)
    {
        return abs(fract(turns * numFolds) * 2.f - 1.f);
    }

    static Float getFoldsPerLength(const Float& radius, const Float& numFolds)
    {
        return numFolds / (radius * pi);
    }

    static Float getLine(const Float& pixels, const Float& halfThickness)
    {
        return 1.f - smoothstep(halfThickness - 0.6f, halfThickness + 0.6f, pixels);
    }

    Uniform<InputBuffer> paletteColours;
    Uniform<Float> reach;
    Uniform<Float> halfWidth;
    Uniform<Float> halfHeight;
    Uniform<Float> pixelsPerLength;
    Uniform<Float> pixelScale;
    Uniform<Float> folds;
    Uniform<Float> turn;
    Uniform<Float> time;
};

// Everything beyond the ring: ripples in a mist, the waves of the beats, and stars.
// When clear, only the lines of the ripples and the waves, as light without alpha.
struct BackdropShader final : LayerShader
{
    BackdropShader(int numRowsToUse, bool isClearToUse)
        : numRows(numRowsToUse)
        , isClear(isClearToUse)
    {
        compile();
    }

    void define() override
    {
        auto position = beginLayer();
        auto radius = max(length(position), 0.00001f);
        auto lit = var(isClear ? float3(radius * 0.f, 0.f, 0.f) : getHalo(radius));

        ifThen(radius > ringRadius - 0.02f,
               [&]
               {
                   auto turns = var(getTurns(position));
                   auto pushed = var(0.f);

                   ifThen(rippling > 0.f,
                          [&]
                          {
                              addWaves(lit, pushed, turns.get(), radius);
                              addRipples(lit, pushed.get(), turns.get(), radius);
                          });

                   if (!isClear)
                       ifThen(starry > 0.f,
                              [&]
                              { lit = lit.get() + getStars(turns.get(), radius); });
               });

        setFragment(float4(lit.get(), isClear ? 0.f : 1.f));
    }

    static Float getOutwardFade(const Float& travelled)
    {
        return exp(travelled * -2.7f) * (1.f - smoothstep(0.72f, 0.97f, travelled));
    }

    Float3 getHalo(const Float& radius)
    {
        auto halo =
            exp(radius * radius * -1.6f) * (0.006f + energies[Energy::low] * 0.010f);
        return getPaletteColour(paletteColours, radius * 0.5f) * halo;
    }

    void addWaves(Var<Float3>& lit,
                  Var<Float>& pushed,
                  const Float& turns,
                  const Float& radius)
    {
        auto fold = var(getFold(turns, folds));
        auto scallop = var((0.5f - 0.5f * cos(fold.get() * pi)) * 0.13f);
        auto colour =
            var(getPaletteColour(paletteColours, 0.04f + fold.get() * 0.5f));

        for (auto index = 0; index < numWaves; ++index)
        {
            auto age = var(waves[static_cast<unsigned>(index)]);

            ifThen(age.get() < 4.f,
                   [&]
                   {
                       auto front = ringRadius + age.get() * waveSpeed
                                    + scallop.get() * min(age.get(), 1.2f);
                       auto ahead = var(radius - front);
                       auto fade = 1.3f * exp(age.get() * -2.f)
                                   * smoothstep(0.f, 0.12f, age.get());
                       auto points = abs(ahead.get()) * pixelsPerLength / pixelScale;
                       auto line =
                           exp(points * -0.7f) * 0.8f + exp(points * -0.12f) * 0.16f;
                       auto trail = select(ahead.get() < 0.f, 1.f, 0.f)
                                    * exp(min(ahead.get(), 0.f) * 9.f) * 0.14f;
                       auto near = ahead.get() * 9.f;

                       pushed = pushed.get() + exp(near * near * -1.f) * fade * 3.f;
                       lit = lit.get()
                             + colour.get()
                                   * ((line + trail) * fade * min(rippling, 1.f));
                   });
        }
    }

    void addRipples(Var<Float3>& lit,
                    const Float& pushed,
                    const Float& turns,
                    const Float& radius)
    {
        constexpr auto spacing = static_cast<float>(rowsPerRipple);

        auto numRowsAsFloat = static_cast<float>(numRows);
        auto rows = var((radius - ringRadius) * rowsPerLength - pushed);
        auto beyondCrown = smoothstep(
            crownHeight * 0.65f, crownHeight * 1.05f, radius - ringRadius);
        auto outside = var(smoothstep(-1.f, 1.f, rows.get())
                           * mix(1.f, beyondCrown, clearing * 0.9f));
        auto nearest = var(floor((rows.get() - newestRippleAge) / spacing + 0.25f));
        auto rise = min(rippling, 1.3f) * (1.7f * spacing) * (1.f - crowding * 0.4f);
        auto petalHeight =
            min(rippling, 1.f) * (0.5f * spacing) * (1.f - crowding * 0.4f);

        if (!isClear)
            lit = lit.get() + getMist(turns, rows.get()) * outside.get();

        for (auto index = 0; index < ripplesPerPixel; ++index)
        {
            auto ripple = var(nearest.get() - static_cast<float>(index));
            auto age = var(ripple.get() * spacing + newestRippleAge);

            ifThen(
                ripple.get() > -0.5f && age.get() < numRowsAsFloat,
                [&]
                {
                    auto row = toUInt(newestRippleRow + numRowsAsFloat * 2.f
                                      - ripple.get() * spacing + 0.5f)
                               % static_cast<unsigned>(numRows);

                    auto twisted = turns + age.get() * twistPerRow;
                    auto fold = var(getFold(twisted, folds));
                    auto curve = sampleCurve(knots,
                                             fold.get(),
                                             numKnots,
                                             row * static_cast<unsigned>(numKnots));
                    auto level = var(curve.value);
                    auto slope = var(curve.slope);
                    auto loudness = level.get() * level.get();

                    auto petal = 0.5f - 0.5f * cos(twisted * folds * (4.f * pi));
                    auto height = loudness * rise + petal * petalHeight;
                    auto steepness = level.get() * slope.get() * 2.f * rise
                                     / rowsPerLength
                                     * getFoldsPerLength(radius, folds);
                    auto beneath = var(age.get() + height - rows.get());
                    auto points = var(abs(beneath.get()) / rowsPerLength
                                      / sqrt(1.f + steepness * steepness)
                                      * pixelsPerLength / pixelScale);

                    auto exists = smoothstep(0.f, spacing * 2.f, age.get());
                    auto isOdd =
                        fract((newestRippleRow / spacing - ripple.get()) * 0.5f)
                        * 2.f;
                    auto strength = (0.06f + loudness * loudness * 4.5f)
                                    * getOutwardFade(age.get() / numRowsAsFloat)
                                    * exists * rippling
                                    * (1.f - isOdd * crowding * 0.85f);
                    auto line =
                        getLine(points.get() * pixelScale, pixelScale * 0.65f)
                        + exp(points.get() * -0.35f) * 0.12f;

                    auto softness = rowsPerLength / pixelsPerLength;
                    auto veil =
                        smoothstep(-softness, softness, beneath.get())
                        * exp(max(beneath.get(), 0.f) * (-3.2f / spacing))
                        * smoothstep(0.f, spacing * 0.6f, rows.get() - age.get());

                    lit = lit.get()
                          + getPaletteColour(paletteColours, fold.get() * 0.98f)
                                * (strength * (line + veil * 0.10f) * outside.get());
                });
        }
    }

    Float3 getMist(const Float& turns, const Float& rows)
    {
        auto fold = getFold(turns + max(rows, 0.f) * twistPerRow, folds);
        auto level = sampleHistory(
            knots, fold, rows - rowProgress, newestRow, numKnots, numRows);
        auto travelled = clamp(rows / static_cast<float>(numRows), 0.f, 1.f);
        auto strength =
            level * level * level * getOutwardFade(travelled) * 0.22f * rippling;

        return getPaletteColour(paletteColours, fold * 0.98f) * strength;
    }

    Float3 getStars(const Float& turns, const Float& radius)
    {
        constexpr auto rowsPerUnit = 11.f;
        constexpr auto wrap = static_cast<float>(starRows);

        auto fold = getFold(turns, folds);
        auto across = fold * starColumns;
        auto along = radius * rowsPerUnit - starFlow;
        auto column = min(floor(across), starColumns - 1.f);
        auto row = floor(along);
        auto wrappedRow = row - floor(row / wrap) * wrap;

        auto seed = float2(column * 7.3f + 1.7f, wrappedRow * 3.1f + 5.1f);
        auto first = getHash(seed);
        auto second = getHash(seed + 41.3f);

        auto x = (across - column - 0.25f - first * 0.5f)
                 / (getFoldsPerLength(radius, folds) * starColumns);
        auto y = (along - row - 0.25f - second * 0.5f) / rowsPerUnit;
        auto points = length(float2(x, y)) * pixelsPerLength / pixelScale;

        auto rarity = 0.72f - min(starry, 2.f) * 0.27f;
        auto chosen = smoothstep(rarity, rarity + 0.3f, getHash(seed + 13.9f));
        auto twinkle =
            0.5f + 0.5f * sin(time * (1.5f + first * 2.5f) + second * 40.f);
        auto field =
            smoothstep(ringRadius, ringRadius + 0.25f, radius) * exp(radius * -0.7f);
        auto high = energies[Energy::high];
        auto strength = chosen * twinkle * twinkle * field
                        * (0.22f + high * high * 9.f) * min(starry * 1.5f, 1.8f);
        auto dot = exp(points * points * -0.8f) + exp(points * -0.9f) * 0.12f;
        auto colour = getPaletteColour(paletteColours, 0.6f + second * 0.4f);

        return (colour * 0.7f + 0.4f) * (strength * dot);
    }

    int numRows;
    bool isClear;

    Uniform<InputBuffer> energies;
    Uniform<InputBuffer> knots;
    Uniform<InputBuffer> waves;
    Uniform<Float> rippling;
    Uniform<Float> crowding; // calms the ripples, from 0 to 1
    Uniform<Float> clearing; // fades them behind the crown, from 0 to 1
    Uniform<Float> crownHeight;
    Uniform<Float> starry;
    Uniform<Float> starColumns;
    Uniform<Float> starFlow;
    Uniform<Float> rowsPerLength;
    Uniform<Float> twistPerRow;
    Uniform<Float> newestRow;
    Uniform<Float> rowProgress;
    Uniform<Float> newestRippleRow;
    Uniform<Float> newestRippleAge;

    EACP_SHADER(paletteColours,
                reach,
                halfWidth,
                halfHeight,
                pixelsPerLength,
                pixelScale,
                folds,
                turn,
                time,
                energies,
                knots,
                waves,
                rippling,
                crowding,
                clearing,
                crownHeight,
                starry,
                starColumns,
                starFlow,
                rowsPerLength,
                twistPerRow,
                newestRow,
                rowProgress,
                newestRippleRow,
                newestRippleAge)
};

struct CrownShader final : LayerShader
{
    explicit CrownShader(int numBandsToUse)
        : numBands(numBandsToUse)
    {
        compile();
    }

    void define() override
    {
        auto position = beginLayer();
        auto radius = max(length(position), 0.00001f);
        auto picture = var(float4(radius * 0.f, 0.f, 0.f, 0.f));

        ifThen(radius > ringRadius - 0.02f && radius < reach,
               [&] { picture = getBars(getTurns(position), radius); });

        setFragment(picture.get());
    }

    Float4 getBars(const Float& turns, const Float& radius)
    {
        auto fold = getFold(turns, folds);
        auto bar = clamp(floor(fold * numBars), 0.f, numBars - 1.f);
        auto centre = (bar + 0.5f) / numBars;
        auto reachOfBar = 0.5f / numBars;

        auto level = sampleLoudestBand(
            levels, centre - reachOfBar, centre + reachOfBar, numBands);
        auto height = pow(clamp(level, 0.f, 1.f), 1.8f) * tallestBar * crownSize;

        auto x =
            abs(fold - centre) / getFoldsPerLength(radius, folds) * pixelsPerLength;
        auto y = (radius - ringRadius) * pixelsPerLength - pixelScale * 3.f;
        auto pitch = pixelsPerLength * ringRadius * pi / (folds * numBars);
        auto barRadius = max(pitch * 0.3f, pixelScale * 0.5f);
        auto top = height * pixelsPerLength;

        auto beyond = max(max(y - top, -y), 0.f);
        auto distance = length(float2(x, beyond)) - barRadius;
        auto body = getCoverage(distance, max(pixelScale * 0.4f, 0.5f));

        auto along = clamp(y / max(top, 1.f), 0.f, 1.f);
        auto loudness = level * level;
        auto colour = getPaletteColour(paletteColours, centre * 0.98f);
        auto glow = (0.14f + along * along * 1.35f) * (0.14f + loudness * 1.9f);
        auto tip = pow(along + 0.0001f, 8.f) * loudness * 0.8f;

        return float4(colour * glow + (colour * 0.5f + 0.5f) * tip, body);
    }

    int numBands;

    Uniform<InputBuffer> levels;
    Uniform<Float> numBars;
    Uniform<Float> crownSize;

    EACP_SHADER(paletteColours,
                reach,
                halfWidth,
                halfHeight,
                pixelsPerLength,
                pixelScale,
                folds,
                turn,
                time,
                levels,
                numBars,
                crownSize)
};

// Everything inside the ring, and the ring.
struct HeartShader final : LayerShader
{
    HeartShader() { compile(); }

    void define() override
    {
        auto position = beginLayer();
        auto radius = max(length(position), 0.00001f);
        auto turns = var(getTurns(position));
        auto lit = var(getCore(turns.get(), radius));

        ifThen(radius > contourRadius - 0.13f,
               [&]
               {
                   lit = lit.get() + getContour(turns.get(), radius)
                         + getRing(turns.get(), radius);
               });

        auto edge = 1.f - smoothstep(reach * 0.85f, reach, radius);
        setFragment(float4(lit.get() * edge, 1.f));
    }

    Float3 getRing(const Float& turns, const Float& radius)
    {
        auto fold = getFold(turns, folds);
        auto points = abs(radius - ringRadius) * pixelsPerLength / pixelScale;
        auto line = 1.f - smoothstep(0.4f, 1.5f, points);
        auto glow = exp(points * -0.16f) * 0.10f;
        auto power = 0.22f + energies[Energy::low] * 0.6f + getPulse() * 0.7f;

        return getPaletteColour(paletteColours, fold * 0.98f)
               * ((line + glow) * power);
    }

    Float3 getContour(const Float& turns, const Float& radius)
    {
        auto fold = var(getFold(turns, contourFolds));
        auto curve =
            sampleCurve(contour, fold.get(), numContourPoints, toUInt(turns * 0.f));
        auto value = var(curve.value);
        auto swing = contourSwing * waving;
        auto steepness =
            curve.slope * swing * getFoldsPerLength(radius, contourFolds);
        auto across =
            var(pixelsPerLength / pixelScale / sqrt(1.f + steepness * steepness));

        auto getStroke = [&](const Float& offset)
        {
            auto points = abs(radius - contourRadius - offset) * across.get();
            return getLine(points * pixelScale, pixelScale * 0.7f)
                   + exp(points * -0.22f) * 0.10f;
        };

        auto offset = value.get() * swing;
        auto stroke = getStroke(offset) + getStroke(offset * -1.f) * 0.3f;
        auto strength = 0.12f + abs(value.get()) * (0.4f + min(waving, 1.f) * 1.3f);
        auto colour = getPaletteColour(paletteColours, 0.45f + fold.get() * 0.5f);

        return (colour * 0.75f + 0.3f) * (stroke * strength);
    }

    Float getPulse() { return onsets[static_cast<unsigned>(Analyzer::onsetPulse)]; }

    Float3 getCore(const Float& turns, const Float& radius)
    {
        auto low = energies[Energy::low];
        auto pulse = getPulse();
        auto breath = 0.5f + 0.5f * sin(time * 0.9f);

        auto petals = cos(turns * folds * (2.f * pi));
        auto size = coreRadius * coreSize
                    * (0.86f + low * 0.14f + pulse * 0.24f + breath * 0.03f);
        auto bend = smoothstep(0.f, coreRadius, radius) * (0.07f + pulse * 0.05f);
        auto scaled = radius / (size * (1.f + petals * bend));

        auto inside = 1.f - smoothstep(0.96f, 1.04f, scaled);
        auto edge = clamp(scaled, 0.f, 1.f);
        auto rim = pow(edge, 7.f) * inside;
        auto outside = exp(max(scaled - 1.f, 0.f) * -3.2f) * (1.f - inside);

        auto centred = smoothstep(0.f, 0.6f, scaled);
        auto swirl = cos(turns * folds * (4.f * pi) + scaled * 5.f - drifting);
        auto veins = inside * centred * pow(0.5f + swirl * 0.5f, 3.f) * (1.f - edge);
        auto heart = exp(scaled * scaled * -14.f);

        auto power = 0.17f + breath * 0.07f + low * low * 0.6f + pulse * 0.9f;
        auto shell = rim * 1.1f + outside * 0.16f + veins * 0.8f;
        auto colour = getPaletteColour(paletteColours, 0.30f - edge * 0.26f);

        return colour * (shell * power) + (colour + 0.5f) * (heart * power);
    }

    Uniform<InputBuffer> energies;
    Uniform<InputBuffer> onsets;
    Uniform<InputBuffer> contour;
    Uniform<Float> contourFolds;
    Uniform<Float> coreSize;
    Uniform<Float> waving;
    Uniform<Float> drifting;

    EACP_SHADER(paletteColours,
                reach,
                halfWidth,
                halfHeight,
                pixelsPerLength,
                pixelScale,
                folds,
                turn,
                time,
                energies,
                onsets,
                contour,
                contourFolds,
                coreSize,
                waving,
                drifting)
};

} // namespace ShaderVST::Radial

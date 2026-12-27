#pragma once

#include "TunnelKernels.h"

#include <numbers>

namespace ShaderVST::TunnelDetail
{
inline constexpr auto fullTurn = 2.f * std::numbers::pi_v<float>;

// The path's sideways and vertical swings: per radius travelled, and their sizes.
inline constexpr float pathRates[] = {0.12f, 0.26f, 0.094f, 0.22f};
inline constexpr float pathSizes[] = {3.6f, 0.9f, 2.6f, 0.7f};

enum class Face
{
    Gap,
    Top,
    Front,
    Side
};

// Rays go down the tunnel by depth: a point is origin + slope * (depth - start), across
// the tunnel. That makes the walls a flat shape that shifts and turns with the depth.
struct TunnelShader final : ShaderProgram
{
    static constexpr auto samplesPerPixel = 3;

    TunnelShader() { compile(); }

    void define() override
    {
        defineWalls();
        defineTrace();
        defineSurface();
        defineReflection();
        defineRay();

        auto position = vertexInput(&ScreenVertex::position);
        auto screen = varying(position);
        setPosition(float4(position, 0.f, 1.f));

        auto total = var(float3(screen.x() * 0.f, 0.f, 0.f));
        auto taken = var(0.f);

        auto addSample = [&]
        {
            auto index = taken.get();
            constexpr auto count = static_cast<float>(samplesPerPixel);
            auto x = (index + 0.5f) / count - 0.5f;
            auto y = fract((index + 1.5f) / count) - 0.5f;
            auto jitter = float2(x, y) * pixelSlope;
            auto slope =
                float2(screen.x() * slopeAcross, screen.y() * slopeUp) + jitter;
            auto banked = getRotated(slope, bank) + float2(lookAcross, lookUp);

            auto colour = var(traceColour(banked));
            total += colour.get() / (1.f + getLuminance(colour.get()));
            taken += 1.f;
        };

        loop(taken.get() < static_cast<float>(samplesPerPixel), addSample);

        auto mean = total.get() / static_cast<float>(samplesPerPixel);
        auto lit = mean / max(1.f - getLuminance(mean), 0.05f);
        setFragment(float4(min(lit * getContrastGain(lit), 12.f), 1.f));
    }

    // Darkens what is below the pivot and brightens what is above it.
    Float getContrastGain(const Float3& lit)
    {
        constexpr auto pivot = 0.25f;
        auto relative = clamp(getLuminance(lit) / pivot, 1.0e-3f, 6.f);
        return pow(relative, addedContrast);
    }

    Float2 getPath(const Float& depth)
    {
        auto swing = [&](int index, const Float& phase)
        {
            return (sin(depth * pathRates[index] + phase) - sin(phase))
                   * pathSizes[index];
        };

        return float2(swing(0, pathPhase.x()) + swing(1, pathPhase.y()),
                      swing(2, pathPhase.z()) + swing(3, pathPhase.w()))
               * bend;
    }

    Float2 getPathSlope(const Float& depth)
    {
        auto swing = [&](int index, const Float& phase)
        {
            return cos(depth * pathRates[index] + phase) * pathRates[index]
                   * pathSizes[index];
        };

        return float2(swing(0, pathPhase.x()) + swing(1, pathPhase.y()),
                      swing(2, pathPhase.z()) + swing(3, pathPhase.w()))
               * bend;
    }

    Float getRelief(const Float& depth)
    {
        return panelDepth * (1.f - smoothstep(10.f, 24.f, depth)) + 0.002f;
    }

    Float getRowFootprint(const Float& depth, const Float& towardsWall)
    {
        return pixelSlope * 0.6f * depth / max(towardsWall, 0.004f) / rowLength;
    }

    void defineWalls()
    {
        // Around the tunnel from 0 to 1 starting at the top, the distance from the
        // middle, and the direction outwards.
        toWall = function<Float4(Float2)>(
            "toWall",
            [&](Float2 place)
            {
                auto angle = var(atan2(place.x(), place.y() + 1.0e-6f));
                auto distance = var(length(place));
                auto faced = angle.get() / fullTurn * sides;
                auto face = floor(faced + 0.5f);
                auto faceAngle = var(face / sides * fullTurn);
                auto within = angle.get() - faceAngle.get();
                auto halfFace = tan(fullTurn * 0.5f / sides);
                auto flat = (face + tan(within) / halfFace * 0.5f) / sides;
                auto isRound = sides > 8.f;

                auto around = select(isRound, angle.get() / fullTurn, flat);
                auto out =
                    select(isRound, distance.get(), distance.get() * cos(within));
                auto direction = select(isRound, angle.get(), faceAngle.get());

                return float4(
                    fract(around + 1.f), out, sin(direction), cos(direction));
            });

        // The depth still to go until the wall, negative from outside it.
        toExit = function<Float(Float2, Float2, Float)>(
            "toExit",
            [&](Float2 place, Float2 speed, Float size)
            {
                auto nearest = var(1.0e6f);

                auto leaveCircle = [&]
                {
                    auto a = max(dot(speed, speed), 1.0e-9f);
                    auto b = dot(place, speed);
                    auto c = dot(place, place) - size * size;
                    nearest = (sqrt(max(b * b - a * c, 0.f)) - b) / a;
                };

                auto leaveFaces = [&]
                {
                    auto axis = var(0.f);
                    auto leaveAxis = [&]
                    {
                        auto angle = axis.get() / sides * fullTurn;
                        auto out = float2(sin(angle), cos(angle));
                        auto rate = var(dot(speed, out));
                        auto side = select(rate.get() < 0.f, -1.f, 1.f);
                        auto left = size - dot(place, out) * side;
                        nearest =
                            min(nearest.get(), left / max(abs(rate.get()), 1.0e-5f));
                        axis += 1.f;
                    };

                    loop(axis.get() < sides * 0.5f - 0.1f, leaveAxis);
                };

                ifThen(sides > 8.f, leaveCircle, leaveFaces);
                return nearest.get();
            });
    }

    Float2 getSpeed(const Float2& slope, const Float2& place, const Float& depth)
    {
        return getRotated(slope - getPathSlope(depth), twist * depth)
               + float2(-place.y(), place.x()) * twist;
    }

    Float2 getPlace(const Float2& point, const Float& depth)
    {
        return getRotated(point - getPath(depth), twist * depth);
    }

    void defineTrace()
    {
        // The depth of the wall, or of the panels' tops when raised is 1.
        trace = function<Float(Float2, Float2, Float, Float)>(
            "traceWall",
            [&](Float2 origin, Float2 slope, Float start, Float raised)
            {
                auto depth = var(start);
                auto inside = var(start);
                auto taken = var(0.f);

                auto advance = [&]
                {
                    auto here = var(depth.get());
                    auto place = var(
                        getPlace(origin + slope * (here.get() - start), here.get()));
                    auto size =
                        var(radius - (getRelief(here.get()) + 0.004f) * raised);
                    auto wall = var(toWall(place.get()));

                    auto stepBack = [&]
                    { depth = (inside.get() + here.get()) * 0.5f; };

                    auto stepOn = [&]
                    {
                        inside = here.get();
                        auto speed = var(getSpeed(slope, place.get(), here.get()));
                        auto left =
                            var(toExit(place.get(), speed.get(), size.get()));
                        depth =
                            here.get() + min(left.get(), 0.4f + here.get() * 0.18f);
                        ifThen(abs(left.get()) < 0.0008f * here.get(),
                               [&] { taken = 100.f; });
                    };

                    ifThen(wall.get().y() > size.get() + 0.02f
                               && here.get() > start + 0.001f,
                           stepBack,
                           stepOn);
                    taken += 1.f;
                };

                loop(taken.get() < 36.f && depth.get() < farthest, advance);
                return depth.get();
            });
    }

    Float getPanel(const Float& row, const Float& segment)
    {
        auto wrapped = segment - floor(segment / numSegments) * numSegments;
        auto limited = clamp(row, 0.f, static_cast<float>(numRows - 1));
        return panels[toUInt(limited + 0.5f) * static_cast<unsigned>(mostSegments)
                      + toUInt(wrapped + 0.5f)];
    }

    Float getSmoothPanel(const Float2& cells)
    {
        auto centred = cells - 0.5f;
        auto corner = floor(centred);
        auto blend = centred - corner;

        return mix(mix(getPanel(corner.y(), corner.x()),
                       getPanel(corner.y(), corner.x() + 1.f),
                       blend.x()),
                   mix(getPanel(corner.y() + 1.f, corner.x()),
                       getPanel(corner.y() + 1.f, corner.x() + 1.f),
                       blend.x()),
                   blend.y());
    }

    // Music keeps most levels in the upper half: this spreads them out.
    static Float getContrast(const Float& level)
    {
        auto spread = smoothstep(0.25f, 1.f, level);
        return spread * spread;
    }

    // The same for a row all the way down the tunnel, unlike its place in sight.
    Float getRepeatingRow(const Float& row)
    {
        auto whole = row + firstRow;
        return whole - floor(whole / rowsUntilRepeat) * rowsUntilRepeat;
    }

    // Every eighth row is a rib.
    Float getRib(const Float& row)
    {
        auto whole = row + firstRow;
        return select(
            abs(whole - floor(whole / 8.f + 0.01f) * 8.f) < 0.5f, 1.f, 0.f);
    }

    Float getPanelHeight(const Float& row, const Float& segment)
    {
        auto level = getPanel(row, segment);
        auto wrapped = segment - floor(segment / numSegments) * numSegments;
        auto build = getHash(
            float2(getRepeatingRow(row) * 2.9f + 3.f, wrapped * 4.3f + 17.f));
        auto raised =
            0.04f + build * 0.10f + getContrast(level) * (0.22f + build * 0.64f);
        return mix(raised, 0.62f, getRib(row));
    }

    static Float
        getLine(const Float& distance, float halfWidth, const Float& footprint)
    {
        auto widened = max(footprint, halfWidth);
        return (1.f - smoothstep(widened * 0.5f, widened * 1.5f, distance))
               * (halfWidth / widened);
    }

    Float getRingDepth(const Float& age) { return exp(age * 3.1f) - 0.3f; }

    void defineSurface()
    {
        // The wall's light at a place in panels, around and along: the depth, how
        // straight the ray meets the wall, the face, the height up it, and a blur.
        shade = function<Float3(Float2, Float4, Float)>(
            "shade",
            [&](Float2 cells, Float4 surface, Float blur)
            {
                auto depth = surface.x();
                auto face = surface.z();
                auto up = surface.w();
                auto panelWidth = getPanelWidth();

                auto across = var(pixelSlope * 0.6f * depth + blur * panelWidth);
                auto along = var(getRowFootprint(depth, surface.y()) + blur);
                auto cell = var(floor(cells));
                auto within = var(cells - cell.get() - 0.5f);
                auto detail = var(1.f - smoothstep(0.3f, 1.1f, along.get()));

                auto level = var(mix(getSmoothPanel(cells),
                                     getPanel(cell.get().y(), cell.get().x()),
                                     detail.get()));
                auto light = var(getContrast(level.get()) * 1.5f + 0.02f);
                auto around = var(fract(cells.x() / numSegments + 1.f));
                auto frequency = getFrequencyAround(around.get());
                auto colour = var(getPaletteColour(
                    paletteColours, frequency * 0.94f + light.get() * 0.05f));

                auto isTop = select(abs(face - toValue(Face::Top)) < 0.5f, 1.f, 0.f);
                auto isFront =
                    select(abs(face - toValue(Face::Front)) < 0.5f, 1.f, 0.f);
                auto isSide =
                    select(abs(face - toValue(Face::Side)) < 0.5f, 1.f, 0.f);
                auto isGap = select(face < 0.5f, 1.f, 0.f);

                auto toSide = (0.5f - gap - abs(within.get().x())) * panelWidth;
                auto toEnd = (0.5f - gap - abs(within.get().y())) * rowLength;
                auto edge = var(
                    max(getLine(max(toSide, 0.f), 0.010f, across.get()),
                        getLine(max(toEnd, 0.f), 0.016f, along.get() * rowLength)));
                auto sheen = 0.5f - within.get().y();
                auto top = 0.05f + sheen * sheen * 0.30f + edge.get() * 1.2f;
                auto front = 0.12f + up * up * up * 1.6f;
                auto side = 0.06f + up * up * 0.35f;
                auto near =
                    isTop * top + isFront * front + isSide * side + isGap * 0.05f;
                auto pattern = mix(var(0.34f).get(), near, detail.get());

                auto rib = getRib(cell.get().y()) * detail.get();
                auto ribLine = getLine(abs(within.get().y()) * rowLength,
                                       0.028f,
                                       along.get() * rowLength)
                               * isTop;
                auto lit =
                    var(colour.get() * light.get() * pattern * (1.f - rib * 0.75f));
                lit += colour.get()
                       * (0.012f + edge.get() * isTop * 0.035f + isFront * 0.02f);
                lit += colour.get() * (rib * ribLine * (0.22f + light.get() * 2.2f));

                addStrips(
                    lit, colour.get(), level.get(), around.get(), across.get());
                addRings(lit, colour.get(), depth, along.get() * rowLength);
                addSparkle(lit, colour.get(), cell.get(), edge.get() * isTop, depth);
                return lit.get();
            });
    }

    static constexpr float toValue(Face face) { return static_cast<float>(face); }

    Float getPanelWidth() { return radius * fullTurn / numSegments; }

    void addStrips(Var<Float3>& lit,
                   const Float3& colour,
                   const Float& level,
                   const Float& around,
                   const Float& footprint)
    {
        auto fromStrip = abs(fract(around * numStrips) - 0.5f) / numStrips;
        auto distance = fromStrip * fullTurn * radius;
        auto core = getLine(distance, 0.014f, footprint);
        auto halo = exp(distance * -9.f) * 0.10f;
        auto power = (0.18f + level * level * 2.4f) * strips;
        auto white = float3(core * 0.25f, core * 0.25f, core * 0.25f);
        lit += (colour * (core * 1.5f + halo) + white * level) * power;
    }

    void addRings(Var<Float3>& lit,
                  const Float3& colour,
                  const Float& depth,
                  const Float& footprint)
    {
        auto bright = getPaletteColour(paletteColours, depth * 0.f + 0.2f);

        for (auto i = 0; i < numRings; ++i)
        {
            auto age = rings[static_cast<unsigned>(i)];
            auto ringDepth = getRingDepth(min(age, 1.4f));
            auto fade = exp(age * -1.3f) * (1.f - smoothstep(1.0f, 1.3f, age));
            auto halfWidth = ringDepth * 0.014f + 0.012f;
            auto widened = max(halfWidth, footprint);
            auto offset = depth - ringDepth;
            auto core = exp(offset * offset / (widened * widened) * -1.f) * halfWidth
                        / widened;
            auto wake = exp(abs(offset) / (0.35f + ringDepth * 0.13f) * -1.f);
            lit += ((bright + 0.18f) * (core * 1.9f)
                    + mix(colour, bright, 0.5f) * (wake * 0.24f))
                   * fade;
        }
    }

    void addSparkle(Var<Float3>& lit,
                    const Float3& colour,
                    const Float2& cell,
                    const Float& edge,
                    const Float& depth)
    {
        auto row = getRepeatingRow(cell.y());
        auto chance = getHash(float2(cell.x() * 3.7f + 11.f, row * 1.9f + 5.f));
        auto phase = getHash(float2(row * 2.3f + 41.f, cell.x() * 5.1f + 7.f));
        auto wave = max(sin(time * (5.f + chance * 6.f) + phase * fullTurn), 0.f);
        auto twinkle = pow(wave, 18.f) * smoothstep(0.55f, 0.75f, chance);
        auto treble = energies[Energy::high];
        auto strength = twinkle * treble * treble * 6.f * exp(depth * -0.09f) * edge;
        lit += (colour + 0.35f) * strength;
    }

    void defineReflection()
    {
        // The wall seen in the wall, without the panels' height.
        mirrorColour = function<Float3(Float2, Float2, Float)>(
            "mirrorColour",
            [&](Float2 origin, Float2 slope, Float start)
            {
                auto still = var(0.f);
                auto depth = var(trace(origin, slope, start, still.get()));
                auto place = var(
                    getPlace(origin + slope * (depth.get() - start), depth.get()));
                auto wall = var(toWall(place.get()));
                auto speed = getSpeed(slope, place.get(), depth.get());
                auto facing = abs(dot(speed, wall.get().zw()));
                auto cells = float2(wall.get().x() * numSegments,
                                    depth.get() / rowLength + scroll);
                auto surface = float4(depth.get(), facing, toValue(Face::Top), 1.f);
                auto softness = var(0.10f);
                auto lit = shade(cells, surface, softness.get());
                return addHaze(lit, depth.get());
            });
    }

    Float3 addHaze(const Float3& colour, const Float& depth)
    {
        auto clear = exp(depth * depth / (depth + 6.f) * haze * -0.16f);
        auto thick = 1.f - clear;
        auto loudness = energies[Energy::all];
        auto low = energies[Energy::low];
        auto glow = 0.03f + loudness * 0.13f + low * low * 0.20f;
        auto deep = getPaletteColour(paletteColours, thick * 0.55f + 0.05f);
        return colour * clear + deep * (thick * thick * glow);
    }

    void defineRay()
    {
        traceColour = function<Float3(Float2)>(
            "traceColour",
            [&](Float2 slope)
            {
                auto depth = var(0.05f);
                auto cells = var(slope * 0.f);
                auto face = var(toValue(Face::Gap));
                auto up = var(0.f);
                findWall(slope, depth, cells, face, up);

                auto result = var(float3(slope.x() * 0.f, 0.f, 0.f));
                auto showWall = [&]
                { drawWall(result, slope, depth, cells, face, up); };

                ifThen(depth.get() < farthest,
                       showWall,
                       [&] { result = addHaze(result.get(), depth.get()); });

                addRingGlow(result, slope, depth.get());
                return result.get();
            });
    }

    Float getHeight(const Float4& wall, const Float& depth)
    {
        return (radius - wall.y()) / getRelief(depth);
    }

    // Follows a ray to the panels, and through them in short straight steps. A ray
    // that grazes a bend can leave the panels again and go on down the tunnel.
    void findWall(const Float2& slope,
                  Var<Float>& depth,
                  Var<Float2>& cells,
                  Var<Float>& face,
                  Var<Float>& up)
    {
        auto isOutside = var(1.f);
        auto isDone = var(0.f);
        auto taken = var(0.f);
        auto raised = var(1.f);

        auto step = [&]
        {
            auto enterPanels = [&]
            {
                auto start = var(depth.get());
                depth = trace(slope * start.get(), slope, start.get(), raised.get());
            };

            ifThen(isOutside.get() > 0.5f, enterPanels);

            auto top = var(depth.get());
            auto place = var(getPlace(slope * top.get(), top.get()));
            auto wall = var(toWall(place.get()));
            auto from = var(float2(wall.get().x() * numSegments,
                                   top.get() / rowLength + scroll));

            auto showFlat = [&]
            {
                auto fromMiddle = abs(fract(from.get()) - 0.5f);
                cells = from.get();
                face = select(max(fromMiddle.x(), fromMiddle.y()) < 0.5f - gap,
                              toValue(Face::Top),
                              toValue(Face::Gap));
                isDone = 1.f;
            };

            auto crossPanels = [&]
            {
                auto full = var(radius + 0.f);
                auto speed = var(getSpeed(slope, place.get(), top.get()));
                auto left = toExit(place.get(), speed.get(), full.get());
                auto bottom = var(top.get() + clamp(left, 0.004f, 1.1f));
                auto endPlace = var(getPlace(slope * bottom.get(), bottom.get()));
                auto endWall = var(toWall(endPlace.get()));
                auto turned = endWall.get().x() - wall.get().x();
                auto travel =
                    var(float2((turned - floor(turned + 0.5f)) * numSegments,
                               (bottom.get() - top.get()) / rowLength));

                auto startHeight = var(getHeight(wall.get(), top.get()));
                auto endHeight = var(getHeight(endWall.get(), bottom.get()));
                auto falling = startHeight.get() - endHeight.get();
                auto toGap = startHeight.get() / max(falling, 1.0e-4f);
                auto limit = var(clamp(toGap, 0.f, 1.f));
                auto reached = var(2.f);
                findPanel(from.get(),
                          travel.get(),
                          float2(startHeight.get(), endHeight.get()),
                          limit.get(),
                          face,
                          up,
                          reached);

                auto reachGap = [&]
                {
                    reached = limit.get();
                    face = toValue(Face::Gap);
                };

                ifThen(endHeight.get() < 0.03f && reached.get() > 1.f, reachGap);

                auto along = var(min(reached.get(), 1.f));
                cells = from.get() + travel.get() * along.get();
                depth = mix(top.get(), bottom.get(), along.get());
                isDone = select(reached.get() > 1.f, 0.f, 1.f);
                isOutside = select(endHeight.get() > 1.02f, 1.f, 0.f);
            };

            auto meetWall = [&]
            { ifThen(getRelief(top.get()) < 0.02f, showFlat, crossPanels); };

            ifThen(top.get() < farthest, meetWall, [&] { isDone = 1.f; });
            taken += 1.f;
        };

        loop(isDone.get() < 0.5f && taken.get() < 14.f, step);
    }

    void drawWall(Var<Float3>& result,
                  const Float2& slope,
                  Var<Float>& depth,
                  Var<Float2>& cells,
                  Var<Float>& face,
                  Var<Float>& up)
    {
        auto place = var(getPlace(slope * depth.get(), depth.get()));
        auto wall = var(toWall(place.get()));
        auto speed = var(getSpeed(slope, place.get(), depth.get()));
        auto facing = var(abs(dot(speed.get(), wall.get().zw())));

        auto sharp = var(0.f);
        auto surface = float4(depth.get(), facing.get(), face.get(), up.get());
        auto lit = var(shade(cells.get(), surface, sharp.get()));

        auto outwards = var(getRotated(wall.get().zw(), twist * depth.get() * -1.f));
        auto slant = facing.get() / sqrt(dot(speed.get(), speed.get()) + 1.f);
        auto grazing = pow(clamp(1.f - slant, 0.f, 1.f), 4.f);
        auto isFloor = smoothstep(0.35f, 0.9f, outwards.get().y() * -1.f);
        auto isFlat = select(face.get() < 1.5f, 1.f, 0.f);
        auto gloss =
            var((0.05f + grazing * 0.75f) * (0.10f + isFloor * 0.90f) * isFlat);

        auto addMirror = [&]
        {
            auto away =
                max(dot(slope - getPathSlope(depth.get()), outwards.get()), 0.f);
            auto bounced = slope - outwards.get() * (away * 2.f + 0.01f);
            auto origin = slope * depth.get() - outwards.get() * 0.03f;
            lit += mirrorColour(origin, bounced, depth.get()) * gloss.get();
        };

        ifThen(gloss.get() > 0.03f, addMirror);
        result = addHaze(lit.get(), depth.get());
    }

    // Walks the panels under a straight step, up to a limit from 0 to 1. The heights
    // are at its two ends. Leaves reached alone if the step passes over them all.
    void findPanel(const Float2& from,
                   const Float2& travel,
                   const Float2& heights,
                   const Float& limit,
                   Var<Float>& face,
                   Var<Float>& up,
                   Var<Float>& reached)
    {
        auto awayFromZero = [](const Float& value)
        { return select(value < 0.f, min(value, -1.0e-5f), max(value, 1.0e-5f)); };

        auto rate = var(float2(awayFromZero(travel.x()), awayFromZero(travel.y())));
        auto falling = var(heights.x() - heights.y());
        auto along = var(0.f);
        auto taken = var(0.f);

        auto visitCell = [&]
        {
            auto cell = var(floor(from + rate.get() * (along.get() + 1.0e-4f)));
            auto height = var(getPanelHeight(cell.get().y(), cell.get().x()));

            auto nearSide = (cell.get() + gap - from) / rate.get();
            auto farSide = (cell.get() + (1.f - gap) - from) / rate.get();
            auto enter = var(min(nearSide, farSide));
            auto leave = var(max(nearSide, farSide));
            auto entered = var(max(enter.get().x(), enter.get().y()));
            auto left = min(leave.get().x(), leave.get().y());

            auto first = var(max(entered.get(), 0.f));
            auto above =
                var(heights.x() - falling.get() * first.get() - height.get());
            auto toTop = select(falling.get() > 1.0e-4f,
                                above.get() / max(falling.get(), 1.0e-4f),
                                10.f);
            auto hit = var(first.get() + select(above.get() > 0.f, toTop, 0.f));

            auto stop = [&]
            {
                auto hitHeight = heights.x() - falling.get() * hit.get();
                reached = hit.get();
                up = clamp(hitHeight / height.get(), 0.f, 1.f);
                auto wallFace = select(enter.get().x() > enter.get().y(),
                                       toValue(Face::Side),
                                       toValue(Face::Front));
                face = select(above.get() > 0.f || entered.get() < 0.f,
                              toValue(Face::Top),
                              wallFace);
                taken = 100.f;
            };

            ifThen(hit.get() < min(left, limit), stop);

            auto start = (cell.get() - from) / rate.get();
            auto end = (cell.get() + 1.f - from) / rate.get();
            auto next = max(start, end);
            along = max(min(next.x(), next.y()), along.get() + 1.0e-4f);
            taken += 1.f;
        };

        loop(taken.get() < 12.f && along.get() < limit, visitCell);
    }

    // A ring lights the air it crosses, most of all beside the wall.
    void addRingGlow(Var<Float3>& result, const Float2& slope, const Float& depth)
    {
        auto bright = getPaletteColour(paletteColours, depth * 0.f + 0.2f);

        for (auto i = 0; i < numRings; ++i)
        {
            auto age = var(rings[static_cast<unsigned>(i)]);
            auto ringDepth = var(getRingDepth(min(age.get(), 1.4f)));
            auto fade =
                exp(age.get() * -2.2f) * (1.f - smoothstep(1.0f, 1.3f, age.get()));
            auto point = slope * ringDepth.get() - getPath(ringDepth.get());
            auto across = clamp(length(point) / radius, 0.f, 1.f);
            auto isInFront = smoothstep(-0.1f, 0.3f, depth - ringDepth.get());
            result += bright * (pow(across, 7.f) * fade * isInFront * 0.22f);
        }
    }

    static constexpr auto gap = 0.045f;
    static constexpr auto rowsUntilRepeat = 1024.f;

    ShaderFunction<Float4(Float2)> toWall;
    ShaderFunction<Float(Float2, Float2, Float)> toExit;
    ShaderFunction<Float(Float2, Float2, Float, Float)> trace;
    ShaderFunction<Float3(Float2, Float4, Float)> shade;
    ShaderFunction<Float3(Float2, Float2, Float)> mirrorColour;
    ShaderFunction<Float3(Float2)> traceColour;

    Uniform<InputBuffer> panels;
    Uniform<InputBuffer> rings;
    Uniform<InputBuffer> energies;
    Uniform<InputBuffer> paletteColours;
    Uniform<Float4> pathPhase;
    Uniform<Float> bend;
    Uniform<Float> twist;
    Uniform<Float> sides;
    Uniform<Float> numSegments;
    Uniform<Float> numStrips;
    Uniform<Float> panelDepth;
    Uniform<Float> strips;
    Uniform<Float> haze;
    Uniform<Float> radius;
    Uniform<Float> scroll;
    Uniform<Float> firstRow;
    Uniform<Float> slopeAcross;
    Uniform<Float> slopeUp;
    Uniform<Float> pixelSlope;
    Uniform<Float> lookAcross;
    Uniform<Float> lookUp;
    Uniform<Float> bank;
    Uniform<Float> time;
    Uniform<Float> addedContrast;

    EACP_SHADER(panels,
                rings,
                energies,
                paletteColours,
                pathPhase,
                bend,
                twist,
                sides,
                numSegments,
                numStrips,
                panelDepth,
                strips,
                haze,
                radius,
                scroll,
                firstRow,
                slopeAcross,
                slopeUp,
                pixelSlope,
                lookAcross,
                lookUp,
                bank,
                time,
                addedContrast)
};

} // namespace ShaderVST::TunnelDetail

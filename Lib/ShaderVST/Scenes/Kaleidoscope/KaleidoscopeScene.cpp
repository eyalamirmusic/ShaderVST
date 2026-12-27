#include <ShaderVST/Render/Scene.h>
#include <ShaderVST/Render/ShaderHelpers.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

namespace ShaderVST
{
namespace
{
using namespace eacp::GPU;

constexpr auto mirrors = Control::integer("mirrors", "Mirrors", 2, 16, 6);
constexpr auto detail = Control::slider("detail", "Detail", 1.f, 8.f, 4.f);
constexpr auto fold = Control::percent("fold", "Fold", 0.4f);
constexpr auto zoomSpeed = Control::slider("zoom", "Zoom Speed", -1.f, 1.f, 0.25f);
constexpr auto rotationSpeed =
    Control::slider("rotation", "Rotation Speed", -1.f, 1.f, 0.2f);
constexpr auto lineThickness =
    Control::slider("lines", "Line Thickness", 0.f, 4.f, 1.f);
constexpr auto facetGlow = Control::percent("facetGlow", "Facet Glow", 1.f, 2.f);
constexpr auto beatPunch = Control::percent("punch", "Beat Punch", 0.5f);

constexpr Control controls[] = {mirrors,
                                detail,
                                fold,
                                zoomSpeed,
                                rotationSpeed,
                                lineThickness,
                                facetGlow,
                                beatPunch};

constexpr auto pi = 3.14159265f;
constexpr auto numTones = 32;
constexpr auto mostFolds = 8;
constexpr auto phaseLength = 200.f * pi;

constexpr auto numRings = 8;
constexpr auto numIdentities = 1024.f;
constexpr auto fewestSides = 6;
constexpr auto gemSize = 0.17f;
constexpr auto firstRingSize = 0.075f;
constexpr auto ringGrowth = 0.56f;
constexpr auto oddRingShift = 0.25f;

namespace Motion
{
constexpr auto low = 0u;
constexpr auto mid = 1u;
constexpr auto high = 2u;
constexpr auto all = 3u;
constexpr auto beat = 4u;
constexpr auto phase = 5u;
constexpr auto spin = 6u;
constexpr auto zoom = 7u;
constexpr auto firstRing = 8u;
constexpr auto numValues = 9;
} // namespace Motion

// Slow followers of the music, and the journeys they drive.
struct MotionKernel final : ComputeProgram
{
    MotionKernel() { compile(); }

    void define() override
    {
        auto low = follow(Motion::low, Energy::low);
        auto mid = follow(Motion::mid, Energy::mid);
        follow(Motion::high, Energy::high);
        auto all = follow(Motion::all, Energy::all);

        auto pulse = onsets[static_cast<unsigned>(Analyzer::onsetPulse)];
        auto beat = var(motion[Motion::beat]);
        auto speed = select(pulse > beat.get(), 34.f, 9.f);
        set(Motion::beat, mix(beat.get(), pulse, 1.f - exp(delta * speed * -1.f)));

        auto phase = motion[Motion::phase] + delta * (0.10f + mid * 0.45f);
        set(Motion::phase, getWrapped(phase, phaseLength));

        auto spin = motion[Motion::spin] + delta * spinning * (0.5f + all * 1.2f);
        set(Motion::spin, getWrapped(spin, 2.f * pi));

        auto zoom =
            var(motion[Motion::zoom] + delta * zooming * (0.45f + low * 1.3f));
        auto ring = var(motion[Motion::firstRing] + floor(zoom.get()));
        set(Motion::zoom, fract(zoom.get()));
        set(Motion::firstRing, getWrapped(ring.get(), numIdentities));
    }

    Float follow(unsigned slot, unsigned energy)
    {
        auto next =
            var(mix(motion[slot], energies[energy], 1.f - exp(delta * -1.6f)));
        set(slot, next.get());
        return next.get();
    }

    void set(unsigned slot, const Float& value)
    {
        write(motion, unsignedInteger(slot), value);
    }

    static Float getWrapped(const Float& value, float length)
    {
        return value - floor(value / length) * length;
    }

    Uniform<InputBuffer> energies;
    Uniform<InputBuffer> onsets;
    Uniform<OutputBuffer> motion;
    Uniform<Float> delta;
    Uniform<Float> zooming;
    Uniform<Float> spinning;

    EACP_SHADER(energies, onsets, motion, delta, zooming, spinning)
};

// The light held by the glass of each tone: quick to fill and slow to fade.
struct ToneKernel final : BandShader<ComputeProgram>
{
    explicit ToneKernel(int numBandsToUse)
        : numBands(numBandsToUse)
    {
        compile();
    }

    void define() override
    {
        auto tone = threadId();
        auto from = toFloat(tone) / static_cast<float>(numTones);
        auto to = from + 1.f / static_cast<float>(numTones);
        auto level = sampleLoudestBand(levels, from, to, numBands);

        auto held = var(tones[tone]);
        auto speed = select(level > held.get(), 16.f, 3.2f);
        write(tones, tone, mix(held.get(), level, 1.f - exp(delta * speed * -1.f)));
    }

    int numBands;

    Uniform<InputBuffer> levels;
    Uniform<OutputBuffer> tones;
    Uniform<Float> delta;

    EACP_SHADER(levels, tones, delta)
};

// A rose window of cut glass with a lamp behind it. Rings of panes grow evenly out of
// the gem in the centre, and every line is straight, so that its distance is known in
// pixels. Panes change only underneath a line, which hides the step.
struct KaleidoscopeShader final : ShaderProgram
{
    KaleidoscopeShader() { compile(); }

    void define() override
    {
        auto corner = vertexInput(&ScreenVertex::position);
        auto clip = varying(corner);
        setPosition(float4(corner, 0.f, 1.f));

        auto shortest = min(width, height);
        auto beat = motion[Motion::beat] * punch;
        auto phase = motion[Motion::phase];
        auto swell = var(1.f + beat * 0.11f);

        auto place = var(float2(clip.x() * width, clip.y() * height)
                         / (shortest * swell.get()));
        auto pixel = var(2.f / (shortest * swell.get()));
        auto softness = var(pixel.get() * 0.75f);

        // The mirrors. Few mirrors hold several cells each, so that panes stay compact.
        auto spin = motion[Motion::spin];
        auto start = var(getRotated(place.get(), spin));
        auto radius = var(max(length(start.get()), 1.0e-5f));
        auto angle = var(atan2(start.get().y(), start.get().x()));
        auto sector = 2.f * pi / numMirrors;
        auto turn = angle.get() / sector;
        auto across = var((turn - floor(turn + 0.5f)) * sector);
        auto along = var(abs(across.get()) / wedge);
        auto cell = var(clamp(floor(along.get()), 0.f, cellsPerMirror - 1.f));
        auto isOdd = var(fract(cell.get() * 0.5f) * 2.f);
        auto within = along.get() - cell.get();
        auto local = var(mix(within, 1.f - within, isOdd.get()) * wedge);
        auto handed =
            var(select(across.get() < 0.f, -1.f, 1.f) * (1.f - isOdd.get() * 2.f));
        auto p = var(float2(cos(local.get()), sin(local.get())) * radius.get());

        // With few mirrors the window is an oval, a triangle, a square or a pentagon:
        // each spoke has its own reach, and the edges run straight between them.
        auto firstReach = var(select(cell.get() < 0.5f, reaches.x(), reaches.z()));
        auto lastReach = var(select(cell.get() < 1.5f, reaches.y(), reaches.w()));
        auto reach = var(mix(firstReach.get(),
                             lastReach.get(),
                             smoothstep(0.f, 1.f, local.get() / wedge)));
        auto narrowing = var(firstReach.get() / lastReach.get());

        // The rings: every other edge points outwards between the spokes of the last.
        auto evenSlope = var((narrowing.get() / 0.92f - cos(wedge)) / sin(wedge));
        auto oddSlope = var((narrowing.get() / 1.13f - cos(wedge)) / sin(wedge));
        auto gemSlope = var((narrowing.get() - 1.f) * cos(wedge) / sin(wedge));

        auto inside = var(constant(10.f));
        auto outside = var(constant(10.f));
        auto insideSlope = var(constant(0.f));
        auto outsideSlope = var(constant(0.f));
        auto size = var(constant(firstRingSize));
        auto identity = var(constant(0.f));
        auto isOddRing = var(constant(0.f));
        auto index = var(constant(0.f));

        auto addRing = [&]
        {
            auto number =
                var(motion[Motion::firstRing] - index.get() + numIdentities);
            number =
                number.get() - floor(number.get() / numIdentities) * numIdentities;
            auto odd = var(fract(number.get() * 0.5f) * 2.f);
            auto edge = var(getRingSize(index.get(), odd.get()));
            auto slope = var(mix(evenSlope.get(), oddSlope.get(), odd.get()));
            auto distance = var((p.get().x() + slope.get() * p.get().y()
                                 - edge.get() * firstReach.get())
                                / sqrt(1.f + slope.get() * slope.get()));

            ifThen(
                distance.get() >= 0.f,
                [&]
                {
                    inside = distance.get();
                    insideSlope = slope.get();
                    size = edge.get();
                    identity = number.get();
                    isOddRing = odd.get();
                },
                [&]
                {
                    ifThen(distance.get() * -1.f < outside.get(),
                           [&]
                           {
                               outside = distance.get() * -1.f;
                               outsideSlope = slope.get();
                           });
                });
        };

        forLoop(
            index.get() < static_cast<float>(numRings),
            [&] { index += 1.f; },
            addRing);

        auto fromGem = var(
            (p.get().x() + gemSlope.get() * p.get().y() - firstReach.get() * gemSize)
            / sqrt(1.f + gemSlope.get() * gemSlope.get()));
        auto isGem = var(select(fromGem.get() < 0.f, 1.f, 0.f));
        ifThen(fromGem.get() < 0.f,
               [&]
               {
                   inside = 10.f;
                   outside = 10.f;
                   size = gemSize;
                   identity = 5.f;
                   isOddRing = 0.f;
               });

        // The nearest edges: which way the glass is cut there, and how much of the
        // pixel is lead or a polished ridge.
        auto cut = var(constant(8.f));
        auto seam = var(constant(8.f));
        auto seamWidth = var(constant(1.f));
        auto cutAway = var(float2(constant(0.f), 0.f));
        auto toLead = var(constant(10.f));
        auto leadAway = var(float2(constant(0.f), 0.f));
        auto toRidge = var(constant(10.f));
        auto ridge = var(constant(0.f));

        auto addCut =
            [&](const Float& distance, const Float2& away, const Float& cutWidth)
        {
            auto height = var(distance / cutWidth);
            auto blend = var(softness.get() / cutWidth + 0.02f);
            auto taken = smoothstep(
                blend.get() * -1.f, blend.get(), cut.get() - height.get());
            cutAway = mix(cutAway.get(), away, taken);

            auto gap = var(cut.get() - height.get());
            seam = select(
                gap.get() > 0.f, gap.get(), min(seam.get(), gap.get() * -1.f));
            seamWidth = blend.get();
            cut = min(cut.get(), height.get());
        };

        auto addLead = [&](const Float& distance, const Float2& away)
        {
            auto taken = smoothstep(
                softness.get() * -1.f, softness.get(), toLead.get() - distance);
            leadAway = mix(leadAway.get(), away, taken);
            toLead = min(toLead.get(), distance);
            addCut(distance, away, size.get() * 0.085f);
        };

        auto addRidge =
            [&](const Float& distance, const Float2& away, const Float& weight)
        {
            auto line = getCoverage(distance - softness.get(), softness.get());
            ridge = max(ridge.get(), line * min(weight * 3.f, 1.f));
            toRidge =
                min(toRidge.get(), distance + (1.f - weight) * softness.get() * 8.f);
            addCut(distance + (1.f - weight) * size.get() * 0.2f,
                   away,
                   size.get() * 0.04f);
        };

        addLead(inside.get(), getUnit(insideSlope.get()));
        addLead(outside.get(), getUnit(outsideSlope.get()) * -1.f);
        addLead(abs(fromGem.get()),
                getUnit(gemSlope.get()) * (1.f - isGem.get() * 2.f));

        auto table = var((p.get().x() + evenSlope.get() * p.get().y()
                          - firstReach.get() * (gemSize * 0.56f))
                         / sqrt(1.f + evenSlope.get() * evenSlope.get()));
        auto beyondTable = var(select(table.get() < 0.f, -1.f, 1.f));
        addRidge(abs(table.get()),
                 getUnit(evenSlope.get()) * beyondTable.get(),
                 isGem.get());

        auto toFirstSpoke = p.get().y();
        auto toLastSpoke = sin(wedge) * p.get().x() - cos(wedge) * p.get().y();
        auto firstAway = float2(constant(0.f), 1.f);
        auto lastAway = float2(sin(wedge), cos(wedge) * -1.f);
        auto isStaggered = isOddRing.get() > 0.5f;
        auto leadSpoke = var(select(isStaggered, toFirstSpoke, toLastSpoke));
        auto ridgeSpoke = var(select(isStaggered, toLastSpoke, toFirstSpoke));
        auto leadSpokeAway = var(select(isStaggered, firstAway, lastAway));
        auto ridgeSpokeAway = var(select(isStaggered, lastAway, firstAway));

        ifThen(
            isGem.get() > 0.5f,
            [&]
            {
                addRidge(leadSpoke.get(), leadSpokeAway.get(), constant(1.f));
                addRidge(ridgeSpoke.get(), ridgeSpokeAway.get(), constant(1.f));
            },
            [&]
            {
                addLead(leadSpoke.get(), leadSpokeAway.get());
                addRidge(ridgeSpoke.get(), ridgeSpokeAway.get(), constant(1.f));
            });

        // The facets of a pane: folds of the glass, fewer in the calm outer rings.
        auto seed = var(identity.get() * 1.37f + cell.get() * 3.31f);
        auto middle = mix(mix(1.42f, 1.22f, isOddRing.get()), 0.55f, isGem.get());
        auto q = var(p.get() / size.get()
                     - float2(cos(wedge * 0.5f), sin(wedge * 0.5f))
                           * (middle * (firstReach.get() + lastReach.get()) * 0.5f));
        auto axisX = var(float2(constant(1.f), 0.f));
        auto axisY = var(float2(constant(0.f), 1.f));
        auto tilt = var(float2(beyondTable.get() * isGem.get() * 0.10f, 0.f));
        auto shade = var(getHash(float2(seed.get(), 9.7f)));
        auto wanted =
            var(folds * mix(1.f, 0.55f, smoothstep(0.35f, 1.3f, size.get()))
                * (1.f - isOddRing.get() * 0.35f));
        index = constant(0.f);

        auto addFold = [&]
        {
            auto weight =
                var(clamp(wanted.get() - index.get(), 0.f, 1.f)
                    * smoothstep(8.f, 24.f, size.get() * wedge / pixel.get()));
            ifThen(weight.get() <= 0.f, [&] { breakLoop(); });

            auto chance =
                var(getHash(float2(seed.get() + index.get() * 7.13f, 2.3f)));
            auto other =
                var(getHash(float2(seed.get() + index.get() * 5.71f, 6.1f)));
            auto bend = var(chance.get() * 2.f * pi + (folding - 0.4f) * 2.2f
                            + sin(phase * 0.6f + other.get() * 6.28f) * 0.14f
                            + beat * (other.get() - 0.3f) * 0.35f);
            auto n = var(float2(cos(bend.get()), sin(bend.get())));
            auto offset = (other.get() - 0.35f) * 0.16f;
            auto signedDistance = var(dot(q.get(), n.get()) - offset);
            auto side = var(select(signedDistance.get() < 0.f, -1.f, 1.f));

            auto away = var((axisX.get() * n.get().x() + axisY.get() * n.get().y())
                            * side.get());
            addRidge(
                abs(signedDistance.get()) * size.get(), away.get(), weight.get());

            tilt += away.get() * (weight.get() * 0.17f / (1.f + index.get() * 0.3f));
            shade += side.get() * weight.get() * (0.12f + chance.get() * 0.2f);

            // The mirror image of what lies behind the fold.
            auto behind = var((1.f - side.get()) * 0.5f);
            q -= n.get() * (signedDistance.get() * 2.f * behind.get());
            auto flippedX = n.get().x() * 2.f * behind.get() * side.get() * -1.f;
            auto flippedY = n.get().y() * 2.f * behind.get() * side.get() * -1.f;
            axisX = axisX.get() + away.get() * flippedX;
            axisY = axisY.get() + away.get() * flippedY;
        };

        forLoop(
            index.get() < static_cast<float>(mostFolds),
            [&] { index += 1.f; },
            addFold);

        // Light through the glass, bent by its facets, each colour a little differently.
        auto bevel = var(1.f - smoothstep(0.86f, 1.14f, cut.get()));
        auto rounding = 0.52f - min(cut.get(), 1.f) * 0.26f;
        auto slant = var(tilt.get() - cutAway.get() * (bevel.get() * rounding));
        auto seen = var(p.get() * (1.12f / reach.get()));
        auto petalStart = var((cell.get() + isOdd.get()) * wedge * numMirrors);
        auto petalTurn = var((1.f - isOdd.get() * 2.f) * numMirrors);
        auto behind = [&](float bending)
        {
            return getLightBehind(seen.get() + slant.get() * bending,
                                  petalStart.get(),
                                  petalTurn.get(),
                                  phase);
        };
        auto green = var(behind(1.f));
        auto light = mix(float3(behind(0.9f), green.get(), behind(1.1f)),
                         float3(green.get(), green.get(), green.get()),
                         isGem.get() * 0.85f);

        auto outermost = log(min(length(float2(width, height)) / shortest, 2.4f));
        auto climb = log(size.get() * 1.35f);
        auto innermost = std::log(gemSize);
        auto ringTone =
            var(mix(clamp((outermost - climb) / (outermost - innermost), 0.f, 1.f),
                    1.f,
                    isGem.get()));
        auto tone = var(clamp(
            ringTone.get() + (fract(shade.get() * 1.7f) - 0.5f) * 0.10f, 0.f, 1.f));

        auto glass = var(getPaletteColour(paletteColours, tone.get()));
        auto deep = glass.get() * glass.get();
        auto thickness = 0.5f + 0.5f * cos(shade.get() * 9.f + 2.f);
        auto tinted = mix(mix(deep, glass.get(), 0.15f + thickness * 0.55f),
                          glass.get() * 0.75f + 0.25f,
                          isGem.get());

        // A few panes at a time look straight into the lamp.
        auto gaze = var(0.5f + 0.5f * cos(phase * 0.8f + shade.get() * 11.f));
        auto squared = gaze.get() * gaze.get();
        auto fourth = squared * squared;
        auto open =
            0.09f + squared * 0.36f + fourth * fourth * 4.2f + isGem.get() * 0.35f;
        auto shine =
            0.25f + getShine(sampleBands(tones, tone.get(), numTones)) * 0.65f;
        auto underLead =
            0.45f + 0.55f * smoothstep(0.f, 0.09f, toLead.get() / size.get());
        auto pane = var(tinted * light * (open * shine * underLead * glowing));

        // The room's own lamp, glancing off the polished edges.
        auto facing = angle.get() - handed.get() * local.get() - spin;
        auto getWorld = [&](const Float2& direction)
        {
            return getRotated(float2(direction.x(), direction.y() * handed.get()),
                              facing);
        };
        auto lampAngle = phase * 0.35f + 0.9f;
        auto lamp = var(float2(cos(lampAngle), sin(lampAngle)) * 0.40f);
        auto surface = var(getWorld(slant.get()) + place.get() * 0.22f);
        // Where two cuts meet, the blend between them would sweep past the lamp.
        auto fromSeam =
            smoothstep(seamWidth.get(), seamWidth.get() * 3.f, seam.get());
        auto unbroken =
            smoothstep(softness.get(), softness.get() * 5.f, toRidge.get())
            * mix(1.f, fromSeam, bevel.get());
        auto glint = getGlint(surface.get(), lamp.get(), 150.f) * unbroken;
        auto sheen = getGlint(surface.get(), lamp.get(), 10.f);
        auto sparkle = 0.5f + motion[Motion::high] * 1.6f;
        auto polish = var(glass.get() * 0.7f + 0.3f);
        auto reflected =
            polish.get() * (glint * sparkle * 2.f) + glass.get() * (sheen * 0.05f);

        // The same on both sides of a ridge, or its edges would be jagged.
        auto fromLamp = dot(start.get(), start.get());
        auto ringLight = 0.03f + exp(fromLamp * -2.2f) * 0.16f;
        auto gemLight = 0.7f + exp(fromLamp * -700.f) * 3.f;
        auto ridgeLight =
            (getPaletteColour(paletteColours, ringTone.get()) * 0.8f + 0.2f)
            * (mix(ringLight, gemLight, isGem.get()) * glowing);
        auto cutGlass = mix(pane.get() + reflected, ridgeLight, ridge.get());

        auto drawn =
            var(max(thicknessOfLines
                        * (size.get() * 0.012f + pixel.get() * pixelScale * 0.6f),
                    softness.get()));
        auto isLead = getCoverage(toLead.get() - drawn.get(), softness.get());
        auto roundness = clamp(toLead.get() / drawn.get(), 0.f, 1.f);
        auto leadSurface = getWorld(leadAway.get() * (roundness * -0.8f));
        auto leadLight =
            (glass.get() * 0.6f + 0.4f)
            * (0.004f + getGlint(leadSurface, lamp.get(), 14.f) * 0.10f);

        setFragment(float4(mix(cutGlass, leadLight, isLead), 1.f));
    }

    Float getRingSize(const Float& index, const Float& isOdd)
    {
        auto steps = index + motion[Motion::zoom] + isOdd * oddRingShift;
        return exp(steps * ringGrowth) * firstRingSize;
    }

    Float2 getUnit(const Float& slope)
    {
        return float2(constant(1.f), slope) / sqrt(1.f + slope * slope);
    }

    static Float getGlint(const Float2& surface, const Float2& lamp, float tightness)
    {
        auto miss = surface - lamp;
        return exp(dot(miss, miss) * -tightness);
    }

    // How strongly glass of a tone shines, steady in loud and quiet music alike.
    Float getShine(const Float& level)
    {
        auto even = level / (0.35f + motion[Motion::all] * 0.9f);
        auto squared = even * even;
        return min(squared * squared * 1.6f, 2.2f);
    }

    // The lamp, and a second window out of focus in front of it.
    Float getLightBehind(const Float2& position,
                         const Float& petalStart,
                         const Float& petalTurn,
                         const Float& phase)
    {
        auto distance = var(max(length(position), 0.02f));
        auto turn = petalStart + atan2(position.y(), position.x()) * petalTurn;
        auto wave = cos(log(distance.get()) * 5.f - phase * 0.7f + cos(turn) * 1.3f);
        auto deeper = var(smoothstep(-0.55f, 0.75f, wave));
        auto squared = distance.get() * distance.get();
        auto lamp = exp(squared * -1.5f) * 1.7f + exp(squared * -16.f) * 2.6f;
        return lamp * (0.28f + deeper.get() * 0.72f) + 0.07f + deeper.get() * 0.42f;
    }

    Uniform<InputBuffer> tones;
    Uniform<InputBuffer> motion;
    Uniform<InputBuffer> paletteColours;
    Uniform<Float> numMirrors;
    Uniform<Float> wedge;
    Uniform<Float> cellsPerMirror;
    Uniform<Float4> reaches;
    Uniform<Float> folds;
    Uniform<Float> folding;
    Uniform<Float> thicknessOfLines;
    Uniform<Float> glowing;
    Uniform<Float> punch;
    Uniform<Float> width;
    Uniform<Float> height;
    Uniform<Float> pixelScale;

    EACP_SHADER(tones,
                motion,
                paletteColours,
                numMirrors,
                wedge,
                cellsPerMirror,
                reaches,
                folds,
                folding,
                thicknessOfLines,
                glowing,
                punch,
                width,
                height,
                pixelScale)
};

// How far the window reaches along a direction: a polygon with a corner on each
// mirror, or an oval for two mirrors, which have no polygon.
float getPolygonReach(float mirrorCount, float angle)
{
    if (mirrorCount < 3.f)
        return 1.f / std::hypot(std::cos(angle), 1.8f * std::sin(angle));

    return std::cos(pi / mirrorCount) / std::cos(pi / mirrorCount - angle);
}

// The reach of each spoke from one mirror to the next, 1 on average. A window with a
// single cell between its mirrors is even all round.
eacp::Maths::Vec4 getReaches(float mirrorCount, int cells)
{
    auto reaches = eacp::Maths::Vec4 {1.f, 1.f, 1.f, 1.f};

    if (cells < 2)
        return reaches;

    auto wedge = pi / (mirrorCount * static_cast<float>(cells));
    auto total = 0.f;

    for (auto spoke = 0; spoke <= cells; ++spoke)
    {
        auto isMirror = spoke == 0 || spoke == cells;
        auto& reach = reaches[spoke];
        reach = getPolygonReach(mirrorCount, wedge * static_cast<float>(spoke));
        total += std::log(reach) * (isMirror ? 0.5f : 1.f);
    }

    auto average = std::exp(total / static_cast<float>(cells));

    for (auto spoke = 0; spoke <= cells; ++spoke)
        reaches[spoke] /= average;

    return reaches;
}

struct KaleidoscopeScene final : Scene
{
    void prepare(Device& device,
                 const Analyzer& analyzer,
                 const SceneTarget& target) override
    {
        constexpr auto stillMotion = std::array<float, Motion::numValues> {};
        constexpr auto darkTones = std::array<float, numTones> {};
        motion.emplace(device.makeBuffer(std::span<const float> {stillMotion},
                                         BufferUsage::Storage));
        tones.emplace(device.makeBuffer(std::span<const float> {darkTones},
                                        BufferUsage::Storage));

        motionKernel.energies = analyzer.getEnergies();
        motionKernel.onsets = analyzer.getOnsets();
        motionKernel.motion = *motion;
        motionKernel.prepare(device);

        toneKernel.emplace(analyzer.getOptions().numBands);
        toneKernel->levels = analyzer.getLevels();
        toneKernel->tones = *tones;
        toneKernel->prepare(device);

        shader.setVertices(screenQuad);
        shader.motion = *motion;
        shader.tones = *tones;
        shader.prepare(target.getPipeline());
    }

    void compute(ComputePass& pass, const SceneFrame& frame) override
    {
        motionKernel.delta = frame.delta;
        motionKernel.zooming = frame.controls.getFloat(zoomSpeed);
        motionKernel.spinning = frame.controls.getFloat(rotationSpeed);
        pass.dispatch(motionKernel, 1);

        toneKernel->delta = frame.delta;
        pass.dispatch(*toneKernel, numTones);
    }

    void draw(RenderPass& pass, const SceneFrame& frame) override
    {
        auto& values = frame.controls;
        auto mirrorCount = std::max(std::round(values.getFloat(mirrors)), 2.f);
        auto cells = std::ceil(static_cast<float>(fewestSides) / mirrorCount);

        shader.paletteColours = frame.paletteColours;
        shader.numMirrors = mirrorCount;
        shader.cellsPerMirror = cells;
        shader.reaches = getReaches(mirrorCount, static_cast<int>(cells));
        shader.wedge = pi / (mirrorCount * cells);
        shader.folds = values.getFloat(detail);
        shader.folding = values.getFloat(fold);
        shader.thicknessOfLines = values.getFloat(lineThickness);
        shader.glowing = values.getFloat(facetGlow);
        shader.punch = values.getFloat(beatPunch);
        shader.width = static_cast<float>(frame.width);
        shader.height = static_cast<float>(frame.height);
        shader.pixelScale = frame.pixelScale;
        pass.draw(shader);
    }

    std::optional<Buffer> motion;
    std::optional<Buffer> tones;
    MotionKernel motionKernel;
    std::optional<ToneKernel> toneKernel;
    KaleidoscopeShader shader;
};
} // namespace

const SceneInfo& getKaleidoscopeScene()
{
    static constexpr auto info =
        SceneInfo {.id = "kaleidoscope",
                   .name = "Kaleidoscope",
                   .category = "Fractal",
                   .controls = controls,
                   .create = makeScene<KaleidoscopeScene>,
                   .target = {.multisampled = false, .mostPixels = 4.0e6f}};
    return info;
}

} // namespace ShaderVST

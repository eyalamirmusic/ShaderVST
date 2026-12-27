#pragma once

#include <eacp/GPU/GPU.h>

#include <numbers>

// From the stereo waveform to the points that the beam visits.
namespace ShaderVST::Oscilloscope
{
using namespace eacp::GPU;

enum class Mode
{
    XY,
    Waveform,
    Circle
};

inline constexpr auto numPoints = 4096;
inline constexpr auto pointsPerTrace = numPoints / 2;

// In samples.
inline constexpr auto figureLength = 2048;
inline constexpr auto sweepLength = 1536;
inline constexpr auto earliestTrigger = 256;
inline constexpr auto numTriggers = 2048;
inline constexpr auto shortestWaveform =
    earliestTrigger + numTriggers + sweepLength + 4;

inline constexpr auto numReferencePoints = 64;
inline constexpr auto referenceSpacing = sweepLength / numReferencePoints;

inline constexpr auto figureScale = 0.6f;

namespace BeamState
{
inline constexpr auto trigger = 0u;
inline constexpr auto peak = 1u;
inline constexpr auto numValues = 2;
} // namespace BeamState

class BeamKernel : public ComputeProgram
{
protected:
    using Input = Uniform<InputBuffer>;
    using Output = Uniform<OutputBuffer>;
};

// The mean of both channels without its highs, so that hiss cannot move the trigger.
// Dispatched over the waveform's samples.
struct SmoothKernel final : BeamKernel
{
    static constexpr auto reach = 16;

    explicit SmoothKernel(int numSamplesToUse)
        : numSamples(numSamplesToUse)
    {
        compile();
    }

    void define() override
    {
        auto thread = threadId();
        auto centre = toFloat(thread);
        auto last = static_cast<float>(numSamples - 1);
        auto sum = var(0.f);
        auto offset = var(static_cast<float>(-reach));

        auto addSample = [&]
        {
            sum += waveform[toUInt(clamp(centre + offset.get(), 0.f, last))];
            offset += 1.f;
        };

        loop(offset.get() <= static_cast<float>(reach), addSample);
        write(smooth, thread, sum.get() * (1.f / (2.f * reach + 1.f)));
    }

    int numSamples;

    Input waveform;
    Output smooth;

    EACP_SHADER(waveform, smooth)
};

// How well a sweep starting at each rising zero crossing repeats the last ones.
// Dispatched over numTriggers.
struct TriggerKernel final : BeamKernel
{
    static constexpr auto notRising = -10.f;

    TriggerKernel() { compile(); }

    void define() override
    {
        auto thread = threadId();
        auto start = thread + static_cast<unsigned>(earliestTrigger);
        auto product = var(0.f);
        auto power = var(0.f);
        auto referencePower = var(0.f);
        auto index = var(0u);

        auto compare = [&]
        {
            auto here =
                smooth[start
                       + index.get() * static_cast<unsigned>(referenceSpacing)];
            auto before = reference[index.get()];
            product += here * before;
            power += here * here;
            referencePower += before * before;
            index += 1u;
        };

        auto score = var(notRising);

        auto measure = [&]
        {
            loop(index.get() < static_cast<unsigned>(numReferencePoints), compare);
            score =
                product.get() / sqrt(power.get() * referencePower.get() + 1.0e-12f);
        };

        auto measureIfRising = [&] { ifThen(smooth[start] >= 0.f, measure); };

        ifThen(smooth[start - 1u] < 0.f, measureIfRising);
        write(scores, thread, score.get());
    }

    Input smooth;
    Input reference;
    Output scores;

    EACP_SHADER(smooth, reference, scores)
};

// Each group's best trigger and loudest sample. Dispatched over numGroups.
struct SummaryKernel final : BeamKernel
{
    static constexpr auto numGroups = 64;
    static constexpr auto valuesPerGroup = 3;

    explicit SummaryKernel(int numSamples)
        : samplesPerGroup(numSamples / numGroups)
    {
        compile();
    }

    void define() override
    {
        constexpr auto triggersPerGroup =
            static_cast<unsigned>(numTriggers / numGroups);

        auto group = threadId();
        auto best = var(TriggerKernel::notRising);
        auto trigger = var(0.f);
        auto index = var(group * triggersPerGroup);

        auto compare = [&]
        {
            auto score = scores[index.get()];
            trigger =
                select(score > best.get(),
                       toFloat(index.get()) + static_cast<float>(earliestTrigger),
                       trigger.get());
            best = max(best.get(), score);
            index += 1u;
        };

        loop(index.get() < (group + 1u) * triggersPerGroup, compare);

        auto groupSize = static_cast<unsigned>(samplesPerGroup);
        auto loudest = var(0.f);
        auto sample = var(group * groupSize);

        auto measure = [&]
        {
            auto left = stereo[sample.get() * 2u];
            auto right = stereo[sample.get() * 2u + 1u];
            auto figure = (abs(left) + abs(right)) * figureScale;
            loudest =
                max(loudest.get(),
                    select(isFigure > 0.5f, figure, max(abs(left), abs(right))));
            sample += 1u;
        };

        loop(sample.get() < (group + 1u) * groupSize, measure);

        auto first = group * static_cast<unsigned>(valuesPerGroup);
        write(summaries, first, best.get());
        write(summaries, first + 1u, trigger.get());
        write(summaries, first + 2u, loudest.get());
    }

    int samplesPerGroup;

    Input stereo;
    Input scores;
    Output summaries;
    Uniform<Float> isFigure;

    EACP_SHADER(stereo, scores, summaries, isFigure)
};

// Dispatched once.
struct StateKernel final : BeamKernel
{
    StateKernel() { compile(); }

    void define() override
    {
        auto first = threadId();
        auto best = var(TriggerKernel::notRising + 1.f);
        auto trigger = var(state[BeamState::trigger]);
        auto loudest = var(0.f);
        auto group = var(0u);

        auto compare = [&]
        {
            auto summary =
                group.get() * static_cast<unsigned>(SummaryKernel::valuesPerGroup);
            auto score = summaries[summary];
            trigger =
                select(score > best.get(), summaries[summary + 1u], trigger.get());
            best = max(best.get(), score);
            loudest = max(loudest.get(), summaries[summary + 2u]);
            group += 1u;
        };

        loop(group.get() < static_cast<unsigned>(SummaryKernel::numGroups), compare);

        auto held = state[BeamState::peak];
        auto kept = select(loudest.get() > held, attackKept, releaseKept);
        auto peak = min(mix(loudest.get(), held, kept), 100.f);

        write(state,
              first,
              clamp(trigger.get(),
                    static_cast<float>(earliestTrigger),
                    static_cast<float>(earliestTrigger + numTriggers)));
        write(state, first + BeamState::peak, peak);
    }

    Input summaries;
    Output state;
    Uniform<Float> attackKept;
    Uniform<Float> releaseKept;

    EACP_SHADER(summaries, state, attackKept, releaseKept)
};

// Dispatched over numReferencePoints.
struct ReferenceKernel final : BeamKernel
{
    ReferenceKernel() { compile(); }

    void define() override
    {
        auto thread = threadId();
        auto start = toUInt(state[BeamState::trigger]);
        auto now = smooth[start + thread * static_cast<unsigned>(referenceSpacing)];
        write(reference, thread, mix(now, reference[thread], kept));
    }

    Input smooth;
    Input state;
    Output reference;
    Uniform<Float> kept;

    EACP_SHADER(smooth, state, reference, kept)
};

// Four floats a point: its place, where 1 is half of the picture's shorter side and y
// is up, then the beam's strength and the trace, 0 or 1. Dispatched over numPoints.
struct TraceKernel final : BeamKernel
{
    static constexpr auto fullTurn = 2.f * std::numbers::pi_v<float>;
    static constexpr auto sweepHeight = 0.7f;
    static constexpr auto circleRadius = 0.52f;
    static constexpr auto circleReach = 0.46f;

    explicit TraceKernel(int numSamplesToUse)
        : numSamples(numSamplesToUse)
    {
        compile();
    }

    void define() override
    {
        auto thread = threadId();
        auto peak = var(state[BeamState::peak]);
        auto adapted = clamp(0.85f / max(peak.get(), 0.001f), 0.5f, 5.f);
        auto gain = var(mix(1.f, adapted, autoGain) * zoom);
        auto idle = var(1.f - smoothstep(0.004f, 0.04f, peak.get()));

        auto x = var(0.f);
        auto y = var(0.f);
        auto strength = var(1.f);
        auto trace = var(0.f);

        auto traceFigure = [&]
        {
            auto along = toFloat(thread) * (1.f / (numPoints - 1.f));
            auto position = var(static_cast<float>(numSamples - figureLength - 3)
                                + along * static_cast<float>(figureLength));
            auto left = var(getSample(position.get(), unsignedInteger(0u)));
            auto right = var(getSample(position.get(), unsignedInteger(1u)));
            auto turn = along * fullTurn;

            x = (right.get() - left.get()) * figureScale * gain.get()
                + sin(turn * 3.f + drift) * idle.get() * 0.42f;
            y = (right.get() + left.get()) * figureScale * gain.get()
                + sin(turn * 2.f + drift * 2.f) * idle.get() * 0.42f;

            auto ends = smoothstep(0.f, 0.35f, along)
                        * (1.f - smoothstep(0.97f, 1.f, along));
            strength = mix(ends, 1.f, idle.get());
        };

        auto traceSweep = [&]
        {
            auto channel = thread / static_cast<unsigned>(pointsPerTrace);
            auto along = toFloat(thread % static_cast<unsigned>(pointsPerTrace))
                         * (1.f / (pointsPerTrace - 1.f));
            auto position = var(state[BeamState::trigger]
                                + along * static_cast<float>(sweepLength));
            auto turn = along * fullTurn;
            auto seam = smoothstep(0.86f, 1.f, along) * isCircle;
            auto earlier = getSample(
                position.get() - static_cast<float>(sweepLength) * isCircle,
                channel);
            auto ripple = sin(turn * 3.f - drift * 2.f) * idle.get() * 0.06f;
            auto height = var(mix(getSample(position.get(), channel), earlier, seam)
                                  * gain.get()
                              + ripple);

            auto radius =
                circleRadius + saturatingTanh(height.get() * 0.8f) * circleReach;
            x = select(isCircle > 0.5f,
                       sin(turn) * radius,
                       (along * 2.f - 1.f) * sweepReach);
            y = select(
                isCircle > 0.5f, cos(turn) * radius, height.get() * sweepHeight);
            trace = toFloat(channel);
        };

        ifThen(isFigure > 0.5f, traceFigure, traceSweep);

        auto first = thread * 4u;
        auto turnedX = x.get() * cosine - y.get() * sine;
        auto turnedY = x.get() * sine + y.get() * cosine;
        write(points, first, clamp(turnedX, -20.f, 20.f));
        write(points, first + 1u, clamp(turnedY, -20.f, 20.f));
        write(points, first + 2u, strength.get());
        write(points, first + 3u, trace.get());
    }

    // Between samples along a cubic, which leaves no corners.
    Float getSample(const Float& position, const UInt& channel)
    {
        auto last = static_cast<float>(numSamples - 1);
        auto below = floor(position);
        auto t = position - below;

        auto at = [&](float offset)
        { return stereo[toUInt(clamp(below + offset, 0.f, last)) * 2u + channel]; };

        auto before = at(-1.f);
        auto from = at(0.f);
        auto to = at(1.f);
        auto after = at(2.f);

        auto cubic = (from - to) * 3.f + after - before;
        auto square = before * 2.f - from * 5.f + to * 4.f - after;
        return from + ((cubic * t + square) * t + (to - before)) * t * 0.5f;
    }

    int numSamples;

    Input stereo;
    Input state;
    Output points;
    Uniform<Float> isFigure;
    Uniform<Float> isCircle;
    Uniform<Float> autoGain;
    Uniform<Float> zoom;
    Uniform<Float> cosine;
    Uniform<Float> sine;
    Uniform<Float> sweepReach;
    Uniform<Float> drift;

    EACP_SHADER(stereo,
                state,
                points,
                isFigure,
                isCircle,
                autoGain,
                zoom,
                cosine,
                sine,
                sweepReach,
                drift)
};

} // namespace ShaderVST::Oscilloscope

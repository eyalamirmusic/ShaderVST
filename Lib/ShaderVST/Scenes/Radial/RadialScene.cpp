#include "RadialShaders.h"

#include <ShaderVST/Render/Scene.h>

#include <algorithm>
#include <cmath>
#include <optional>
#include <span>
#include <vector>

namespace ShaderVST
{
namespace
{
using namespace eacp::GPU;
using namespace Radial;

constexpr auto symmetry = Control::integer("symmetry", "Symmetry", 2, 16, 6);
constexpr auto ripples = Control::percent("ripples", "Ripples", 1.f, 2.f);
constexpr auto twist = Control::slider("twist", "Twist", -4.f, 4.f, 0.6f);
constexpr auto rotation =
    Control::slider("rotation", "Rotation", -8.f, 8.f, 0.7f).withUnit("rpm");
constexpr auto crown = Control::percent("crown", "Crown", 1.f, 1.6f);
constexpr auto core = Control::percent("core", "Core", 1.f, 1.35f);
constexpr auto waveform = Control::percent("waveform", "Waveform", 1.f, 1.35f);
constexpr auto stars = Control::percent("stars", "Stars", 1.f, 2.f);

constexpr Control controls[] = {
    symmetry, ripples, twist, rotation, crown, core, waveform, stars};

constexpr auto farthestReach = 4.4f;
constexpr auto pointsPerBar = 5.5f;
constexpr auto fewestBars = 4;
constexpr auto mostBars = 40;
constexpr auto contourSeconds = 0.035f;
constexpr auto starsAround = 36.f;

constexpr auto uncrowdedFolds = 6.f;
constexpr auto untangledTwist = 1.f;
constexpr auto mostSmoothing = 4.f;
constexpr auto pointsPerKnot = 3.5f;

// How far a value is from start to end, from 0 to 1.
float getPart(float value, float start, float end)
{
    return std::clamp((value - start) / (end - start), 0.f, 1.f);
}

// From 0, while at most one of the ripples, the twist and the crown is high, to 1
// when all of them are at their highest.
float getTangling(const ControlValues& values)
{
    auto rippling = getPart(values.getFloat(ripples), 1.f, ripples.max);
    auto twisting =
        getPart(std::abs(values.getFloat(twist)), untangledTwist, twist.max);
    auto crowning = getPart(values.getFloat(crown), 1.f, crown.max);

    return getPart(rippling + twisting + crowning, 1.f, 3.f);
}

// From 0, up to the default symmetry, to 1 at the highest.
float getFolding(const ControlValues& values)
{
    return getPart(values.getFloat(symmetry), uncrowdedFolds, symmetry.max);
}

float getCrowding(const ControlValues& values)
{
    return 1.f - (1.f - getFolding(values)) * (1.f - getTangling(values));
}

// Wide enough that the curves have no detail finer than a few points.
float getSmoothing(const ControlValues& values, float pointsPerLength)
{
    auto forCrowding = 1.f + (mostSmoothing - 1.f) * getCrowding(values);
    auto foldPoints =
        std::max(pointsPerLength, 1.f) * pi / values.getFloat(symmetry);
    auto forSize = pointsPerKnot * static_cast<float>(numKnots) / foldPoints;
    return std::clamp(std::max(forCrowding, forSize), 1.f, mostSmoothing);
}

// Many folds dim what is above 100%. Tangling brightens it, as wider curves are
// dimmer.
float getCalmedRipples(const ControlValues& values)
{
    auto amount = values.getFloat(ripples);
    auto normal = std::min(amount, 1.f);
    auto folding = getFolding(values);
    auto gain = 1.f - 0.6f * folding + (1.f - folding) * getTangling(values);
    return normal + (amount - normal) * gain;
}

double getWrapped(double value, double period)
{
    return value - std::floor(value / period) * period;
}

// Few enough for the waveform to stay readable, and in step with the other layers.
int getContourFolds(int folds)
{
    for (auto candidate = 4; candidate > 1; --candidate)
        if (candidate < folds && folds % candidate == 0)
            return candidate;

    return 1;
}

struct RadialScene final : Scene
{
    void prepare(Device& device,
                 const Analyzer& analyzer,
                 const SceneTarget& targetToUse) override
    {
        target = targetToUse;

        auto& options = analyzer.getOptions();
        numRows = options.numHistoryRows;
        rowSeconds = options.historyRowSeconds;

        knots = makeBuffer(device, numRows * numKnots, 0.f);
        trigger = makeBuffer(device, 1, 0.f);
        contour = makeBuffer(device, numContourPoints, 0.f);
        waves = makeBuffer(device, numWaves, longestWaveSeconds);

        knotsKernel.emplace(options.numBands, numRows);
        knotsKernel->history = analyzer.getHistory();
        knotsKernel->knots = *knots;
        knotsKernel->prepare(device);

        triggerKernel.waveform = analyzer.getWaveform();
        triggerKernel.trigger = *trigger;
        triggerKernel.prepare(device);

        contourKernel.emplace(options.fftSize);
        contourKernel->waveform = analyzer.getWaveform();
        contourKernel->trigger = *trigger;
        contourKernel->contour = *contour;
        contourKernel->prepare(device);

        wavesKernel.onsets = analyzer.getOnsets();
        wavesKernel.ages = *waves;
        wavesKernel.prepare(device);

        crownShader.emplace(options.numBands);
        crownShader->setVertices(screenQuad);
        crownShader->levels = analyzer.getLevels();

        heartShader.setVertices(screenQuad);
        heartShader.energies = analyzer.getEnergies();
        heartShader.onsets = analyzer.getOnsets();
        heartShader.contour = *contour;

        prepareLayers(analyzer, false);
    }

    void prepareLayers(const Analyzer& analyzer, bool isClear)
    {
        backdropShader.emplace(numRows, isClear);
        backdropShader->setVertices(screenQuad);
        backdropShader->energies = analyzer.getEnergies();
        backdropShader->knots = *knots;
        backdropShader->waves = *waves;
        backdropShader->prepare(target.getPipeline());

        crownShader->prepare(target.getPipeline(
            isClear ? BlendMode::AlphaBlendOntoTransparent : BlendMode::AlphaBlend));
        heartShader.prepare(isClear ? getLightPipeline()
                                    : target.getPipeline(BlendMode::Additive));
    }

    // Adds colour, and leaves the alpha to what the light falls on.
    RenderPipelineDescriptor getLightPipeline() const
    {
        auto descriptor = target.getPipeline(BlendMode::Additive);
        auto blend = blendStateFor(BlendMode::Additive);
        blend.sourceAlpha = BlendFactor::Zero;
        descriptor.blend = blend;
        return descriptor;
    }

    void compute(ComputePass& pass, const SceneFrame& frame) override
    {
        auto newest = frame.analyzer.getNewestHistoryRow();
        auto pointsPerLength =
            static_cast<float>(std::min(frame.width, frame.height)) * 0.5f
            / frame.pixelScale;
        auto smoothing = getSmoothing(frame.controls, pointsPerLength);

        if (smoothing != usedSmoothing)
            smoothedRow = -1;

        usedSmoothing = smoothing;

        auto numNewRows = getNumRowsToSmooth(newest, frame.time);
        auto firstRow = (newest + numRows - numNewRows + 1) % numRows;

        knotsKernel->smoothing = smoothing;
        knotsKernel->firstRow = static_cast<unsigned>(firstRow);
        contourKernel->kept = std::exp(-frame.delta / contourSeconds);
        wavesKernel.delta = frame.delta;

        pass.dispatch(*knotsKernel, numNewRows * numKnots);
        pass.dispatch(triggerKernel, 1);
        pass.dispatch(wavesKernel, 1);
        pass.barrier();
        pass.dispatch(*contourKernel, numContourPoints);
        pass.barrier();
    }

    // The newest row of the last frame has changed since, so it is among them.
    int getNumRowsToSmooth(int newest, float time)
    {
        auto elapsedRows =
            rowSeconds > 0.0 ? (time - smoothedTime) / rowSeconds : 0.0;
        auto isBehind = smoothedRow < 0 || elapsedRows < 0.0
                        || elapsedRows > static_cast<double>(numRows / 2);
        auto numNewRows =
            isBehind ? numRows : (newest - smoothedRow + numRows) % numRows + 1;

        smoothedRow = newest;
        smoothedTime = time;
        return numNewRows;
    }

    void draw(RenderPass& pass, const SceneFrame& frame) override
    {
        auto& values = frame.controls;
        auto delta = static_cast<double>(frame.delta);

        turned = getWrapped(turned + delta * values.getFloat(rotation) / 60.0, 1.0);
        drifted = getWrapped(drifted + delta * 0.7, 2.0 * pi);
        starsFlown = getWrapped(starsFlown + delta * 1.1, starRows);

        if (backdropShader->isClear != frame.transparentBackground)
            prepareLayers(frame.analyzer, frame.transparentBackground);

        setBackdrop(frame);
        setCrown(frame);
        setHeart(frame);

        pass.draw(*backdropShader);
        pass.draw(*crownShader);
        pass.draw(heartShader);
    }

    void setLayer(LayerShader& shader, const SceneFrame& frame, float reach)
    {
        auto width = static_cast<float>(frame.width);
        auto height = static_cast<float>(frame.height);
        auto pixelsPerLength = std::min(width, height) * 0.5f;

        shader.paletteColours = frame.paletteColours;
        shader.reach = reach;
        shader.halfWidth = width * 0.5f / pixelsPerLength;
        shader.halfHeight = height * 0.5f / pixelsPerLength;
        shader.pixelsPerLength = pixelsPerLength;
        shader.pixelScale = frame.pixelScale;
        shader.folds = frame.controls.getFloat(symmetry);
        shader.turn = static_cast<float>(turned);
        shader.time = frame.time;
    }

    void setBackdrop(const SceneFrame& frame)
    {
        auto& values = frame.controls;
        auto& shader = *backdropShader;
        auto folds = values.getFloat(symmetry);
        auto aspect = frame.getAspect();
        auto diagonal = std::hypot(std::max(aspect, 1.f / aspect), 1.f);
        auto reach = std::min(diagonal, farthestReach);

        setLayer(shader, frame, farthestReach);
        shader.rippling = getCalmedRipples(values);
        shader.crowding = getCrowding(values);
        shader.clearing = getTangling(values);
        shader.crownHeight = tallestBar * values.getFloat(crown);
        shader.starry = values.getFloat(stars);
        shader.starColumns = std::max(std::round(starsAround / folds), 2.f);
        shader.starFlow = static_cast<float>(starsFlown);
        shader.rowsPerLength = static_cast<float>(numRows) / (reach - ringRadius);
        shader.twistPerRow =
            values.getFloat(twist) / (static_cast<float>(numRows) * folds);

        auto newest = frame.analyzer.getNewestHistoryRow();
        auto progress = static_cast<float>(frame.analyzer.getHistoryRowProgress());
        auto rowsSinceRipple = newest % rowsPerRipple;

        shader.newestRow = static_cast<float>(newest);
        shader.rowProgress = progress;
        shader.newestRippleRow = static_cast<float>(newest - rowsSinceRipple);
        shader.newestRippleAge = static_cast<float>(rowsSinceRipple) + progress;
    }

    void setCrown(const SceneFrame& frame)
    {
        auto& shader = *crownShader;
        auto size = frame.controls.getFloat(crown);
        auto points = static_cast<float>(std::min(frame.width, frame.height)) * 0.5f
                      / frame.pixelScale;
        auto wedgePoints =
            points * ringRadius * pi / frame.controls.getFloat(symmetry);
        auto numBars = std::clamp(
            static_cast<int>(wedgePoints / pointsPerBar), fewestBars, mostBars);
        auto roundEnd = wedgePoints / static_cast<float>(numBars) + 4.f;

        setLayer(shader,
                 frame,
                 ringRadius + tallestBar * size + roundEnd / std::max(points, 1.f));
        shader.numBars = static_cast<float>(numBars);
        shader.crownSize = size;
    }

    void setHeart(const SceneFrame& frame)
    {
        auto& values = frame.controls;
        auto folds = values.getInt(symmetry);

        setLayer(heartShader, frame, ringRadius * 1.35f);
        heartShader.contourFolds = static_cast<float>(getContourFolds(folds));
        heartShader.coreSize = std::max(values.getFloat(core), 0.05f);
        heartShader.waving = values.getFloat(waveform);
        heartShader.drifting = static_cast<float>(drifted);
    }

    static Buffer makeBuffer(Device& device, int numFloats, float value)
    {
        auto values = std::vector<float>(static_cast<std::size_t>(numFloats), value);
        return device.makeBuffer(std::span<const float> {values},
                                 BufferUsage::Storage);
    }

    SceneTarget target;
    int numRows = 0;
    double rowSeconds = 0.0;
    int smoothedRow = -1;
    float smoothedTime = 0.f;
    float usedSmoothing = 0.f;

    double turned = 0.0;
    double drifted = 0.0;
    double starsFlown = 0.0;

    std::optional<Buffer> knots;
    std::optional<Buffer> trigger;
    std::optional<Buffer> contour;
    std::optional<Buffer> waves;

    std::optional<KnotsKernel> knotsKernel;
    TriggerKernel triggerKernel;
    std::optional<ContourKernel> contourKernel;
    WavesKernel wavesKernel;

    std::optional<BackdropShader> backdropShader;
    std::optional<CrownShader> crownShader;
    HeartShader heartShader;
};
} // namespace

const SceneInfo& getRadialScene()
{
    static constexpr auto info = SceneInfo {.id = "radial",
                                            .name = "Radial",
                                            .category = "2D",
                                            .controls = controls,
                                            .create = makeScene<RadialScene>,
                                            .target = {.multisampled = false},
                                            .transparency = Transparency::Coverage};
    return info;
}

} // namespace ShaderVST

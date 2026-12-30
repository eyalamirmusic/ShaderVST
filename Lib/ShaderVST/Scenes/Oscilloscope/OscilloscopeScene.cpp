#include "TubeShaders.h"

#include <ShaderVST/Render/Scene.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

namespace ShaderVST
{
namespace
{
using namespace eacp::GPU;
using namespace Oscilloscope;

constexpr std::string_view modes[] = {"XY", "Waveform", "Circle"};

constexpr auto mode = Control::choice("mode", "Mode", modes, 2);
constexpr auto persistence =
    Control::slider("persistence", "Persistence", 0.02f, 4.f, 0.35f)
        .withUnit("s")
        .withSkew(2.5f)
        .withDecimals(2);
constexpr auto beamWidth =
    Control::slider("beamWidth", "Beam Width", 0.6f, 8.f, 1.8f).withSkew(2.f);
constexpr auto intensity = Control::percent("intensity", "Intensity", 1.f, 3.f);
constexpr auto zoom = Control::percent("zoom", "Zoom", 1.f, 4.f).withSkew(2.f);
constexpr auto autoGain = Control::toggle("autoGain", "Auto Gain", true);
constexpr auto graticule = Control::percent("graticule", "Graticule", 0.5f);
constexpr auto curvature = Control::percent("curvature", "Curvature", 0.4f);
constexpr auto rotation =
    Control::slider("rotation", "Rotation", -180.f, 180.f, 0.f).withDecimals(0);

constexpr Control controls[] = {mode,
                                persistence,
                                beamWidth,
                                intensity,
                                zoom,
                                autoGain,
                                graticule,
                                curvature,
                                rotation};

constexpr auto fullTurn = 2.0 * std::numbers::pi;
constexpr auto driftPerSecond = 0.35;
constexpr auto fullCurvature = 0.22f;
constexpr auto fullGraticule = 2.f;
constexpr auto figureStrength = 0.7f;
constexpr auto peakAttackSeconds = 0.04f;
constexpr auto peakReleaseSeconds = 0.7f;
constexpr auto referenceSeconds = 0.12f;

float getKept(float delta, float seconds)
{
    return std::exp(-delta / seconds);
}

Buffer makeFloats(Device& device, int count)
{
    auto values = std::vector<float>(static_cast<std::size_t>(count), 0.f);
    return device.makeBuffer(std::span<const float> {values}, BufferUsage::Storage);
}

RenderPipelineDescriptor getLightPipeline(BlendMode blend)
{
    auto descriptor = RenderPipelineDescriptor {};
    descriptor.colorFormat = PixelFormat::RGBA16Float;
    descriptor.blendMode = blend;
    return descriptor;
}

struct OscilloscopeScene final : Scene
{
    struct Tube
    {
        Tube(Device& device,
             const Analyzer& analyzer,
             const SceneTarget& targetToUse)
            : target(targetToUse)
            , numSamples(analyzer.getOptions().fftSize)
            , smooth(makeFloats(device, numSamples))
            , scores(makeFloats(device, numTriggers))
            , summaries(makeFloats(
                  device, SummaryKernel::numGroups * SummaryKernel::valuesPerGroup))
            , reference(makeFloats(device, numReferencePoints))
            , state(makeFloats(device, BeamState::numValues))
            , points(makeFloats(device, numPoints * 4))
            , smoothKernel(numSamples)
            , summaryKernel(numSamples)
            , traceKernel(numSamples)
        {
            smoothKernel.waveform = analyzer.getWaveform();
            smoothKernel.smooth = smooth;
            triggerKernel.smooth = smooth;
            triggerKernel.reference = reference;
            triggerKernel.scores = scores;
            summaryKernel.stereo = analyzer.getStereoWaveform();
            summaryKernel.scores = scores;
            summaryKernel.summaries = summaries;
            stateKernel.summaries = summaries;
            stateKernel.state = state;
            referenceKernel.smooth = smooth;
            referenceKernel.state = state;
            referenceKernel.reference = reference;
            traceKernel.stereo = analyzer.getStereoWaveform();
            traceKernel.state = state;
            traceKernel.points = points;

            smoothKernel.prepare();
            triggerKernel.prepare();
            summaryKernel.prepare();
            stateKernel.prepare();
            referenceKernel.prepare();
            traceKernel.prepare();

            beamShader.setVertices(screenQuad);
            beamShader.points = points;
            beamShader.prepare(getLightPipeline(BlendMode::Additive));
            phosphorShader.setVertices(screenQuad);
            phosphorShader.prepare(getLightPipeline(BlendMode::None));
            makeGlass(analyzer, false);
        }

        void makeGlass(const Analyzer& analyzer, bool isClear)
        {
            glassShader.emplace(isClear);
            glassShader->setVertices(screenQuad);
            glassShader->energies = analyzer.getEnergies();
            glassShader->prepare(target.getPipeline());
        }

        SceneTarget target;
        int numSamples;

        Buffer smooth;
        Buffer scores;
        Buffer summaries;
        Buffer reference;
        Buffer state;
        Buffer points;

        SmoothKernel smoothKernel;
        TriggerKernel triggerKernel;
        SummaryKernel summaryKernel;
        StateKernel stateKernel;
        ReferenceKernel referenceKernel;
        TraceKernel traceKernel;

        BeamShader beamShader;
        PhosphorShader phosphorShader;
        std::optional<GlassShader> glassShader;
    };

    struct Light
    {
        Light(Device& device, const TextureDescriptor& descriptor)
            : beam(device.makeTexture(descriptor))
            , phosphor(device.makeTexture(descriptor))
            , nextPhosphor(device.makeTexture(descriptor))
        {
        }

        Texture beam;
        Texture phosphor;
        Texture nextPhosphor;
    };

    void prepare(Device& deviceToUse,
                 const Analyzer& analyzer,
                 const SceneTarget& target) override
    {
        if (analyzer.getOptions().fftSize < shortestWaveform)
            throw std::invalid_argument("The oscilloscope needs a longer waveform");

        device = &deviceToUse;
        tube.emplace(deviceToUse, analyzer, target);
    }

    void compute(ComputePass& pass, const SceneFrame& frame) override
    {
        auto& values = frame.controls;
        auto currentMode = values.getChoice<Mode>(mode);
        auto isFigure = currentMode == Mode::XY ? 1.f : 0.f;
        auto isCircle = currentMode == Mode::Circle ? 1.f : 0.f;

        drift = std::fmod(drift + frame.delta * driftPerSecond, fullTurn);

        auto angle = values.getFloat(rotation) * std::numbers::pi_v<float> / 180.f;
        auto cosine = std::cos(angle);
        auto sine = std::sin(angle);

        if (currentMode != Mode::XY)
        {
            pass.dispatch(tube->smoothKernel, tube->numSamples);
            pass.dispatch(tube->triggerKernel, numTriggers);
        }

        tube->summaryKernel.isFigure = isFigure;
        pass.dispatch(tube->summaryKernel, SummaryKernel::numGroups);

        auto& state = tube->stateKernel;
        state.attackKept = getKept(frame.delta, peakAttackSeconds);
        state.releaseKept = getKept(frame.delta, peakReleaseSeconds);
        pass.dispatch(state, 1);

        if (currentMode != Mode::XY)
        {
            tube->referenceKernel.kept = getKept(frame.delta, referenceSeconds);
            pass.dispatch(tube->referenceKernel, numReferencePoints);
        }

        auto& trace = tube->traceKernel;
        trace.isFigure = isFigure;
        trace.isCircle = isCircle;
        trace.autoGain = values.getSwitch(autoGain);
        trace.zoom = values.getFloat(zoom);
        trace.cosine = cosine;
        trace.sine = sine;
        trace.sweepReach = getSweepReach(frame, cosine, sine);
        trace.drift = static_cast<float>(drift);
        pass.dispatch(trace, numPoints);
    }

    void render(Frame& frame,
                const Texture& target,
                const SceneFrame& sceneFrame) override
    {
        resize(frame, sceneFrame);

        {
            auto pass = frame.beginCompute("Beam");
            compute(pass, sceneFrame);
        }

        drawBeam(frame, sceneFrame);
        exposePhosphor(frame, sceneFrame);
        drawGlass(frame, target, sceneFrame);
    }

    void drawBeam(Frame& frame, const SceneFrame& sceneFrame)
    {
        auto& values = sceneFrame.controls;
        auto isFigure = values.getChoice<Mode>(mode) == Mode::XY;
        auto& shader = tube->beamShader;
        shader.halfSize = getHalfSize(sceneFrame);
        shader.halfSide = getHalfSide(sceneFrame);
        shader.spot = std::max(
            values.getFloat(beamWidth) * 0.5f * sceneFrame.pixelScale, 0.6f);
        shader.strength =
            values.getFloat(intensity) * (isFigure ? figureStrength : 1.f);
        shader.slowest = isFigure ? 2.4f : 0.6f;
        shader.pointsInTrace =
            static_cast<float>(isFigure ? numPoints : pointsPerTrace);

        auto pass = frame.beginPass(light->beam, {.label = "Beam Light"});
        pass.drawInstanced(shader, numPoints);
    }

    void exposePhosphor(Frame& frame, const SceneFrame& sceneFrame)
    {
        auto& shader = tube->phosphorShader;
        shader.phosphor = light->phosphor;
        shader.beam = light->beam;
        shader.delta = sceneFrame.delta;
        shader.kept =
            getKept(sceneFrame.delta, sceneFrame.controls.getFloat(persistence));

        {
            auto pass = frame.beginPass(light->nextPhosphor, {.label = "Phosphor"});
            pass.draw(shader);
        }

        std::swap(light->phosphor, light->nextPhosphor);
    }

    void drawGlass(Frame& frame, const Texture& target, const SceneFrame& sceneFrame)
    {
        auto& values = sceneFrame.controls;
        auto currentMode = values.getChoice<Mode>(mode);

        if (tube->glassShader->isClear != sceneFrame.transparentBackground)
            tube->makeGlass(sceneFrame.analyzer, sceneFrame.transparentBackground);

        auto& shader = *tube->glassShader;
        shader.phosphor = light->phosphor;
        shader.beam = light->beam;
        shader.paletteColours = sceneFrame.paletteColours;
        shader.halfSize = getHalfSize(sceneFrame);
        shader.halfSide = getHalfSide(sceneFrame);
        shader.pixelScale = sceneFrame.pixelScale;
        shader.persistence = values.getFloat(persistence);
        shader.etched = values.getFloat(graticule) * fullGraticule;
        shader.curvature = values.getFloat(curvature) * fullCurvature;
        shader.isFigure = currentMode == Mode::XY ? 1.f : 0.f;
        shader.isCircle = currentMode == Mode::Circle ? 1.f : 0.f;

        auto pass = frame.beginPass(target, {.label = "Glass"});
        pass.draw(shader);
    }

    void resize(Frame& frame, const SceneFrame& sceneFrame)
    {
        if (light && light->beam.width() == sceneFrame.width
            && light->beam.height() == sceneFrame.height)
            return;

        auto descriptor = TextureDescriptor {};
        descriptor.format = TextureFormat::RGBA16Float;
        descriptor.renderTarget = true;
        descriptor.width = sceneFrame.width;
        descriptor.height = sceneFrame.height;
        light.emplace(*device, descriptor);

        auto clearing = frame.beginPass(light->phosphor);
    }

    static std::array<float, 2> getHalfSize(const SceneFrame& frame)
    {
        return {static_cast<float>(frame.width) * 0.5f,
                static_cast<float>(frame.height) * 0.5f};
    }

    static float getHalfSide(const SceneFrame& frame)
    {
        return static_cast<float>(std::min(frame.width, frame.height)) * 0.5f;
    }

    // Half the length of a line through the centre that ends at the picture's edges.
    static float getSweepReach(const SceneFrame& frame, float cosine, float sine)
    {
        auto [halfWidth, halfHeight] = getHalfSize(frame);
        auto across = halfWidth / std::max(std::abs(cosine), 0.001f);
        auto up = halfHeight / std::max(std::abs(sine), 0.001f);
        return std::min(across, up) / getHalfSide(frame);
    }

    Device* device = nullptr;
    std::optional<Tube> tube;
    std::optional<Light> light;
    double drift = 0.0;
};
} // namespace

const SceneInfo& getOscilloscopeScene()
{
    static constexpr auto info = SceneInfo {.id = "oscilloscope",
                                            .name = "Oscilloscope",
                                            .category = "2D",
                                            .controls = controls,
                                            .create = makeScene<OscilloscopeScene>,
                                            .target = {.multisampled = false},
                                            .transparency = Transparency::Light};
    return info;
}

} // namespace ShaderVST

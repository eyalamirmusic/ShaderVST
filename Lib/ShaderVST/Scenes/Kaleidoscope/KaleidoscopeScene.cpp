#include "KaleidoscopeShaders.h"

#include <ShaderVST/Render/Scene.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

namespace ShaderVST
{
namespace
{
using namespace eacp::GPU;
using namespace Kaleidoscope;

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

constexpr auto fewestSides = 6;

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

#include "SpectrumShader.h"

#include <ShaderVST/Render/Scene.h>

#include <optional>

namespace ShaderVST
{
namespace
{
using namespace eacp::GPU;

enum class BarStyle
{
    Solid,
    Segments,
    Outline
};

constexpr std::string_view barStyles[] = {"Solid", "Segments", "Outline"};

constexpr auto barCount = Control::integer("bars", "Bars", 8, 160, 72);
constexpr auto barStyle = Control::choice("style", "Style", barStyles);
constexpr auto gap = Control::percent("gap", "Gap", 0.34f, 0.9f);
constexpr auto roundness = Control::percent("roundness", "Roundness", 1.f);
constexpr auto barHeight = Control::percent("height", "Height", 1.f, 1.4f);
constexpr auto mirror = Control::toggle("mirror", "Mirror", false);
constexpr auto reflection = Control::percent("reflection", "Reflection", 0.4f);
constexpr auto peakCaps = Control::toggle("peakCaps", "Peak Caps", true);
constexpr auto glow = Control::percent("glow", "Glow", 1.f, 2.f);

constexpr Control controls[] = {barCount,
                                barStyle,
                                gap,
                                roundness,
                                barHeight,
                                mirror,
                                reflection,
                                peakCaps,
                                glow};

struct SpectrumScene final : Scene
{
    void prepare(Device&,
                 const Analyzer& analyzer,
                 const SceneTarget& targetToUse) override
    {
        target = targetToUse;
        makeShader(analyzer, false);
    }

    void makeShader(const Analyzer& analyzer, bool withoutBackdrop)
    {
        shader.emplace(analyzer.getOptions().numBands, withoutBackdrop);
        shader->setVertices(screenQuad);
        shader->levels = analyzer.getLevels();
        shader->peaks = analyzer.getPeaks();
        shader->energies = analyzer.getEnergies();
        shader->prepare(target.getPipeline());
    }

    void draw(RenderPass& pass, const SceneFrame& frame) override
    {
        auto& values = frame.controls;

        if (shader->withoutBackdrop != frame.transparentBackground)
            makeShader(frame.analyzer, frame.transparentBackground);

        shader->paletteColours = frame.paletteColours;
        shader->numBars = values.getFloat(barCount);
        shader->style = values.getFloat(barStyle);
        shader->filled = 1.f - values.getFloat(gap);
        shader->rounded = values.getFloat(roundness);
        shader->stretch = values.getFloat(barHeight);
        shader->mirrored = values.getSwitch(mirror);
        shader->reflected = values.getFloat(reflection);
        shader->capped = values.getSwitch(peakCaps);
        shader->glowing = values.getFloat(glow);
        shader->width = static_cast<float>(frame.width);
        shader->height = static_cast<float>(frame.height);
        shader->pixelScale = frame.pixelScale;
        shader->time = frame.time;
        pass.draw(*shader);
    }

    SceneTarget target;
    std::optional<Spectrum::SpectrumShader> shader;
};
} // namespace

const SceneInfo& getSpectrumScene()
{
    static constexpr auto info = SceneInfo {.id = "spectrum",
                                            .name = "Spectrum",
                                            .category = "Spectrum",
                                            .controls = controls,
                                            .create = makeScene<SpectrumScene>,
                                            .target = {.multisampled = false},
                                            .transparency = Transparency::Coverage};
    return info;
}

} // namespace ShaderVST

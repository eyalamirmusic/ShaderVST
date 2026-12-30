#include "InkShader.h"

#include <optional>

namespace ShaderVST
{
namespace
{
using namespace eacp::GPU;

constexpr std::string_view layouts[] = {"Line", "Ring", "Corners"};
constexpr std::string_view backgrounds[] = {"Dark", "Paper"};

constexpr auto layout = Control::choice("layout", "Emitters", layouts);
constexpr auto force = Control::percent("force", "Force", 1.f, 2.f);
constexpr auto swirl = Control::percent("swirl", "Swirl", 0.45f);
constexpr auto dyeAmount = Control::percent("dye", "Dye", 1.f, 2.f);
constexpr auto fade =
    Control::slider("fade", "Fade Time", 1.f, 20.f, 5.f).withUnit("s").withSkew(2.f);
constexpr auto softness = Control::percent("softness", "Softness", 0.12f);
constexpr auto relief = Control::percent("relief", "Relief", 0.6f);
constexpr auto background = Control::choice("background", "Background", backgrounds);

constexpr Control controls[] = {
    layout, force, swirl, dyeAmount, fade, softness, relief, background};

struct InkScene final : Scene
{
    void prepare(Device& device,
                 const Analyzer& analyzer,
                 const SceneTarget& targetToUse) override
    {
        target = targetToUse;
        simulation.emplace(device, analyzer);
        makeShader(false);
    }

    void makeShader(bool isClear)
    {
        shader.emplace(isClear);
        shader->setVertices(screenQuad);
        shader->prepare(target.getPipeline());
    }

    void compute(ComputePass& pass, const SceneFrame& frame) override
    {
        auto& values = frame.controls;
        simulation->advance(pass,
                            frame,
                            {.layout = values.getFloat(layout),
                             .force = values.getFloat(force),
                             .swirl = values.getFloat(swirl),
                             .dyeAmount = values.getFloat(dyeAmount),
                             .fadeSeconds = values.getFloat(fade),
                             .softness = values.getFloat(softness)});
    }

    void draw(RenderPass& pass, const SceneFrame& frame) override
    {
        auto& values = frame.controls;

        if (shader->isClear != frame.transparentBackground)
            makeShader(frame.transparentBackground);

        shader->dye = simulation->getDye();
        shader->velocity = simulation->getVelocity();
        shader->paletteColours = frame.paletteColours;
        shader->extent =
            std::array {frame.getAspect() * Ink::domainScale, Ink::domainScale};
        shader->sinceStep = simulation->getSecondsSinceStep();
        shader->relief = values.getFloat(relief);
        shader->onPaper = values.getFloat(background);
        pass.draw(*shader);
    }

    SceneTarget target;
    std::optional<Ink::Simulation> simulation;
    std::optional<Ink::InkShader> shader;
};
} // namespace

const SceneInfo& getInkScene()
{
    static constexpr auto info =
        SceneInfo {.id = "ink",
                   .name = "Ink",
                   .category = "Simulation",
                   .controls = controls,
                   .create = makeScene<InkScene>,
                   .target = {.multisampled = false, .mostPixels = 4.0e6f},
                   .transparency = Transparency::Coverage};
    return info;
}

} // namespace ShaderVST

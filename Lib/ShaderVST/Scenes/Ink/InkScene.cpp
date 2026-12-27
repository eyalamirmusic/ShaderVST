#include "InkSimulation.h"

#include <ShaderVST/Render/ShaderHelpers.h>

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

constexpr auto linearClamp =
    TextureSampling {TextureFilter::Linear, TextureAddressMode::Clamp};

struct InkShader final : ShaderProgram
{
    InkShader()
    {
        dye.sampling = linearClamp;
        velocity.sampling = linearClamp;
        compile();
    }

    void define() override
    {
        auto position = vertexInput(&ScreenVertex::position);
        auto clip = varying(position);
        setPosition(float4(position, 0.f, 1.f));

        auto still = clip * (0.5f / Ink::domainScale) + 0.5f;
        auto flow = sampleLevel(velocity, still, 0.f).xy();
        auto uv = still - flow / extent * sinceStep;

        auto ink = sampleLevel(dye, uv, 0.f).xyz();
        auto thickness = getThickness(ink.x());
        auto slope = getSlope(uv, 0.0016f) * 0.55f + getSlope(uv, 0.006f) * 0.75f;
        auto tilt = slope * relief * -0.028f;
        auto normal = normalize(float3(tilt, 1.f));

        auto light =
            normalize(float3(constant(-0.52f), constant(0.62f), constant(0.60f)));
        auto towardsLight = max(dot(normal, light), 0.f);
        auto halfway = normalize(light + float3(0.f, 0.f, constant(1.f)));
        auto facing = max(dot(normal, halfway), 0.f);
        auto shine = pow(facing, 70.f) * smoothstep(0.08f, 0.5f, thickness) * relief;
        auto shadow = getShadow(uv, thickness, light);

        auto place = ink.y() / max(ink.x(), 1.0e-3f);
        auto hue =
            getPaletteColour(paletteColours, place + (thickness - 0.5f) * 0.10f);

        auto dark =
            getOnDark(clip, hue, ink, thickness, towardsLight, shadow, shine);
        auto paper = getOnPaper(uv, hue, ink, slope, towardsLight, shadow, shine);
        setFragment(float4(select(onPaper > 0.5f, paper, dark), 1.f));
    }

    static Float getThickness(const Float& density)
    {
        return (1.f - exp(density * -1.4f)) * smoothstep(0.f, 0.22f, density);
    }

    Float getThicknessAt(const Float2& uv)
    {
        return getThickness(sampleLevel(dye, uv, 0.f).x());
    }

    // Per height of the view.
    Float2 getSlope(const Float2& uv, float reach)
    {
        auto x = float2(reach / extent.x(), 0.f);
        auto y = float2(0.f, reach / extent.y());
        return float2(getThicknessAt(uv + x) - getThicknessAt(uv - x),
                      getThicknessAt(uv + y) - getThicknessAt(uv - y))
               * (0.5f / reach);
    }

    Float getShadow(const Float2& uv, const Float& thickness, const Float3& light)
    {
        constexpr auto numSamples = 9;
        auto jitter = getHash(fragmentCoordinate().xy()) * 0.35f + 0.8f;
        auto blocked = thickness * 0.f;
        auto distance = 0.005f;

        for (auto index = 0; index < numSamples; ++index)
        {
            auto reach = jitter * distance;
            auto above = getThicknessAt(uv + light.xy() * reach / extent) - thickness
                         - reach * 2.2f;
            blocked = blocked + max(above, 0.f);
            distance *= 1.42f;
        }

        return exp(blocked * relief * -0.85f);
    }

    Float3 getOnDark(const Float2& clip,
                     const Float3& hue,
                     const Float3& ink,
                     const Float& thickness,
                     const Float& towardsLight,
                     const Float& shadow,
                     const Float& shine)
    {
        auto fromCentre = dot(clip, clip);
        auto backdrop = getPaletteColour(paletteColours, clip.y() * 0.2f + 0.35f)
                        * (0.012f * exp(fromCentre * -0.7f) + 0.003f) * shadow;

        auto lit = shadow * towardsLight * (towardsLight * 1.3f + 0.4f) + 0.07f;
        auto body = hue * thickness * lit;
        auto glow = hue * min(ink.z(), 1.5f) * 0.75f;
        auto gloss = (hue * 0.5f + 0.5f) * shine * shadow * 0.55f;
        return backdrop * (1.f - thickness) + body + glow + gloss;
    }

    Float3 getOnPaper(const Float2& uv,
                      const Float3& hue,
                      const Float3& ink,
                      const Float2& slope,
                      const Float& towardsLight,
                      const Float& shadow,
                      const Float& shine)
    {
        auto place = uv * extent;
        auto fibre = getNoise(float2(place.x() * 90.f, place.y() * 420.f))
                     + getNoise(float2(place.x() * 380.f, place.y() * 110.f));
        auto cloud = getFractalNoise(place * 5.f, 3);
        auto sheet = getTint(0.60f + (fibre - 1.f) * 0.030f + (cloud - 0.5f) * 0.05f,
                             1.f,
                             0.965f,
                             0.89f);

        auto brightest = max(max(hue.x(), hue.y()), max(hue.z(), 1.0e-3f));
        auto absorbed = (1.f - hue / brightest) * 2.8f + 0.20f
                        + (1.f - getSaturation(hue, brightest)) * 0.9f;
        auto rim = min(length(slope) * 0.010f, 0.7f) * relief;
        auto density = ink.x() * (1.f + rim);

        auto shading = mix(1.f, towardsLight * 1.667f, 0.55f);
        auto lit = shading * (shadow * 0.55f + 0.45f);
        return sheet * exp(absorbed * density * -1.f) * lit + shine * shadow * 0.10f;
    }

    static Float getSaturation(const Float3& colour, const Float& brightest)
    {
        return 1.f - min(colour.x(), min(colour.y(), colour.z())) / brightest;
    }

    Uniform<Texture2D> dye;
    Uniform<Texture2D> velocity;
    Uniform<InputBuffer> paletteColours;

    // Of the whole fluid, in heights of the view.
    Uniform<Float2> extent;
    Uniform<Float> sinceStep;
    Uniform<Float> relief;
    Uniform<Float> onPaper;

    EACP_SHADER(dye, velocity, paletteColours, extent, sinceStep, relief, onPaper)
};

struct InkScene final : Scene
{
    void prepare(Device& device,
                 const Analyzer& analyzer,
                 const SceneTarget& target) override
    {
        simulation.emplace(device, analyzer);
        shader.emplace();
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

    std::optional<Ink::Simulation> simulation;
    std::optional<InkShader> shader;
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
                   .target = {.multisampled = false, .mostPixels = 4.0e6f}};
    return info;
}

} // namespace ShaderVST

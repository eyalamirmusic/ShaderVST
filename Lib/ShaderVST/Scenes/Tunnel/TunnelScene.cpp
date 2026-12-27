#include "TunnelShader.h"

#include <ShaderVST/Render/Scene.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <vector>

namespace ShaderVST
{
namespace
{
using namespace eacp::GPU;
using namespace TunnelDetail;

enum class Shape
{
    Round,
    Hexagon,
    Square
};

constexpr std::string_view shapes[] = {"Round", "Hexagon", "Square"};

constexpr auto speed = Control::slider("speed", "Speed", 0.f, 3.f, 1.f);
constexpr auto shape = Control::choice("shape", "Shape", shapes, 1);
constexpr auto segments = Control::integer("segments", "Segments", 16, 96, 48);
constexpr auto twisting = Control::slider("twist", "Twist", -1.f, 1.f, 0.2f);
constexpr auto bending = Control::percent("bend", "Bend", 0.5f);
constexpr auto depth = Control::percent("panelDepth", "Panel Depth", 0.55f);
constexpr auto lightStrips = Control::percent("strips", "Glow Strips", 0.6f, 1.5f);
constexpr auto hazeAmount = Control::percent("haze", "Haze", 0.5f);

constexpr Control controls[] = {
    speed, shape, segments, twisting, bending, depth, lightStrips, hazeAmount};

constexpr auto radiiPerSecond = 3.2f;
constexpr auto fieldOfView = 1.1f;

// The strips run along the corners of a hexagon or a square, and between panels.
struct ShapeLayout
{
    float sides;
    float strips;
    int segmentStep;
};

ShapeLayout getLayout(Shape choice)
{
    switch (choice)
    {
        case Shape::Hexagon:
            return {6.f, 6.f, 12};
        case Shape::Square:
            return {4.f, 4.f, 8};
        case Shape::Round:
            break;
    }

    return {64.f, 8.f, 16};
}

float getSegments(int wanted, int step)
{
    auto steps = std::max((wanted + step / 2) / step, 1);
    return static_cast<float>(std::min(steps * step, mostSegments));
}

float getSaturation(const Colour& colour)
{
    auto [least, most] = std::minmax({colour.red, colour.green, colour.blue});
    return most > 0.f ? (most - least) / most : 0.f;
}

// Greys have no hue to tell the panels apart, so they need more light and shade.
// It is 0 for a palette with any vivid colour.
float getAddedContrast(const Palette& palette)
{
    constexpr auto greyContrast = 0.8f;
    constexpr auto vividSaturation = 0.5f;
    auto numStops = palette.stops.size();
    auto mostSaturation = 0.f;

    for (auto i = std::size_t {0}; i < numStops; ++i)
    {
        auto position = static_cast<float>(i) / static_cast<float>(numStops - 1);
        mostSaturation =
            std::max(mostSaturation, getSaturation(palette.getColour(position)));
    }

    return mostSaturation < vividSaturation ? greyContrast : 0.f;
}

struct Place
{
    float across = 0.f;
    float up = 0.f;
};

struct TunnelScene final : Scene
{
    void prepare(Device& device,
                 const Analyzer& analyzer,
                 const SceneTarget& target) override
    {
        auto silent = std::vector<float>(numRows * mostSegments);
        auto gone = std::vector<float>(RingKernel::numValues, RingKernel::longGone);
        panels.emplace(device.makeBuffer(std::span<const float> {silent},
                                         BufferUsage::Storage));
        rings.emplace(
            device.makeBuffer(std::span<const float> {gone}, BufferUsage::Storage));

        auto& options = analyzer.getOptions();
        panelKernel.emplace(options.numBands, options.numHistoryRows);
        panelKernel->history = analyzer.getHistory();
        panelKernel->panels = *panels;
        panelKernel->prepare();

        ringKernel.emplace();
        ringKernel->onsets = analyzer.getOnsets();
        ringKernel->rings = *rings;
        ringKernel->prepare();

        shader.emplace();
        shader->setVertices(screenQuad);
        shader->panels = *panels;
        shader->rings = *rings;
        shader->energies = analyzer.getEnergies();
        shader->prepare(target.getPipeline());
    }

    void compute(ComputePass& pass, const SceneFrame& frame) override
    {
        auto& values = frame.controls;
        advance(frame.delta * values.getFloat(speed) * radiiPerSecond);
        breathe(frame.loudness.low, frame.delta);

        layout = getLayout(values.getChoice<Shape>(shape));
        numSegments = getSegments(values.getInt(segments), layout.segmentStep);

        panelKernel->newestRow =
            static_cast<float>(frame.analyzer.getNewestHistoryRow());
        panelKernel->rowProgress =
            static_cast<float>(frame.analyzer.getHistoryRowProgress());
        panelKernel->numSegments = numSegments;
        panelKernel->scroll = getScroll();
        panelKernel->time = frame.time;
        ringKernel->delta = frame.delta;

        pass.dispatch(*panelKernel, numRows * mostSegments);
        pass.dispatch(*ringKernel, 1);
        pass.barrier();
    }

    void draw(RenderPass& pass, const SceneFrame& frame) override
    {
        auto& values = frame.controls;
        auto bend = values.getFloat(bending) * 2.f;
        auto width = static_cast<float>(frame.width);
        auto height = static_cast<float>(frame.height);
        auto halfSize = std::sqrt(width * height) * 0.42f;

        constexpr auto lookAhead = 5.f;
        auto ahead = getPath(lookAhead);
        auto farAhead = getPath(lookAhead * 2.f);
        auto turning = (farAhead.across - 2.f * ahead.across) * bend;

        shader->paletteColours = frame.paletteColours;
        shader->pathPhase = {phases[0], phases[1], phases[2], phases[3]};
        shader->bend = bend;
        shader->twist = values.getFloat(twisting) * 0.16f;
        shader->sides = layout.sides;
        shader->numSegments = numSegments;
        shader->numStrips = layout.strips;
        shader->panelDepth = values.getFloat(depth) * 0.55f;
        shader->strips = values.getFloat(lightStrips);
        shader->haze = values.getFloat(hazeAmount) * 1.6f;
        shader->radius = 0.95f + breath * 0.17f;
        shader->scroll = getScroll();
        shader->firstRow = std::floor(travelledRows);
        shader->slopeAcross = width * 0.5f / halfSize * fieldOfView;
        shader->slopeUp = height * 0.5f / halfSize * fieldOfView;
        shader->pixelSlope = fieldOfView / halfSize;
        shader->lookAcross = ahead.across * bend / lookAhead;
        shader->lookUp = ahead.up * bend / lookAhead;
        shader->bank = std::clamp(turning * 0.10f, -0.35f, 0.35f);
        shader->time = frame.time;
        shader->addedContrast = getAddedContrast(frame.palette);
        pass.draw(*shader);
    }

    void advance(float distance)
    {
        travelledRows = std::fmod(travelledRows + distance / rowLength,
                                  TunnelShader::rowsUntilRepeat);

        for (auto i = std::size_t {0}; i < phases.size(); ++i)
            phases[i] = std::fmod(phases[i] + distance * pathRates[i], fullTurn);
    }

    void breathe(float low, float delta)
    {
        auto follow = 1.f - std::exp(delta * -14.f);
        breath += (low * low - breath) * follow;
    }

    float getScroll() const { return travelledRows - std::floor(travelledRows); }

    Place getPath(float ahead) const
    {
        auto swing = [&](std::size_t index)
        {
            return (std::sin(ahead * pathRates[index] + phases[index])
                    - std::sin(phases[index]))
                   * pathSizes[index];
        };

        return {swing(0) + swing(1), swing(2) + swing(3)};
    }

    std::optional<Buffer> panels;
    std::optional<Buffer> rings;
    std::optional<PanelKernel> panelKernel;
    std::optional<RingKernel> ringKernel;
    std::optional<TunnelShader> shader;

    ShapeLayout layout = getLayout(Shape::Hexagon);
    std::array<float, 4> phases = {0.4f, 1.9f, 5.2f, 3.3f};
    float numSegments = 48.f;
    float travelledRows = 0.f;
    float breath = 0.f;
};
} // namespace

const SceneInfo& getTunnelScene()
{
    static constexpr auto info = SceneInfo {.id = "tunnel",
                                            .name = "Tunnel",
                                            .category = "3D",
                                            .controls = controls,
                                            .create = makeScene<TunnelScene>,
                                            .target = {.multisampled = false}};
    return info;
}

} // namespace ShaderVST

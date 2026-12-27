#include <ShaderVST/Render/Scene.h>
#include <ShaderVST/Render/ShaderHelpers.h>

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

constexpr auto horizonHeight = 0.30f;
constexpr auto tallestBar = 0.60f;
constexpr auto sideMargin = 0.055f;
constexpr auto reflectionStretch = 1.35f;
constexpr auto segmentPoints = 7.f;

struct SpectrumShader final : BandShader<ShaderProgram>
{
    explicit SpectrumShader(int numBandsToUse)
        : numBands(numBandsToUse)
    {
        compile();
    }

    void define() override
    {
        auto position = vertexInput(&ScreenVertex::position);
        auto screen = varying(getScreenPosition(position));
        setPosition(float4(position, 0.f, 1.f));

        auto fromHorizon = screen.y() - horizonHeight;
        auto isReflected = fromHorizon < 0.f;
        auto depth = clamp(fromHorizon * (-1.f / horizonHeight), 0.f, 1.f);
        auto above = abs(fromHorizon) * select(isReflected, reflectionStretch, 1.f);

        auto swell = sin(depth * 13.f - time * 1.3f + screen.x() * 9.f);
        auto ripple = swell * depth * 0.0028f;
        auto across = (screen.x() + ripple - sideMargin) / (1.f - 2.f * sideMargin);

        auto visible = select(isReflected, exp(depth * -3.4f) * reflected, 1.f);
        auto softness = pixelScale * (0.7f + depth * 7.f);

        auto picture = getBars(across, above, softness) + getAura(across, above);
        auto backdrop = getBackdrop(screen, fromHorizon);
        auto lit = picture * visible + backdrop + getHorizon(screen, fromHorizon);

        setFragment(float4(lit, 1.f));
    }

    // From a place across the picture to one over the frequency range.
    Float getFrequency(const Float& across)
    {
        return select(mirrored > 0.5f, abs(across * 2.f - 1.f), across);
    }

    Float getHeight(const Float& level, const Float& frequency)
    {
        auto tilted = clamp(level * (0.88f + frequency * 0.24f), 0.f, 1.f);
        return pow(tilted, 1.7f) * tallestBar * stretch;
    }

    Float3 getBars(const Float& across, const Float& above, const Float& softness)
    {
        auto bar = clamp(floor(across * numBars), 0.f, numBars - 1.f);
        auto centre = (bar + 0.5f) / numBars;
        auto frequency = getFrequency(centre);
        auto reach = select(mirrored > 0.5f, 1.f, 0.5f) / numBars;
        auto from = max(frequency - reach, 0.f);
        auto to = min(frequency + reach, 1.f);

        auto pitch = width * (1.f - 2.f * sideMargin) / numBars;
        auto halfWidth = max(pitch * 0.5f * filled, pixelScale * 0.5f);
        auto shortest = min(halfWidth * 2.f, pixelScale * 8.f);
        auto x = (across - centre) * numBars * pitch;
        auto y = above * height - pixelScale * 2.f;

        auto level = sampleLoudestBand(levels, from, to, numBands);
        auto top = getHeight(level, frequency) * height + shortest;
        auto radius = min(halfWidth, top * 0.5f) * rounded;
        auto along = clamp(y / top, 0.f, 1.f);
        auto shape = getBoxDistance(
            float2(x, y - top * 0.5f), float2(halfWidth, top * 0.5f), radius);
        auto body = getBody(shape, y, halfWidth, softness);

        auto loudness = level * level;
        auto colour =
            getPaletteColour(paletteColours, frequency * 0.96f - loudness * 0.05f);
        auto brightness =
            (0.10f + along * along * 1.35f) * (0.25f + loudness * 2.2f);
        auto tip = pow(along, 10.f) * loudness;
        auto bars = (colour * brightness + getTint(tip, 1.1f, 1.1f, 1.2f))
                    * (0.4f + glowing * 0.6f);

        auto peak = sampleLoudestBand(peaks, from, to, numBands);
        auto peakY =
            getHeight(peak, frequency) * height + shortest + pixelScale * 4.f;
        auto capHeight =
            clamp(halfWidth * 0.28f, pixelScale * 0.8f, pixelScale * 2.f);
        auto cap = getCoverage(getBoxDistance(float2(x, y - peakY),
                                              float2(halfWidth, capHeight),
                                              capHeight * rounded),
                               softness);
        auto held = cap * smoothstep(0.08f, 0.25f, peak) * capped;

        return bars * body + (colour * 0.9f + 0.45f) * held;
    }

    Float getBody(const Float& shape,
                  const Float& y,
                  const Float& halfWidth,
                  const Float& softness)
    {
        auto solid = getCoverage(shape, softness);

        auto pitch = pixelScale * segmentPoints;
        auto fromMiddle = abs(fract(y / pitch) - 0.5f) * pitch;
        auto segments = solid * getCoverage(fromMiddle - pitch * 0.34f, softness);

        auto line = max(min(halfWidth * 0.3f, pixelScale * 1.6f), pixelScale * 0.6f);
        auto outline =
            getCoverage(abs(shape + line) - line, softness) + solid * 0.10f;

        return select(style < 0.5f, solid, select(style < 1.5f, segments, outline));
    }

    Float3 getAura(const Float& across, const Float& above)
    {
        auto frequency = getFrequency(across);
        auto level = sampleBandsSmoothly(levels, frequency, numBands);
        auto curve = getHeight(level, frequency);
        auto outside = exp(max(above - curve, 0.f) * -11.f);
        auto inside = clamp(above / (curve + 0.02f), 0.f, 1.f);
        auto sides = smoothstep(-0.06f, 0.06f, across)
                     * (1.f - smoothstep(0.94f, 1.06f, across));
        auto strength = outside * inside * inside * curve * sides * 0.55f * glowing;

        return getPaletteColour(paletteColours, frequency) * strength;
    }

    Float3 getBackdrop(const Float2& screen, const Float& fromHorizon)
    {
        auto low = energies[Energy::low];
        auto pulse = low * low;

        auto x = (screen.x() - 0.5f) * 1.5f;
        auto y = fromHorizon * 1.9f;
        auto halo = exp((x * x + y * y) * -2.6f);

        auto drift = float2(screen.x() * 3.2f + time * 0.035f,
                            screen.y() * 2.4f - time * 0.05f);
        auto haze = halo * (0.35f + getFractalNoise(drift, 3) * 0.9f);

        auto wash = getPaletteColour(paletteColours,
                                     getFrequency(screen.x()) * 0.75f + 0.14f);
        return wash * haze * (0.012f + pulse * 0.10f * glowing)
               + getTint(haze, 0.004f, 0.006f, 0.020f);
    }

    Float3 getHorizon(const Float2& screen, const Float& fromHorizon)
    {
        auto frequency = getFrequency(screen.x());
        auto pixels = abs(fromHorizon) * height / pixelScale;
        auto line = exp(pixels * -0.9f) * 0.35f + exp(pixels * -0.09f) * 0.05f;
        auto reach = 1.f - smoothstep(0.25f, 0.5f, abs(screen.x() - 0.5f));
        auto level = sampleBandsSmoothly(levels, frequency, numBands);

        return getPaletteColour(paletteColours, frequency) * line * reach
               * (0.25f + level * 1.6f);
    }

    int numBands;

    Uniform<InputBuffer> levels;
    Uniform<InputBuffer> peaks;
    Uniform<InputBuffer> energies;
    Uniform<InputBuffer> paletteColours;
    Uniform<Float> numBars;
    Uniform<Float> style;
    Uniform<Float> filled;
    Uniform<Float> rounded;
    Uniform<Float> stretch;
    Uniform<Float> mirrored;
    Uniform<Float> reflected;
    Uniform<Float> capped;
    Uniform<Float> glowing;
    Uniform<Float> width;
    Uniform<Float> height;
    Uniform<Float> pixelScale;
    Uniform<Float> time;

    EACP_SHADER(levels,
                peaks,
                energies,
                paletteColours,
                numBars,
                style,
                filled,
                rounded,
                stretch,
                mirrored,
                reflected,
                capped,
                glowing,
                width,
                height,
                pixelScale,
                time)
};

struct SpectrumScene final : Scene
{
    void prepare(Device&,
                 const Analyzer& analyzer,
                 const SceneTarget& target) override
    {
        shader.emplace(analyzer.getOptions().numBands);
        shader->setVertices(screenQuad);
        shader->levels = analyzer.getLevels();
        shader->peaks = analyzer.getPeaks();
        shader->energies = analyzer.getEnergies();
        shader->prepare(target.getPipeline());
    }

    void draw(RenderPass& pass, const SceneFrame& frame) override
    {
        auto& values = frame.controls;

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

    std::optional<SpectrumShader> shader;
};
} // namespace

const SceneInfo& getSpectrumScene()
{
    static constexpr auto info = SceneInfo {.id = "spectrum",
                                            .name = "Spectrum",
                                            .category = "Spectrum",
                                            .controls = controls,
                                            .create = makeScene<SpectrumScene>,
                                            .target = {.multisampled = false}};
    return info;
}

} // namespace ShaderVST

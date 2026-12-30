#include "GalaxyShaders.h"

#include <ShaderVST/Render/Scene.h>

#include <algorithm>
#include <cmath>
#include <optional>
#include <random>
#include <vector>

namespace ShaderVST
{
namespace
{
using namespace eacp::GPU;
using namespace Galaxy;

constexpr auto maxStars = 400000;
constexpr auto referenceStars = 160000.f;

constexpr auto starCount =
    Control::integer("stars", "Stars", 20000, maxStars, 160000).withSkew(1.6f);
constexpr auto armCount = Control::integer("arms", "Arms", 1, 6, 2);
constexpr auto tightness = Control::percent("tightness", "Tightness", 0.45f);
constexpr auto spin = Control::slider("spin", "Spin", 0.f, 4.f, 1.f).withUnit("x");
constexpr auto turbulence = Control::percent("turbulence", "Turbulence", 0.5f, 1.5f);
constexpr auto tilt = Control::slider("discTilt", "Tilt", 0.f, 80.f, 54.f)
                          .withUnit("°")
                          .withDecimals(0);
constexpr auto starSize =
    Control::slider("starSize", "Star Size", 0.5f, 3.f, 1.f).withUnit("x");
constexpr auto beatBurst = Control::percent("burst", "Beat Burst", 1.f, 2.f);

constexpr Control controls[] = {
    starCount, armCount, tightness, spin, turbulence, tilt, starSize, beatBurst};

constexpr auto armChangeSeconds = 1.2f;

// The smallest triangle around a circle with a radius of 1.
constexpr Corner starCorners[] = {
    {{-1.7320508f, -1.f}}, {{1.7320508f, -1.f}}, {{0.f, 2.f}}};

// How far around its orbit each star starts, from 0 to 1. Evenly spread is the settled
// state, so there is nothing to run in before the first frame.
std::vector<float> getFirstTurns()
{
    auto random = std::minstd_rand {7u};
    auto spread = std::uniform_real_distribution<float> {0.f, 1.f};
    auto turns = std::vector<float>(maxStars);
    std::generate(turns.begin(), turns.end(), [&] { return spread(random); });
    return turns;
}

Buffer makeStorage(Device& device, const std::vector<float>& values)
{
    return device.makeBuffer(
        values.data(),
        static_cast<std::int64_t>(values.size() * sizeof(float)),
        BufferUsage::Storage);
}

struct Camera
{
    Camera(const SceneFrame& frame, float tiltDegrees)
        : halfWidth(static_cast<float>(frame.width) * 0.5f)
        , halfHeight(static_cast<float>(frame.height) * 0.5f)
    {
        auto swayed = tiltDegrees + 2.f * std::sin(frame.time * 0.11f);
        auto angle = std::clamp(swayed, 0.f, 82.f) * pi / 180.f;
        tiltSine = std::sin(angle);
        tiltCosine = std::cos(angle);

        // In a tall view the disc's long side leans towards the corners.
        auto tallness = std::clamp((1.25f - frame.getAspect()) / 0.7f, 0.f, 1.f);
        auto roll = -0.24f - tallness * 0.72f + 0.04f * std::sin(frame.time * 0.07f);
        rollSine = std::sin(roll);
        rollCosine = std::cos(roll);

        auto longSide = 1.12f;
        auto shortSide = longSide * tiltCosine + 0.16f;
        auto wide = std::hypot(longSide * rollCosine, shortSide * rollSine);
        auto high = std::hypot(longSide * rollSine, shortSide * rollCosine);
        auto fitWidth = halfWidth / wide;
        auto fitHeight = halfHeight / high;
        scale = std::pow(std::min(fitWidth, fitHeight), 0.72f)
                * std::pow(std::max(fitWidth, fitHeight), 0.28f);
    }

    template <typename Program>
    void apply(Program& program) const
    {
        program.halfWidth = halfWidth;
        program.halfHeight = halfHeight;
        program.tiltSine = tiltSine;
        program.tiltCosine = tiltCosine;
        program.rollSine = rollSine;
        program.rollCosine = rollCosine;
        program.scale = scale;
    }

    float halfWidth;
    float halfHeight;
    float tiltSine = 0.f;
    float tiltCosine = 1.f;
    float rollSine = 0.f;
    float rollCosine = 1.f;

    // Pixels per unit at the centre of the galaxy.
    float scale = 1.f;
};

struct Motion
{
    void advance(const ControlValues& values, float delta)
    {
        auto wantedArms = values.getFloat(armCount);

        if (newArms == 0.f)
            oldArms = newArms = wantedArms;

        if (armChange >= 1.f && wantedArms != newArms)
        {
            oldArms = newArms;
            newArms = wantedArms;
            armChange = 0.f;
        }

        armChange = std::min(armChange + delta / armChangeSeconds, 1.f);

        spun = delta * values.getFloat(spin);
        armPhase = std::fmod(armPhase + spun * armTurnRate, fullTurn);
        drift += delta * (0.35f + values.getFloat(turbulence));
    }

    template <typename Program>
    void apply(Program& program, const ControlValues& values) const
    {
        program.armPhase = armPhase;
        program.winding = 1.1f + values.getFloat(tightness) * 3.9f;
        program.oldArms = oldArms;
        program.newArms = newArms;
        program.armBlend = armChange * armChange * (3.f - 2.f * armChange);
        program.drift = drift;
        program.burst = values.getFloat(beatBurst);
    }

    float spun = 0.f;
    float armPhase = 0.6f;
    float drift = 0.f;
    float oldArms = 0.f;
    float newArms = 0.f;
    float armChange = 1.f;
};

struct GalaxyScene final : Scene
{
    void prepare(Device& device,
                 const Analyzer& analyzer,
                 const SceneTarget& target) override
    {
        numBands = analyzer.getOptions().numBands;

        turns.emplace(makeStorage(device, getFirstTurns()));
        stars.emplace(
            makeStorage(device, std::vector<float>(maxStars * sizeof(Star) / 4)));
        field.emplace(makeStorage(
            device, std::vector<float>(static_cast<std::size_t>(numBands))));

        auto restingWaves = std::vector<float>(numWaves * waveStride);
        for (auto wave = 0u; wave < numWaves; ++wave)
            restingWaves[wave * waveStride] = WaveKernel::oldestWave;
        waves.emplace(makeStorage(device, restingWaves));

        fieldKernel.field = *field;
        fieldKernel.levels = analyzer.getLevels();
        fieldKernel.prepare();

        waveKernel.waves = *waves;
        waveKernel.onsets = analyzer.getOnsets();
        waveKernel.energies = analyzer.getEnergies();
        waveKernel.prepare();

        starKernel.emplace(numBands);
        starKernel->turns = *turns;
        starKernel->stars = *stars;
        starKernel->levels = *field;
        starKernel->waves = *waves;
        starKernel->energies = analyzer.getEnergies();
        starKernel->prepare();

        auto pipeline = target.getPipeline(BlendMode::Additive);

        gasShader.emplace(numBands);
        gasShader->setVertices(screenQuad);
        gasShader->levels = *field;
        gasShader->waves = *waves;
        gasShader->energies = analyzer.getEnergies();
        gasShader->prepare(pipeline);

        starShader.setVertices(starCorners);
        starShader.setInstanceBuffer(1, *stars, maxStars);
        starShader.prepare(pipeline);
    }

    void compute(ComputePass& pass, const SceneFrame& frame) override
    {
        auto& values = frame.controls;
        motion.advance(values, frame.delta);

        if (frame.delta > 0.f)
        {
            fieldKernel.delta = frame.delta;
            waveKernel.delta = frame.delta;
            pass.dispatch(fieldKernel, numBands);
            pass.dispatch(waveKernel, 1);
            pass.barrier();
        }

        auto camera = Camera {frame, values.getFloat(tilt)};
        auto numStars = values.getInt(starCount);

        // Smaller than this a star would flicker between pixels: it dims instead.
        auto side = std::sqrt(camera.halfWidth * camera.halfHeight) * 2.f;
        auto wantedRadius = side * 0.00115f * values.getFloat(starSize);
        auto radius = std::max(wantedRadius, 1.15f);
        auto dimming = wantedRadius / radius;
        auto sizeBalance = std::pow(values.getFloat(starSize), -1.25f);
        auto crowd = static_cast<float>(numStars) / referenceStars;

        starKernel->paletteColours = frame.paletteColours;
        starKernel->time = std::fmod(frame.time, 3600.f);
        starKernel->spun = motion.spun;
        auto stirred = values.getFloat(turbulence);
        starKernel->swirling = stirred * (1.f + stirred) * 1.25f;
        starKernel->pointRadius = radius;
        starKernel->starLight =
            dimming * dimming * sizeBalance * std::pow(crowd, -0.6f);
        starKernel->backdropLight = dimming * dimming;
        camera.apply(*starKernel);
        motion.apply(*starKernel, values);
        pass.dispatch(*starKernel, numStars);
        pass.barrier();
    }

    void draw(RenderPass& pass, const SceneFrame& frame) override
    {
        auto& values = frame.controls;
        auto camera = Camera {frame, values.getFloat(tilt)};

        gasShader->paletteColours = frame.paletteColours;
        camera.apply(*gasShader);
        motion.apply(*gasShader, values);
        pass.draw(*gasShader);

        starShader.halfWidth = camera.halfWidth;
        starShader.halfHeight = camera.halfHeight;

        auto numSkipped =
            frame.transparentBackground ? static_cast<int>(numBackdropStars) : 0;
        pass.drawInstanced(
            starShader, values.getInt(starCount) - numSkipped, numSkipped);
    }

    int numBands = 0;
    Motion motion;
    std::optional<Buffer> turns;
    std::optional<Buffer> stars;
    std::optional<Buffer> field;
    std::optional<Buffer> waves;
    FieldKernel fieldKernel;
    WaveKernel waveKernel;
    std::optional<StarKernel> starKernel;
    std::optional<GasShader> gasShader;
    StarShader starShader;
};
} // namespace

const SceneInfo& getGalaxyScene()
{
    static constexpr auto info = SceneInfo {.id = "galaxy",
                                            .name = "Galaxy",
                                            .category = "Particles",
                                            .controls = controls,
                                            .create = makeScene<GalaxyScene>,
                                            .target = {.multisampled = false},
                                            .transparency = Transparency::Light};
    return info;
}

} // namespace ShaderVST
